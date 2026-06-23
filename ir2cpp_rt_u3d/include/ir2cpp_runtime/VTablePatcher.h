#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"

#ifdef _WIN32
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif
#include <atomic>
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * IL2CPP 偏移量配置结构体
     * 描述 IL2CPP 内部结构的字段偏移量
     * 不同 Unity/IL2CPP 版本偏移量可能不同
     */
    struct FIl2cppOffsetConfig
    {
        int32_t ClassVTableOffset = 0;       // Il2CppClass 中 vtable 指针的偏移
        int32_t ClassVTableCountOffset = 0;  // Il2CppClass 中 vtable_count 的偏移
        int32_t ClassInstanceSizeOffset = 0; // Il2CppClass 中 instance_size 的偏移
        int32_t VirtualInvokeDataSize = 0;   // VirtualInvokeData 结构体大小
        int32_t MethodPtrOffsetInVData = 0;  // VirtualInvokeData 中 methodPtr 的偏移
        int32_t MethodInfoOffsetInVData = 0; // VirtualInvokeData 中 methodInfo 的偏移
        int32_t ClassInterfaceMapOffset = 0;    // Il2CppClass 中 interface map 指针的偏移
        int32_t InterfaceMapEntrySize = 0;      // 接口映射条目大小
        int32_t InterfaceMethodOffsetInEntry = 0; // 条目中接口方法索引的偏移
        int32_t ImplMethodOffsetInEntry = 0;    // 条目中实现方法指针的偏移
        bool bOffsetsValid = false;          // 偏移量是否已成功探测
    };

    /**
     * IR解释器跳板函数类型
     * 当AOT代码通过虚表调用被替换的方法时，
     * 跳板函数将调用重定向到IR解释器
     */
    typedef void (*FIrTrampolineFunc)();

    /* 前向声明 */
    class FIrInterpreter;

    /**
     * 获取 ARM64 平台汇编跳板函数指针
     * 由 TrampolineARM64.cpp 实现，仅在 IR2CPP_ARCH_ARM64 平台可用
     * @param Index 跳板索引（0 ~ FIrVTablePatcher::MAX_TRAMPOLINES-1）
     * @return 跳板函数指针，索引无效或平台不支持返回 nullptr
     */
    FIrTrampolineFunc GetARM64Trampoline(int32_t Index);

    /**
     * 获取 x64 平台汇编跳板函数指针
     * 由 TrampolineX64.cpp 实现，仅在 IR2CPP_ARCH_X64 平台可用
     * @param Index 跳板索引（0 ~ FIrVTablePatcher::MAX_TRAMPOLINES-1）
     * @return 跳板函数指针，索引无效或平台不支持返回 nullptr
     */
    FIrTrampolineFunc GetX64Trampoline(int32_t Index);

    /**
     * 虚表修补器
     * 修改IL2CPP的虚函数表，将AOT虚方法重定向到IR解释器
     *
     * IL2CPP虚表布局（参考il2cpp-class-internals.h）：
     * - Il2CppClass::vtable 指向 VirtualInvokeData 数组
     * - 每个 VirtualInvokeData 包含: methodPtr (函数指针) 和 methodInfo (MethodInfo*)
     * - 修补时替换 methodPtr 为跳板函数，methodInfo 保留用于解析
     */
    class FIrVTablePatcher
    {
    public:
        /** 构造函数 */
        FIrVTablePatcher();

        /** 析构函数 */
        ~FIrVTablePatcher();

        /**
         * 初始化修补器，关联解释器实例
         * @param Interpreter IR 解释器指针
         * @return true 表示初始化成功
         */
        bool Initialize(FIrInterpreter* Interpreter);

        /**
         * 关闭修补器，恢复所有已修补的虚表
         */
        void Shutdown();

        /**
         * 修补类型虚表中的虚方法槽位
         * @param Il2CppClassPtr IL2CPP 类指针（Il2CppClass*）
         * @param Slot 虚方法槽位索引
         * @param IrMethodIndex 要重定向到的 IR 方法索引
         * @return true 表示修补成功
         */
        bool PatchVTableSlot(void* Il2CppClassPtr, int32_t Slot, int32_t IrMethodIndex);

        /**
         * 恢复之前修补的虚表槽位
         * @param Il2CppClassPtr IL2CPP 类指针
         * @param Slot 虚方法槽位索引
         * @return true 表示恢复成功
         */
        bool RestoreVTableSlot(void* Il2CppClassPtr, int32_t Slot);

        /**
         * 修补接口映射表中的方法实现
         * 当DHE替换的方法实现了某接口时，需要同时修补接口映射表
         * @param Il2CppClassPtr IL2CPP类指针
         * @param InterfaceTypeIndex 接口类型索引
         * @param InterfaceMethodIndex 接口方法索引
         * @param IrMethodIndex 要重定向到的IR方法索引
         * @return true 表示修补成功
         */
        bool PatchInterfaceMapSlot(void* Il2CppClassPtr, int32_t InterfaceTypeIndex, int32_t InterfaceMethodIndex, int32_t IrMethodIndex);

        /**
         * 恢复之前修补的接口映射表
         * @param Il2CppClassPtr IL2CPP类指针
         * @param InterfaceTypeIndex 接口类型索引
         * @param InterfaceMethodIndex 接口方法索引
         * @return true 表示恢复成功
         */
        bool RestoreInterfaceMapSlot(void* Il2CppClassPtr, int32_t InterfaceTypeIndex, int32_t InterfaceMethodIndex);

        /**
         * 检查槽位是否已被修补
         * @param Il2CppClassPtr IL2CPP 类指针
         * @param Slot 虚方法槽位索引
         * @return true 表示已修补
         */
        bool IsSlotPatched(void* Il2CppClassPtr, int32_t Slot) const;

        /**
         * 为指定 IR 方法创建跳板函数
         * 跳板函数保存原始参数并调用解释器
         * @param IrMethodIndex IR 方法索引
         * @return 跳板函数指针
         */
        FIrTrampolineFunc CreateTrampoline(int32_t IrMethodIndex);

        /**
         * 获取槽位修补前的原始方法指针
         * @param Il2CppClassPtr IL2CPP 类指针
         * @param Slot 虚方法槽位索引
         * @return 原始方法指针，未修补返回 nullptr
         */
        void* GetOriginalMethodPtr(void* Il2CppClassPtr, int32_t Slot) const;

        /**
         * 设置 IL2CPP 偏移量配置
         * @param Config 偏移量配置
         */
        void SetOffsetConfig(const FIl2cppOffsetConfig& Config);

        /**
         * 获取当前 IL2CPP 偏移量配置
         * @return 当前偏移量配置的常引用
         */
        const FIl2cppOffsetConfig& GetOffsetConfig() const;

        /**
         * 运行时探测 IL2CPP 偏移量
         * 尝试通过 GetProcAddress/dlsym 查找 il2cpp_class_from_name 等导出函数，
         * 通过检查已知类型来推断结构布局偏移量
         * @return true 表示探测成功
         */
        bool ProbeIl2cppOffsets();

        /**
         * 跳板上下文 - 保存跳板函数所需的数据
         */
        struct FTrampolineContext
        {
            int32_t IrMethodIndex;         // IR 方法索引
            FIrInterpreter* Interpreter;   // 解释器实例
            void* OriginalMethodPtr;       // 原始 AOT 方法指针
        };

        /**
         * DHE方法调用上下文
         * 记录当前正在执行的DHE替换方法的调用信息
         * 用于IR解释器调用AOT方法时传递参数给可能被修补的虚方法回调
         */
        struct FDheMethodCallContext
        {
            int32_t IrMethodIndex;           // 当前调用的IR方法索引
            FIrRuntimeValue* Args;           // 参数数组指针
            int32_t ArgCount;                // 参数数量
            bool bActive;                    // 是否处于活动状态

            /** 默认构造函数，初始化所有字段 */
            FDheMethodCallContext() : IrMethodIndex(INDEX_NONE), Args(nullptr), ArgCount(0), bActive(false) {}
        };

        /**
         * 最大跳板入口点数量
         * 限制说明：
         * - ARM64/x64(GCC/Clang)平台使用汇编裸函数跳板，由宏自动生成 MAX_TRAMPOLINES 个入口
         * - MSVC x64 及其他平台使用 C++ 模板生成的跳板入口（基于 std::integer_sequence）
         * - 跳板入口在编译期生成，运行时通过 DispatchTrampoline 分派到解释器
         * 如需支持更多方法，可增大此常量并重新编译
         */
        static constexpr int32_t MAX_TRAMPOLINES = 256;

        /**
         * 设置当前DHE方法调用上下文
         * IR解释器在调用可能触发虚方法回调的AOT方法前设置
         * @param Context 调用上下文
         */
        static void SetCurrentCallContext(const FDheMethodCallContext& Context);

        /**
         * 清除当前DHE方法调用上下文
         */
        static void ClearCurrentCallContext();

        /**
         * 获取当前DHE方法调用上下文
         * @return 上下文指针，未设置返回nullptr
         */
        static FDheMethodCallContext* GetCurrentCallContext();

        /**
         * 检查是否还有可用的跳板槽位
         * @return true 表示至少有一个可用槽位
         */
        bool HasAvailableTrampoline() const;

        /**
         * 获取指定索引的跳板上下文
         * 供平台相关汇编跳板代码（如ARM64/x64）访问跳板上下文数据，
         * 包括IR方法索引、解释器实例和原始方法指针
         * @param Index 跳板索引（0~MAX_TRAMPOLINES-1）
         * @return 跳板上下文指针，索引无效返回nullptr
         */
        static FTrampolineContext* GetTrampolineContext(int32_t Index);

    private:
        /**
         * 友元声明：模板跳板入口函数
         * 允许 TemplateTrampolineEntry<N> 访问私有静态成员 DispatchTrampoline，
         * 以便在不支持汇编跳板的平台（如 MSVC x64）通过 C++ 模板生成跳板入口
         * @tparam N 跳板索引（0 ~ MAX_TRAMPOLINES-1）
         */
        template <int N>
        friend void TemplateTrampolineEntry();

        /**
         * 友元声明：模板跳板表生成函数
         * 允许 GenerateTrampolineTable 访问类的内部类型，
         * 利用 std::integer_sequence 在编译期生成跳板函数指针数组
         * @tparam Is 跳板索引序列（0, 1, 2, ..., MAX_TRAMPOLINES-1）
         */
        template <int... Is>
        friend FIrTrampolineFunc* GenerateTrampolineTable(std::integer_sequence<int, Is...>);

        /**
         * 虚表修补记录
         */
        struct FVTablePatchRecord
        {
            void* ClassPtr;          // Il2CppClass 指针
            int32_t Slot;            // 虚方法槽位
            void* OriginalMethodPtr; // 修补前的原始方法指针
            void* OriginalMethodInfo; // 修补前的原始 MethodInfo
            FIrTrampolineFunc Trampoline; // 跳板函数
            FTrampolineContext Context;    // 跳板上下文
        };

        /**
         * 接口映射修补记录
         */
        struct FInterfaceMapPatchRecord
        {
            void* ClassPtr;              // Il2CppClass 指针
            int32_t InterfaceTypeIndex;  // 接口类型索引
            int32_t InterfaceMethodIndex;// 接口方法索引
            void* OriginalImplPtr;       // 修补前的原始实现方法指针
            FIrTrampolineFunc Trampoline; // 跳板函数
        };

        /**
         * VirtualInvokeData 结构布局
         * 对应 IL2CPP 的 VirtualInvokeData 结构
         * 包含方法指针和方法信息
         */
        struct FVirtualInvokeData
        {
            void* MethodPtr;    // 方法函数指针
            void* MethodInfo;   // MethodInfo 指针
        };

        /**
         * 查找或创建 IR 方法对应的跳板函数
         * @param IrMethodIndex IR 方法索引
         * @return 跳板函数指针
         */
        FIrTrampolineFunc GetOrCreateTrampoline(int32_t IrMethodIndex);

        /**
         * 将跳板调用分派到解释器
         * @param TrampolineIndex 跳板索引
         */
        static void DispatchTrampoline(int32_t TrampolineIndex);

        /**
         * 初始化 C++ 跳板函数表
         * 使用模板元编程（std::integer_sequence）在编译期生成 MAX_TRAMPOLINES 个跳板入口函数指针，
         * 填充 CTrampolineTable_ 数组。线程安全（使用 std::call_once）。
         * 仅在平台不支持汇编跳板（如 MSVC x64）时被调用。
         */
        static void InitCTrampolineTable();

        /**
         * 获取 Il2CppClass 的虚表指针
         * @param ClassPtr Il2CppClass 指针
         * @return 虚表指针（VirtualInvokeData 数组）
         */
        FVirtualInvokeData* GetVTableFromClass(void* ClassPtr) const;

        /**
         * 获取 Il2CppClass 的虚方法数量
         * @param ClassPtr Il2CppClass 指针
         * @return 虚方法数量
         */
        int32_t GetVTableSizeFromClass(void* ClassPtr) const;

        /** 解释器实例指针 */
        FIrInterpreter* Interpreter_;

        /** 修补记录数组 */
        TArray<FVTablePatchRecord> PatchRecords_;

        /** 接口映射修补记录数组 */
        TArray<FInterfaceMapPatchRecord> InterfacePatchRecords_;

        /** IR 方法索引到跳板函数的映射 */
        TMap<int32_t, FIrTrampolineFunc> IrMethodToTrampoline_;

        /** 跳板上下文数组 */
        TArray<FTrampolineContext> TrampolineContexts_;

        /** 是否已初始化 */
        bool bInitialized_;

        /** IL2CPP 偏移量配置 */
        FIl2cppOffsetConfig OffsetConfig_;

        /**
         * C++ 跳板函数指针表
         * 用于不支持汇编跳板的平台（如 MSVC x64）的回退方案
         * 由 InitCTrampolineTable() 通过模板元编程在编译期生成并填充
         * 每个元素指向一个调用 DispatchTrampoline(N) 的模板实例化函数
         */
        static FIrTrampolineFunc CTrampolineTable_[MAX_TRAMPOLINES];

        /**
         * C++ 跳板函数表是否已初始化标志
         * 使用 std::atomic<bool> 保证多线程环境下的原子读取，
         * 配合 std::call_once 实现线程安全的延迟初始化
         */
        static std::atomic<bool> bCTrampolineTableInitialized_;

        /**
         * 跳板分配互斥锁
         * 保护 GetOrCreateTrampoline 中的跳板槽位分配、上下文写入和映射表修改，
         * 防止多线程并发修补虚表时跳板索引分配冲突或上下文数据竞争
         */
        mutable std::mutex TrampolineMutex_;
    };

} // namespace ir2cpp_runtime
