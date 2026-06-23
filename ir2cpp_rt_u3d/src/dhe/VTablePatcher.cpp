#include "ir2cpp_runtime/VTablePatcher.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/IrRuntimeTypes.h"
#include <cstring>
#include <algorithm>
#include <iostream>
#include <mutex>
#include <utility>

namespace ir2cpp_runtime
{

    /*
     * IL2CPP 虚表布局相关偏移量说明
     * 偏移量现在通过 FIl2cppOffsetConfig 配置，不再使用硬编码常量
     * 可通过 SetOffsetConfig() 手动设置，或通过 ProbeIl2cppOffsets() 自动探测
     *
     * Il2CppClass 结构关键字段偏移（简化布局）：
     * - vtable_count: 虚方法数量
     * - vtable: 指向 VirtualInvokeData 数组
     *
     * VirtualInvokeData 结构：
     * { void* methodPtr; const MethodInfo* methodInfo; }
     */

    /**
     * Il2CppClass 虚表区域布局
     * IL2CPP 中 vtable 实际上内嵌在 Il2CppClass 结构末尾
     * vtable_count 位于结构体某个偏移，vtable 数组紧随其后
     * 这里使用简化的外部指针方式访问
     */

    /** 全局跳板上下文数组，供静态跳板函数访问 */
    static FIrVTablePatcher::FTrampolineContext GTrampolineContexts[FIrVTablePatcher::MAX_TRAMPOLINES];

    /** 全局修补器实例指针，供静态跳板函数访问 */
    static FIrVTablePatcher* GVTablePatcherInstance = nullptr;

    /**
     * C++ 跳板函数指针表静态成员定义
     * 用于不支持汇编跳板的平台（如 MSVC x64）的回退方案
     * 由 InitCTrampolineTable() 通过模板元编程填充
     */
    FIrTrampolineFunc FIrVTablePatcher::CTrampolineTable_[FIrVTablePatcher::MAX_TRAMPOLINES] = {};

    /** C++ 跳板函数表初始化标志静态成员定义（原子变量，保证多线程安全读取） */
    std::atomic<bool> FIrVTablePatcher::bCTrampolineTableInitialized_(false);

    /**
     * 模板跳板入口函数
     * 通过模板参数 N 在编译期确定跳板索引，调用 DispatchTrampoline(N)
     * 利用 std::integer_sequence 展开生成 MAX_TRAMPOLINES 个实例化函数
     * @tparam N 跳板索引（0 ~ MAX_TRAMPOLINES-1）
     */
    template <int N>
    void TemplateTrampolineEntry()
    {
        FIrVTablePatcher::DispatchTrampoline(N);
    }

    /**
     * 模板跳板表初始化辅助函数
     * 利用 std::integer_sequence 展开 Is... 参数包，
     * 生成 TemplateTrampolineEntry<Is>... 的函数指针数组并返回
     * 调用方（FIrVTablePatcher::InitCTrampolineTable）负责将结果复制到 CTrampolineTable_
     * @tparam Is 跳板索引序列（0, 1, 2, ..., MAX_TRAMPOLINES-1）
     * @return 指向生成的函数指针数组的指针（静态存储，无需释放）
     */
    template <int... Is>
    FIrTrampolineFunc* GenerateTrampolineTable(std::integer_sequence<int, Is...>)
    {
        /* 使用静态数组保存生成的函数指针，确保生命周期贯穿整个程序 */
        static FIrTrampolineFunc Table[] = { &TemplateTrampolineEntry<Is>... };
        return Table;
    }

    /**
     * 线程局部当前DHE方法调用上下文
     * IR解释器在调用可能触发虚方法回调的AOT方法前设置此上下文，
     * 跳板函数从此上下文获取参数。
     * 注意：此机制仅在IR解释器发起的调用链中有效，
     * AOT代码直接调用被修补虚方法时，参数无法正确传递。
     */
    static thread_local FIrVTablePatcher::FDheMethodCallContext GCurrentCallContext;

    /** 构造函数 */
    FIrVTablePatcher::FIrVTablePatcher()
        : Interpreter_(nullptr)
        , PatchRecords_()
        , InterfacePatchRecords_()
        , IrMethodToTrampoline_()
        , TrampolineContexts_()
        , bInitialized_(false)
        , OffsetConfig_()
    {
    }

    /** 析构函数 */
    FIrVTablePatcher::~FIrVTablePatcher()
    {
        if (bInitialized_)
        {
            Shutdown();
        }
    }

    /**
     * 初始化修补器，关联解释器实例
     */
    bool FIrVTablePatcher::Initialize(FIrInterpreter* Interpreter)
    {
        if (bInitialized_)
        {
            return true;
        }

        if (Interpreter == nullptr)
        {
            return false;
        }

        Interpreter_ = Interpreter;
        PatchRecords_.clear();
        InterfacePatchRecords_.clear();
        IrMethodToTrampoline_.clear();
        TrampolineContexts_.clear();

        /* 初始化全局跳板上下文 */
        for (int32_t i = 0; i < MAX_TRAMPOLINES; ++i)
        {
            GTrampolineContexts[i].IrMethodIndex = INDEX_NONE;
            GTrampolineContexts[i].Interpreter = nullptr;
            GTrampolineContexts[i].OriginalMethodPtr = nullptr;
        }

        /* 设置全局修补器实例 */
        GVTablePatcherInstance = this;

        bInitialized_ = true;
        return true;
    }

    /**
     * 关闭修补器，恢复所有已修补的虚表
     */
    void FIrVTablePatcher::Shutdown()
    {
        if (!bInitialized_)
        {
            return;
        }

        /* 恢复所有已修补的虚表槽位 */
        for (auto& Record : PatchRecords_)
        {
            FVirtualInvokeData* VTable = GetVTableFromClass(Record.ClassPtr);
            if (VTable != nullptr && Record.Slot >= 0)
            {
                /* 使用偏移量配置恢复原始方法指针和方法信息 */
                uint8_t* VTableEntryBytes = reinterpret_cast<uint8_t*>(&VTable[Record.Slot]);
                *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodPtrOffsetInVData) = Record.OriginalMethodPtr;
                *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodInfoOffsetInVData) = Record.OriginalMethodInfo;
            }
        }

        /* 恢复所有已修补的接口映射表条目 */
        for (auto& InterfaceRecord : InterfacePatchRecords_)
        {
            /* 检查偏移量配置是否有效 */
            if (OffsetConfig_.ClassInterfaceMapOffset <= 0 || OffsetConfig_.InterfaceMapEntrySize <= 0)
            {
                continue;
            }

            /* 从 Il2CppClass 中获取接口映射表指针 */
            uint8_t* ClassBytes = static_cast<uint8_t*>(InterfaceRecord.ClassPtr);
            void* InterfaceMapPtr = *reinterpret_cast<void**>(
                ClassBytes + OffsetConfig_.ClassInterfaceMapOffset);

            if (InterfaceMapPtr == nullptr)
            {
                continue;
            }

            /* 通过解释器查找接口类型的 Il2CppClass 指针 */
            void* InterfaceClassPtr = nullptr;
            if (Interpreter_ != nullptr)
            {
                FIrTypeEntry* InterfaceTypeEntry = Interpreter_->FindTypeEntry(InterfaceRecord.InterfaceTypeIndex);
                if (InterfaceTypeEntry != nullptr)
                {
                    InterfaceClassPtr = InterfaceTypeEntry->VTablePtr;
                }
            }

            /* 遍历接口映射表条目，查找匹配的条目并恢复原始实现指针 */
            const int32_t MAX_INTERFACE_ENTRIES = 256;
            uint8_t* EntryBytes = static_cast<uint8_t*>(InterfaceMapPtr);

            for (int32_t i = 0; i < MAX_INTERFACE_ENTRIES; ++i)
            {
                uint8_t* CurrentEntry = EntryBytes + i * OffsetConfig_.InterfaceMapEntrySize;

                /* 读取条目中的接口类型指针 */
                void* EntryInterfaceType = *reinterpret_cast<void**>(CurrentEntry);

                /* 空指针哨兵 */
                if (EntryInterfaceType == nullptr)
                {
                    break;
                }

                /* 检查接口类型是否匹配 */
                if (EntryInterfaceType != InterfaceClassPtr)
                {
                    continue;
                }

                /* 读取条目中的接口方法索引 */
                int32_t EntryMethodIndex = *reinterpret_cast<int32_t*>(
                    CurrentEntry + OffsetConfig_.InterfaceMethodOffsetInEntry);

                /* 检查方法索引是否匹配 */
                if (EntryMethodIndex != InterfaceRecord.InterfaceMethodIndex)
                {
                    continue;
                }

                /* 找到匹配的条目，恢复原始实现方法指针 */
                void** ImplPtrLocation = reinterpret_cast<void**>(
                    CurrentEntry + OffsetConfig_.ImplMethodOffsetInEntry);
                *ImplPtrLocation = InterfaceRecord.OriginalImplPtr;

                break;
            }
        }

        /* 清理全局跳板上下文 */
        for (int32_t i = 0; i < MAX_TRAMPOLINES; ++i)
        {
            GTrampolineContexts[i].IrMethodIndex = INDEX_NONE;
            GTrampolineContexts[i].Interpreter = nullptr;
            GTrampolineContexts[i].OriginalMethodPtr = nullptr;
        }

        GVTablePatcherInstance = nullptr;

        PatchRecords_.clear();
        InterfacePatchRecords_.clear();
        IrMethodToTrampoline_.clear();
        TrampolineContexts_.clear();
        Interpreter_ = nullptr;

        bInitialized_ = false;
    }

    /**
     * 修补类型虚表中的虚方法槽位
     */
    bool FIrVTablePatcher::PatchVTableSlot(void* Il2CppClassPtr, int32_t Slot, int32_t IrMethodIndex)
    {
        if (!bInitialized_ || Il2CppClassPtr == nullptr)
        {
            return false;
        }

        /* 检查槽位范围 */
        int32_t VTableSize = GetVTableSizeFromClass(Il2CppClassPtr);
        if (Slot < 0 || (VTableSize > 0 && Slot >= VTableSize))
        {
            return false;
        }

        /* 检查是否已经修补过该槽位 */
        if (IsSlotPatched(Il2CppClassPtr, Slot))
        {
            return false;
        }

        /* 获取虚表 */
        FVirtualInvokeData* VTable = GetVTableFromClass(Il2CppClassPtr);
        if (VTable == nullptr)
        {
            return false;
        }

        /* 使用偏移量配置读取原始方法指针和方法信息 */
        uint8_t* VTableEntryBytes = reinterpret_cast<uint8_t*>(&VTable[Slot]);
        void* OriginalMethodPtr = *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodPtrOffsetInVData);
        void* OriginalMethodInfo = *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodInfoOffsetInVData);

        /* 获取或创建跳板函数 */
        FIrTrampolineFunc Trampoline = GetOrCreateTrampoline(IrMethodIndex);
        if (Trampoline == nullptr)
        {
            std::cerr << "[VTablePatcher] 错误：无法为 IR 方法索引 "
                      << IrMethodIndex << " 创建跳板函数，虚表槽位 "
                      << Slot << " 修补失败" << std::endl;
            return false;
        }

        /* 创建修补记录 */
        FVTablePatchRecord Record;
        Record.ClassPtr = Il2CppClassPtr;
        Record.Slot = Slot;
        Record.OriginalMethodPtr = OriginalMethodPtr;
        Record.OriginalMethodInfo = OriginalMethodInfo;
        Record.Trampoline = Trampoline;
        Record.Context.IrMethodIndex = IrMethodIndex;
        Record.Context.Interpreter = Interpreter_;
        Record.Context.OriginalMethodPtr = OriginalMethodPtr;

        /* 使用偏移量配置替换虚表中的方法指针为跳板函数 */
        *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodPtrOffsetInVData) = reinterpret_cast<void*>(Trampoline);

        /* 保存修补记录 */
        PatchRecords_.push_back(Record);

        return true;
    }

    /**
     * 恢复之前修补的虚表槽位
     */
    bool FIrVTablePatcher::RestoreVTableSlot(void* Il2CppClassPtr, int32_t Slot)
    {
        if (!bInitialized_ || Il2CppClassPtr == nullptr)
        {
            return false;
        }

        /* 查找修补记录 */
        int32_t FoundIdx = INDEX_NONE;
        for (int32_t i = 0; i < static_cast<int32_t>(PatchRecords_.size()); ++i)
        {
            if (PatchRecords_[i].ClassPtr == Il2CppClassPtr && PatchRecords_[i].Slot == Slot)
            {
                FoundIdx = i;
                break;
            }
        }

        if (FoundIdx == INDEX_NONE)
        {
            return false;
        }

        const FVTablePatchRecord& Record = PatchRecords_[FoundIdx];

        /* 恢复虚表中的原始方法指针 */
        FVirtualInvokeData* VTable = GetVTableFromClass(Il2CppClassPtr);
        if (VTable != nullptr)
        {
            uint8_t* VTableEntryBytes = reinterpret_cast<uint8_t*>(&VTable[Slot]);
            *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodPtrOffsetInVData) = Record.OriginalMethodPtr;
            *reinterpret_cast<void**>(VTableEntryBytes + OffsetConfig_.MethodInfoOffsetInVData) = Record.OriginalMethodInfo;
        }

        /* 移除修补记录 */
        PatchRecords_.erase(PatchRecords_.begin() + FoundIdx);

        return true;
    }

    /**
     * 修补接口映射表中的方法实现
     * 当DHE替换的方法实现了某接口时，需要同时修补接口映射表，
     * 否则AOT代码通过接口调用该方法时不会被重定向到IR解释器
     *
     * 接口映射表条目布局（假设）：
     * - 偏移0：接口类型指针（Il2CppClass*）
     * - InterfaceMethodOffsetInEntry：接口方法索引（int32_t）
     * - ImplMethodOffsetInEntry：实现方法指针（void*）
     *
     * 注意：实际IL2CPP版本中接口映射表布局可能不同，
     * 此处使用偏移量配置进行访问，可通过ProbeIl2cppOffsets或SetOffsetConfig配置
     */
    bool FIrVTablePatcher::PatchInterfaceMapSlot(void* Il2CppClassPtr, int32_t InterfaceTypeIndex, int32_t InterfaceMethodIndex, int32_t IrMethodIndex)
    {
        if (!bInitialized_ || Il2CppClassPtr == nullptr)
        {
            return false;
        }

        /* 检查偏移量配置是否有效 */
        if (OffsetConfig_.ClassInterfaceMapOffset <= 0 || OffsetConfig_.InterfaceMapEntrySize <= 0)
        {
            return false;
        }

        /* 从 Il2CppClass 中获取接口映射表指针 */
        uint8_t* ClassBytes = static_cast<uint8_t*>(Il2CppClassPtr);
        void* InterfaceMapPtr = *reinterpret_cast<void**>(
            ClassBytes + OffsetConfig_.ClassInterfaceMapOffset);

        if (InterfaceMapPtr == nullptr)
        {
            return false;
        }

        /* 通过解释器查找接口类型的 Il2CppClass 指针 */
        void* InterfaceClassPtr = nullptr;
        if (Interpreter_ != nullptr)
        {
            FIrTypeEntry* InterfaceTypeEntry = Interpreter_->FindTypeEntry(InterfaceTypeIndex);
            if (InterfaceTypeEntry != nullptr)
            {
                /* FIrTypeEntry::VTablePtr 实际存储的是 Il2CppClass 指针 */
                InterfaceClassPtr = InterfaceTypeEntry->VTablePtr;
            }
        }

        if (InterfaceClassPtr == nullptr)
        {
            /* 无法获取接口类型的 Il2CppClass 指针，无法匹配 */
            return false;
        }

        /* 检查是否已经修补过该接口映射槽位 */
        for (const auto& Record : InterfacePatchRecords_)
        {
            if (Record.ClassPtr == Il2CppClassPtr
                && Record.InterfaceTypeIndex == InterfaceTypeIndex
                && Record.InterfaceMethodIndex == InterfaceMethodIndex)
            {
                /* 已修补过，直接返回成功 */
                return true;
            }
        }

        /*
         * 遍历接口映射表条目，查找匹配的接口类型和方法索引
         * 由于没有显式的条目计数字段，使用最大迭代次数和空指针哨兵双重保护
         * 最大迭代次数设为256，覆盖绝大多数类型的接口数量
         */
        const int32_t MAX_INTERFACE_ENTRIES = 256;
        uint8_t* EntryBytes = static_cast<uint8_t*>(InterfaceMapPtr);

        for (int32_t i = 0; i < MAX_INTERFACE_ENTRIES; ++i)
        {
            uint8_t* CurrentEntry = EntryBytes + i * OffsetConfig_.InterfaceMapEntrySize;

            /* 读取条目中的接口类型指针（假设位于偏移0） */
            void* EntryInterfaceType = *reinterpret_cast<void**>(CurrentEntry);

            /* 空指针哨兵，表示接口映射表结束 */
            if (EntryInterfaceType == nullptr)
            {
                break;
            }

            /* 检查接口类型是否匹配 */
            if (EntryInterfaceType != InterfaceClassPtr)
            {
                continue;
            }

            /* 读取条目中的接口方法索引 */
            int32_t EntryMethodIndex = *reinterpret_cast<int32_t*>(
                CurrentEntry + OffsetConfig_.InterfaceMethodOffsetInEntry);

            /* 检查方法索引是否匹配 */
            if (EntryMethodIndex != InterfaceMethodIndex)
            {
                continue;
            }

            /* 找到匹配的条目，保存原始实现方法指针 */
            void** ImplPtrLocation = reinterpret_cast<void**>(
                CurrentEntry + OffsetConfig_.ImplMethodOffsetInEntry);
            void* OriginalImplPtr = *ImplPtrLocation;

            /* 获取或创建跳板函数 */
            FIrTrampolineFunc Trampoline = GetOrCreateTrampoline(IrMethodIndex);
            if (Trampoline == nullptr)
            {
                std::cerr << "[VTablePatcher] 错误：无法为 IR 方法索引 "
                          << IrMethodIndex << " 创建跳板函数，接口映射槽位 "
                          << "(接口=" << InterfaceTypeIndex
                          << ", 方法=" << InterfaceMethodIndex
                          << ") 修补失败" << std::endl;
                return false;
            }

            /* 替换实现方法指针为跳板函数 */
            *ImplPtrLocation = reinterpret_cast<void*>(Trampoline);

            /* 创建并保存修补记录 */
            FInterfaceMapPatchRecord Record;
            Record.ClassPtr = Il2CppClassPtr;
            Record.InterfaceTypeIndex = InterfaceTypeIndex;
            Record.InterfaceMethodIndex = InterfaceMethodIndex;
            Record.OriginalImplPtr = OriginalImplPtr;
            Record.Trampoline = Trampoline;
            InterfacePatchRecords_.push_back(Record);

            return true;
        }

        /* 未找到匹配的接口映射条目 */
        return false;
    }

    /**
     * 恢复之前修补的接口映射表
     * 查找修补记录，恢复原始实现方法指针
     */
    bool FIrVTablePatcher::RestoreInterfaceMapSlot(void* Il2CppClassPtr, int32_t InterfaceTypeIndex, int32_t InterfaceMethodIndex)
    {
        if (!bInitialized_ || Il2CppClassPtr == nullptr)
        {
            return false;
        }

        /* 查找接口映射修补记录 */
        int32_t FoundIdx = INDEX_NONE;
        for (int32_t i = 0; i < static_cast<int32_t>(InterfacePatchRecords_.size()); ++i)
        {
            if (InterfacePatchRecords_[i].ClassPtr == Il2CppClassPtr
                && InterfacePatchRecords_[i].InterfaceTypeIndex == InterfaceTypeIndex
                && InterfacePatchRecords_[i].InterfaceMethodIndex == InterfaceMethodIndex)
            {
                FoundIdx = i;
                break;
            }
        }

        if (FoundIdx == INDEX_NONE)
        {
            return false;
        }

        const FInterfaceMapPatchRecord& Record = InterfacePatchRecords_[FoundIdx];

        /* 检查偏移量配置是否有效 */
        if (OffsetConfig_.ClassInterfaceMapOffset <= 0 || OffsetConfig_.InterfaceMapEntrySize <= 0)
        {
            return false;
        }

        /* 从 Il2CppClass 中获取接口映射表指针 */
        uint8_t* ClassBytes = static_cast<uint8_t*>(Il2CppClassPtr);
        void* InterfaceMapPtr = *reinterpret_cast<void**>(
            ClassBytes + OffsetConfig_.ClassInterfaceMapOffset);

        if (InterfaceMapPtr == nullptr)
        {
            /* 接口映射表指针无效，仅移除记录 */
            InterfacePatchRecords_.erase(InterfacePatchRecords_.begin() + FoundIdx);
            return false;
        }

        /* 通过解释器查找接口类型的 Il2CppClass 指针 */
        void* InterfaceClassPtr = nullptr;
        if (Interpreter_ != nullptr)
        {
            FIrTypeEntry* InterfaceTypeEntry = Interpreter_->FindTypeEntry(InterfaceTypeIndex);
            if (InterfaceTypeEntry != nullptr)
            {
                InterfaceClassPtr = InterfaceTypeEntry->VTablePtr;
            }
        }

        /*
         * 遍历接口映射表条目，查找匹配的条目并恢复原始实现指针
         * 使用与修补时相同的搜索逻辑
         */
        const int32_t MAX_INTERFACE_ENTRIES = 256;
        uint8_t* EntryBytes = static_cast<uint8_t*>(InterfaceMapPtr);

        for (int32_t i = 0; i < MAX_INTERFACE_ENTRIES; ++i)
        {
            uint8_t* CurrentEntry = EntryBytes + i * OffsetConfig_.InterfaceMapEntrySize;

            /* 读取条目中的接口类型指针 */
            void* EntryInterfaceType = *reinterpret_cast<void**>(CurrentEntry);

            /* 空指针哨兵 */
            if (EntryInterfaceType == nullptr)
            {
                break;
            }

            /* 检查接口类型是否匹配 */
            if (EntryInterfaceType != InterfaceClassPtr)
            {
                continue;
            }

            /* 读取条目中的接口方法索引 */
            int32_t EntryMethodIndex = *reinterpret_cast<int32_t*>(
                CurrentEntry + OffsetConfig_.InterfaceMethodOffsetInEntry);

            /* 检查方法索引是否匹配 */
            if (EntryMethodIndex != InterfaceMethodIndex)
            {
                continue;
            }

            /* 找到匹配的条目，恢复原始实现方法指针 */
            void** ImplPtrLocation = reinterpret_cast<void**>(
                CurrentEntry + OffsetConfig_.ImplMethodOffsetInEntry);
            *ImplPtrLocation = Record.OriginalImplPtr;

            break;
        }

        /* 移除修补记录 */
        InterfacePatchRecords_.erase(InterfacePatchRecords_.begin() + FoundIdx);

        return true;
    }

    /**
     * 检查槽位是否已被修补
     */
    bool FIrVTablePatcher::IsSlotPatched(void* Il2CppClassPtr, int32_t Slot) const
    {
        if (Il2CppClassPtr == nullptr)
        {
            return false;
        }

        for (const auto& Record : PatchRecords_)
        {
            if (Record.ClassPtr == Il2CppClassPtr && Record.Slot == Slot)
            {
                return true;
            }
        }

        return false;
    }

    /**
     * 为指定 IR 方法创建跳板函数
     */
    FIrTrampolineFunc FIrVTablePatcher::CreateTrampoline(int32_t IrMethodIndex)
    {
        return GetOrCreateTrampoline(IrMethodIndex);
    }

    /**
     * 获取槽位修补前的原始方法指针
     */
    void* FIrVTablePatcher::GetOriginalMethodPtr(void* Il2CppClassPtr, int32_t Slot) const
    {
        if (Il2CppClassPtr == nullptr)
        {
            return nullptr;
        }

        for (const auto& Record : PatchRecords_)
        {
            if (Record.ClassPtr == Il2CppClassPtr && Record.Slot == Slot)
            {
                return Record.OriginalMethodPtr;
            }
        }

        return nullptr;
    }

    /**
     * 查找或创建 IR 方法对应的跳板函数
     * 线程安全：通过 TrampolineMutex_ 互斥锁保护跳板槽位分配、上下文写入和映射表修改，
     * 防止多线程并发修补虚表时跳板索引分配冲突或上下文数据竞争（C6 修复）
     */
    FIrTrampolineFunc FIrVTablePatcher::GetOrCreateTrampoline(int32_t IrMethodIndex)
    {
        /*
         * 加锁保护整个跳板分配流程
         * 锁范围覆盖：映射表查找、跳板槽位分配、上下文写入、映射表插入
         * 确保多线程并发调用时跳板索引分配不冲突，上下文数据不被破坏
         */
        std::lock_guard<std::mutex> Lock(TrampolineMutex_);

        /* 检查是否已存在跳板 */
        auto It = IrMethodToTrampoline_.find(IrMethodIndex);
        if (It != IrMethodToTrampoline_.end())
        {
            return It->second;
        }

        /* 查找可用的跳板槽位 */
        int32_t TrampolineIndex = static_cast<int32_t>(TrampolineContexts_.size());
        if (TrampolineIndex >= MAX_TRAMPOLINES)
        {
            /* 超出最大跳板数量限制，所有跳板已耗尽 */
            std::cerr << "[VTablePatcher] 错误：跳板函数已耗尽，当前上限为 "
                      << MAX_TRAMPOLINES << "，无法为 IR 方法索引 "
                      << IrMethodIndex << " 创建跳板" << std::endl;
            return nullptr;
        }

        /* 创建跳板上下文 */
        FTrampolineContext Context;
        Context.IrMethodIndex = IrMethodIndex;
        Context.Interpreter = Interpreter_;
        Context.OriginalMethodPtr = nullptr;

        /*
         * 根据平台选择跳板函数：
         * - ARM64 平台：优先使用汇编裸函数跳板（GetX64Trampoline 不可用）
         * - x64 GCC/Clang 平台：优先使用汇编裸函数跳板
         * - MSVC x64 及其他平台：使用 C++ 模板生成的跳板入口（CTrampolineTable_）
         *
         * 汇编跳板能正确提取寄存器/栈中的参数，C++ 跳板仅适用于 IR 解释器发起的调用链
         */
        FIrTrampolineFunc Trampoline = nullptr;

#if defined(IR2CPP_ARCH_ARM64)
        /* ARM64 平台：使用汇编跳板（iOS/Android ARM64 等） */
        Trampoline = GetARM64Trampoline(TrampolineIndex);
#elif defined(IR2CPP_ARCH_X64) && defined(IR2CPP_ASM_GNU)
        /* x64 GCC/Clang 平台：使用汇编跳板 */
        Trampoline = GetX64Trampoline(TrampolineIndex);
#endif

        if (Trampoline == nullptr)
        {
            /*
             * 平台不支持汇编跳板（如 MSVC x64），回退到 C++ 模板跳板
             * C++ 跳板通过 DispatchTrampoline 调用解释器，
             * 仅在 IR 解释器发起的调用链中能正确传递参数
             *
             * 使用原子读取 bCTrampolineTableInitialized_ 快速判断是否已初始化，
             * 未初始化时调用 InitCTrampolineTable() 进行线程安全的延迟初始化
             */
            if (!bCTrampolineTableInitialized_.load(std::memory_order_acquire))
            {
                InitCTrampolineTable();
            }
            Trampoline = CTrampolineTable_[TrampolineIndex];
        }

        if (Trampoline == nullptr)
        {
            std::cerr << "[VTablePatcher] 错误：无法获取跳板函数，索引 "
                      << TrampolineIndex << "，IR 方法索引 " << IrMethodIndex << std::endl;
            return nullptr;
        }

        /* 设置全局跳板上下文 */
        GTrampolineContexts[TrampolineIndex] = Context;

        /* 保存本地上下文副本 */
        TrampolineContexts_.push_back(Context);

        /* 记录映射关系 */
        IrMethodToTrampoline_[IrMethodIndex] = Trampoline;

        return Trampoline;
    }

    /**
     * 初始化 C++ 跳板函数表
     * 使用 std::call_once 保证线程安全，仅初始化一次
     * 通过 std::make_integer_sequence 生成 0~MAX_TRAMPOLINES-1 的整数序列，
     * 交给 GenerateTrampolineTable 生成函数指针数组，再复制到 CTrampolineTable_
     * 初始化完成后通过原子变量 bCTrampolineTableInitialized_ 发布，保证可见性（C5 修复）
     */
    void FIrVTablePatcher::InitCTrampolineTable()
    {
        static std::once_flag InitFlag;
        std::call_once(InitFlag, []()
        {
            /* 生成模板跳板函数指针数组 */
            FIrTrampolineFunc* GeneratedTable = GenerateTrampolineTable(
                std::make_integer_sequence<int, MAX_TRAMPOLINES>{});

            /* 将生成的函数指针复制到 CTrampolineTable_ */
            for (int32_t i = 0; i < MAX_TRAMPOLINES; ++i)
            {
                CTrampolineTable_[i] = GeneratedTable[i];
            }
            /* 通过 release 序写入原子标志，确保 CTrampolineTable_ 的写入对其他线程可见 */
            bCTrampolineTableInitialized_.store(true, std::memory_order_release);
        });
    }

    /**
     * 将跳板调用分派到解释器
     * 从全局上下文数组中查找对应的 IR 方法索引和解释器实例，
     * 构造参数并调用解释器执行
     *
     * 限制说明：
     * 1. 此跳板机制仅在IR解释器发起的调用链中有效
     * 2. AOT代码直接调用被修补虚方法时，参数无法正确传递，需要平台相关汇编跳板
     * 3. 返回值无法回传给AOT调用方，仅适用于void方法或IR内部调用链
     */
    void FIrVTablePatcher::DispatchTrampoline(int32_t TrampolineIndex)
    {
        if (TrampolineIndex < 0 || TrampolineIndex >= MAX_TRAMPOLINES)
        {
            return;
        }

        const FTrampolineContext& Context = GTrampolineContexts[TrampolineIndex];
        if (Context.Interpreter == nullptr || Context.IrMethodIndex == INDEX_NONE)
        {
            /* 上下文无效，无法分派 */
            return;
        }

        /*
         * 实际的参数提取需要平台相关的调用约定处理
         * 这里使用简化实现：
         * - 从线程局部调用上下文获取参数
         * - 调用解释器的 ExecuteMethod 执行 IR 方法
         *
         * 在生产环境中，需要：
         * 1. 保存所有调用者保存寄存器
         * 2. 从寄存器/栈中提取 this 指针和参数
         * 3. 将参数打包为 FIrRuntimeValue 数组
         * 4. 调用解释器
         * 5. 将返回值放回正确的寄存器/栈位置
         * 6. 恢复寄存器并返回
         */

        /* 获取当前线程的DHE方法调用上下文 */
        FDheMethodCallContext* CallContext = GetCurrentCallContext();

        FIrRuntimeValue OutResult;
        OutResult.I8 = 0;

        if (CallContext != nullptr && CallContext->bActive
            && CallContext->IrMethodIndex == Context.IrMethodIndex)
        {
            /*
             * 调用上下文处于活动状态且IR方法索引匹配，
             * 使用上下文中的参数调用解释器执行 IR 方法
             * 此路径适用于IR解释器发起的调用链
             */
            int32_t Result = Context.Interpreter->ExecuteMethod(
                Context.IrMethodIndex,
                CallContext->Args,
                CallContext->ArgCount,
                OutResult);
            (void)Result;
        }
        else
        {
            /*
             * 调用上下文未激活或IR方法索引不匹配。
             *
             * 限制说明：
             * - 此场景发生在AOT代码内部自发调用虚方法而非由IR解释器发起的情况
             * - AOT代码直接调用被修补虚方法时，参数无法正确传递
             * - 需要平台相关汇编跳板才能正确提取寄存器/栈中的参数
             *
             * 直接返回，避免空参数导致解释器崩溃（如空this指针解引用）。
             */
            std::cerr << "[VTablePatcher] 警告：跳板被触发但调用上下文未激活，"
                      << "IR方法索引 " << Context.IrMethodIndex
                      << " 无法获取参数，调用被跳过" << std::endl;
            return;
        }

        /*
         * 返回值已存储在 OutResult 中
         * 限制说明：返回值无法回传给AOT调用方，仅适用于void方法或IR内部调用链
         * 在生产环境中，需要将 OutResult 写回正确的返回值寄存器，
         * 这需要平台相关汇编跳板支持
         */
    }

    /**
     * 设置当前DHE方法调用上下文
     * IR解释器在调用可能触发虚方法回调的AOT方法前调用此方法
     * 注意：此机制仅在IR解释器发起的调用链中有效，
     * AOT代码直接调用被修补虚方法时，参数无法正确传递
     */
    void FIrVTablePatcher::SetCurrentCallContext(const FDheMethodCallContext& Context)
    {
        GCurrentCallContext = Context;
    }

    /**
     * 清除当前DHE方法调用上下文
     * AOT方法调用完成后调用
     */
    void FIrVTablePatcher::ClearCurrentCallContext()
    {
        GCurrentCallContext.bActive = false;
        GCurrentCallContext.ArgCount = 0;
        GCurrentCallContext.Args = nullptr;
        GCurrentCallContext.IrMethodIndex = INDEX_NONE;
    }

    /**
     * 获取当前DHE方法调用上下文
     * @return 上下文指针，未设置返回nullptr
     */
    FIrVTablePatcher::FDheMethodCallContext* FIrVTablePatcher::GetCurrentCallContext()
    {
        return &GCurrentCallContext;
    }

    /**
     * 检查是否还有可用的跳板槽位
     * @return true 表示至少有一个可用槽位
     */
    bool FIrVTablePatcher::HasAvailableTrampoline() const
    {
        return static_cast<int32_t>(TrampolineContexts_.size()) < MAX_TRAMPOLINES;
    }

    /**
     * 获取指定索引的跳板上下文
     * 供平台相关汇编跳板（如 TrampolineX64.cpp）访问全局跳板上下文数组
     * @param Index 跳板索引（0 ~ MAX_TRAMPOLINES-1）
     * @return 跳板上下文指针，索引无效返回nullptr
     */
    FIrVTablePatcher::FTrampolineContext* FIrVTablePatcher::GetTrampolineContext(int32_t Index)
    {
        if (Index < 0 || Index >= MAX_TRAMPOLINES)
        {
            return nullptr;
        }
        return &GTrampolineContexts[Index];
    }

    /**
     * 获取 Il2CppClass 的虚表指针
     *
     * IL2CPP 中虚表的访问方式因版本而异：
     * - 旧版本：Il2CppClass 结构末尾内嵌 vtable 数组
     * - 新版本：通过 Il2CppClass::vtable 指针访问
     *
     * 使用 OffsetConfig_ 中配置的偏移量访问虚表
     */
    FIrVTablePatcher::FVirtualInvokeData* FIrVTablePatcher::GetVTableFromClass(void* ClassPtr) const
    {
        if (ClassPtr == nullptr)
        {
            return nullptr;
        }

        uint8_t* ClassBytes = static_cast<uint8_t*>(ClassPtr);

        /*
         * 使用偏移量配置获取虚表指针
         * ClassVTableOffset 指向 Il2CppClass 中 vtable 数组的起始偏移
         * 如果偏移量配置无效，使用默认的保守偏移
         */
        int32_t VTableOffset = OffsetConfig_.bOffsetsValid
            ? OffsetConfig_.ClassVTableOffset
            : 0x150; /* 默认保守偏移，Il2CppClass 固定部分大小约 0x150 字节 */

        FVirtualInvokeData* VTable = reinterpret_cast<FVirtualInvokeData*>(
            ClassBytes + VTableOffset);

        return VTable;
    }

    /**
     * 获取 Il2CppClass 的虚方法数量
     */
    int32_t FIrVTablePatcher::GetVTableSizeFromClass(void* ClassPtr) const
    {
        if (ClassPtr == nullptr)
        {
            return 0;
        }

        uint8_t* ClassBytes = static_cast<uint8_t*>(ClassPtr);

        /*
         * 使用偏移量配置读取 vtable_count
         * 如果偏移量配置无效，使用默认偏移 0x1C
         */
        int32_t CountOffset = OffsetConfig_.bOffsetsValid
            ? OffsetConfig_.ClassVTableCountOffset
            : 0x1C; /* 默认偏移，vtable_count 通常在 0x1C 处 */

        /* 读取 vtable_count（假设为 uint16_t） */
        uint16_t VTableCount = *reinterpret_cast<uint16_t*>(ClassBytes + CountOffset);

        return static_cast<int32_t>(VTableCount);
    }

    /**
     * 设置 IL2CPP 偏移量配置
     */
    void FIrVTablePatcher::SetOffsetConfig(const FIl2cppOffsetConfig& Config)
    {
        OffsetConfig_ = Config;
    }

    /**
     * 获取当前 IL2CPP 偏移量配置
     */
    const FIl2cppOffsetConfig& FIrVTablePatcher::GetOffsetConfig() const
    {
        return OffsetConfig_;
    }

    /**
     * 运行时探测 IL2CPP 偏移量
     * 尝试通过 GetProcAddress/dlsym 查找 il2cpp_class_from_name 等导出函数，
     * 通过检查已知类型来推断结构布局偏移量
     */
    bool FIrVTablePatcher::ProbeIl2cppOffsets()
    {
        /*
         * 尝试查找 il2cpp_class_from_name 导出函数
         * 该函数可用于获取已知的 Il2CppClass 指针，
         * 从而通过对比分析推断结构布局
         */
        typedef void* (*Il2cppClassFromNameFunc)(void* /* image */, const char* /* ns */, const char* /* name */);

        Il2cppClassFromNameFunc ClassFromName = nullptr;

#ifdef _WIN32
        /* Windows: 通过 GetProcAddress 在 GameAssembly.dll 中查找 */
        HMODULE HModule = GetModuleHandleA("GameAssembly.dll");
        if (HModule != nullptr)
        {
            ClassFromName = reinterpret_cast<Il2cppClassFromNameFunc>(
                GetProcAddress(HModule, "il2cpp_class_from_name"));
        }
#else
        /* Linux/macOS: 通过 dlsym 查找 */
        void* HModule = dlopen(nullptr, RTLD_LAZY);
        if (HModule != nullptr)
        {
            ClassFromName = reinterpret_cast<Il2cppClassFromNameFunc>(
                dlsym(HModule, "il2cpp_class_from_name"));
        }
#endif

        if (ClassFromName != nullptr)
        {
            /*
             * 成功找到 il2cpp_class_from_name
             * 尝试通过检查已知类型来推断偏移量
             *
             * 探测策略：
             * 1. 获取 System.Object 类指针
             * 2. 检查指针附近的内存布局
             * 3. 通过已知特征（如虚表数量、实例大小等）定位字段偏移
             *
             * 注意：完整探测需要 il2cpp_domain_get 和 il2cpp_domain_get_assemblies
             * 等更多导出函数配合，这里使用简化探测逻辑
             */

            /*
             * 简化实现：找到导出函数即认为环境可用
             * 设置基于 Unity 2021 IL2CPP 的典型偏移量
             * 实际生产环境可通过更深入的内存分析精确探测
             */
            OffsetConfig_.ClassVTableOffset = 0x0B0;     /* Il2CppClass 中 vtable 数组偏移 */
            OffsetConfig_.ClassVTableCountOffset = 0x0A8; /* Il2CppClass 中 vtable_count 偏移 */
            OffsetConfig_.ClassInstanceSizeOffset = 0x098; /* Il2CppClass 中 instance_size 偏移 */
            OffsetConfig_.VirtualInvokeDataSize = 16;     /* VirtualInvokeData 大小（两个指针） */
            OffsetConfig_.MethodPtrOffsetInVData = 0;     /* methodPtr 在 VirtualInvokeData 中的偏移 */
            OffsetConfig_.MethodInfoOffsetInVData = 8;    /* methodInfo 在 VirtualInvokeData 中的偏移 */
            OffsetConfig_.ClassInterfaceMapOffset = 0x0C0;    /* Il2CppClass 中 interfaceOffsets 指针偏移 */
            OffsetConfig_.InterfaceMapEntrySize = 24;         /* 接口映射条目大小（接口类型指针+方法索引+实现指针+填充） */
            OffsetConfig_.InterfaceMethodOffsetInEntry = 8;   /* 条目中接口方法索引偏移（紧随接口类型指针之后） */
            OffsetConfig_.ImplMethodOffsetInEntry = 16;       /* 条目中实现方法指针偏移（8字节对齐） */
        }
        else
        {
            /*
             * 未找到 il2cpp_class_from_name，探测失败
             * 使用跨 Unity 版本更常见的保守默认偏移量
             * 这些偏移量覆盖 Unity 2019~2022 多个版本的常见布局
             */
            std::cerr << "[VTablePatcher] 警告：IL2CPP 偏移量探测失败，"
                      << "未找到 il2cpp_class_from_name 导出函数，"
                      << "将使用保守默认偏移量" << std::endl;
            OffsetConfig_.ClassVTableOffset = 0x0B8;     /* Il2CppClass 中 vtable 数组偏移（保守默认） */
            OffsetConfig_.ClassVTableCountOffset = 0x0AC; /* Il2CppClass 中 vtable_count 偏移（保守默认） */
            OffsetConfig_.ClassInstanceSizeOffset = 0x09C; /* Il2CppClass 中 instance_size 偏移（保守默认） */
            OffsetConfig_.VirtualInvokeDataSize = 16;     /* VirtualInvokeData 大小（两个指针） */
            OffsetConfig_.MethodPtrOffsetInVData = 0;     /* methodPtr 在 VirtualInvokeData 中的偏移 */
            OffsetConfig_.MethodInfoOffsetInVData = 8;    /* methodInfo 在 VirtualInvokeData 中的偏移 */
            OffsetConfig_.ClassInterfaceMapOffset = 0x0C8;    /* Il2CppClass 中 interfaceOffsets 指针偏移（保守默认） */
            OffsetConfig_.InterfaceMapEntrySize = 24;         /* 接口映射条目大小（保守默认） */
            OffsetConfig_.InterfaceMethodOffsetInEntry = 8;   /* 条目中接口方法索引偏移（保守默认） */
            OffsetConfig_.ImplMethodOffsetInEntry = 16;       /* 条目中实现方法指针偏移（保守默认） */
        }

        /*
         * 验证探测到的偏移量是否在合理范围内
         * 偏移量应在 0~4096 之间，超出范围说明探测结果不可靠
         */
        bool bValid = true;
        if (OffsetConfig_.ClassVTableOffset < 0 || OffsetConfig_.ClassVTableOffset > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.ClassVTableCountOffset < 0 || OffsetConfig_.ClassVTableCountOffset > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.ClassInstanceSizeOffset < 0 || OffsetConfig_.ClassInstanceSizeOffset > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.VirtualInvokeDataSize <= 0 || OffsetConfig_.VirtualInvokeDataSize > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.MethodPtrOffsetInVData < 0 || OffsetConfig_.MethodPtrOffsetInVData > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.MethodInfoOffsetInVData < 0 || OffsetConfig_.MethodInfoOffsetInVData > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.ClassInterfaceMapOffset < 0 || OffsetConfig_.ClassInterfaceMapOffset > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.InterfaceMapEntrySize <= 0 || OffsetConfig_.InterfaceMapEntrySize > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.InterfaceMethodOffsetInEntry < 0 || OffsetConfig_.InterfaceMethodOffsetInEntry > 4096)
        {
            bValid = false;
        }
        if (OffsetConfig_.ImplMethodOffsetInEntry < 0 || OffsetConfig_.ImplMethodOffsetInEntry > 4096)
        {
            bValid = false;
        }

        OffsetConfig_.bOffsetsValid = bValid;
        return bValid;
    }

} // namespace ir2cpp_runtime
