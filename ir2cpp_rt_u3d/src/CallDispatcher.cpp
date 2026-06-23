#include "ir2cpp_runtime/CallDispatcher.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/GenericMethodCache.h"
#include "ir2cpp_runtime/VTablePatcher.h"

namespace ir2cpp_runtime
{

    // 静态成员初始化
    TMap<int32_t, FIrAotFunctionPtr> FIrCallDispatcher::AotFunctions_;
    TMap<int32_t, FIrDheReplacementInfo> FIrCallDispatcher::DheReplacements_;
    TMap<int32_t, TArray<FIrVTableEntry>> FIrCallDispatcher::VTables_;
    TMap<int32_t, TArray<FIrInterfaceMapEntry>> FIrCallDispatcher::InterfaceMaps_;
    FIrInterpreter* FIrCallDispatcher::Interpreter_ = nullptr;
    TSet<int32_t> FIrCallDispatcher::DelegateCombineIndices_;
    TSet<int32_t> FIrCallDispatcher::DelegateRemoveIndices_;
    std::shared_mutex FIrCallDispatcher::Mutex_;

    int32_t FIrCallDispatcher::DispatchCall(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 在锁内完成所有查找，避免持锁期间执行方法导致长时间持锁 
        // 内联IsAotMethod和GetAotFunction的查找逻辑，避免嵌套加锁 
        FIrAotFunctionPtr AotFuncPtr = nullptr;
        FIrInterpreter* LocalInterpreter = nullptr;
        int32_t IrMethodIndex = MethodIndex;       // 实际要执行的IR方法索引 
        bool bExecuteDheIr = false;                // 是否执行DHE替换的IR方法 
        int32_t DheMethodIndex = -1;               // DHE替换的IR方法索引 
        bool bExecuteAot = false;                  // 是否执行AOT方法 
        bool bExecuteIr = false;                   // 是否执行IR方法 

        {
            std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护查找操作 

            // 优先检查是否有DHE替换，DHE替换优先于AOT函数查找
            auto DheIt = DheReplacements_.find(MethodIndex);
            if (DheIt != DheReplacements_.end())
            {
                const FIrDheReplacementInfo& ReplacementInfo = DheIt->second;
                if (!ReplacementInfo.bIsAot && Interpreter_ != nullptr)
                {
                    // DHE替换为IR方法，委托给解释器执行替换后的IR方法
                    bExecuteDheIr = true;
                    DheMethodIndex = ReplacementInfo.MethodDefIndex;
                    LocalInterpreter = Interpreter_;
                }
                // 如果DHE替换为AOT方法，继续走AOT逻辑（通过AotFunctions_查找）
            }

            if (!bExecuteDheIr)
            {
                // 首先检查是否为AOT方法（内联IsAotMethod和GetAotFunction查找，避免嵌套加锁）
                auto AotIt = AotFunctions_.find(MethodIndex);
                if (AotIt != AotFunctions_.end())
                {
                    if (AotIt->second != nullptr)
                    {
                        AotFuncPtr = AotIt->second;
                        bExecuteAot = true;
                    }
                }

                if (!bExecuteAot)
                {
                    // IR方法：委托给解释器执行
                    if (Interpreter_ != nullptr)
                    {
                        LocalInterpreter = Interpreter_;
                        bExecuteIr = true;
                    }
                }
            }
        }  // 读锁释放

        // 在锁外执行方法，避免持锁期间长时间运行 
        if (bExecuteDheIr)
        {
            // DHE替换为IR方法，委托给解释器执行替换后的IR方法
            return LocalInterpreter->ExecuteMethod(DheMethodIndex, Args, ArgCount, OutResult);
        }

        if (bExecuteAot)
        {
            // 设置DHE方法调用上下文，供被修补虚方法的跳板函数获取参数 
            // 注意：此上下文仅提供当前调用的参数，AOT方法内部调用的虚方法参数可能不同 
            // 此机制仅在AOT方法直接转发参数给虚方法的场景下有效 
            FIrVTablePatcher::FDheMethodCallContext CallCtx;
            CallCtx.IrMethodIndex = MethodIndex;
            CallCtx.Args = Args;
            CallCtx.ArgCount = ArgCount;
            CallCtx.bActive = true;
            FIrVTablePatcher::SetCurrentCallContext(CallCtx);

            int32_t Result = AotFuncPtr(Args, ArgCount, OutResult);

            // 清除调用上下文 
            FIrVTablePatcher::ClearCurrentCallContext();

            return Result;
        }

        if (bExecuteIr)
        {
            // IR方法：委托给解释器执行
            return LocalInterpreter->ExecuteMethod(IrMethodIndex, Args, ArgCount, OutResult);
        }

        // 无解释器实例，无法执行
        OutResult.I4 = 0;
        return -1;
    }

    int32_t FIrCallDispatcher::DispatchGenericCall(int32_t OriginalMethodIndex,
        bool bIsMemberRef,
        const int32_t* TypeArgs, int32_t TypeArgCount,
        FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 参数校验：原始方法索引必须有效
        if (OriginalMethodIndex < 0)
        {
            OutResult.I4 = 0;
            return -1;
        }

        // 构造类型参数数组
        TArray<int32_t> TypeArgArray;
        if (TypeArgs != nullptr && TypeArgCount > 0)
        {
            TypeArgArray.reserve(TypeArgCount);
            for (int32_t i = 0; i < TypeArgCount; ++i)
            {
                TypeArgArray.push_back(TypeArgs[i]);
            }
        }

        // 通过泛型方法缓存查找或创建实例化条目
        // 传递bIsMemberRef标志，使缓存能够区分MethodDef和MemberRef索引 
        FGenericMethodEntry GenEntry;
        if (!FGenericMethodCache::Get().FindOrCreateInstantiation(
            OriginalMethodIndex, bIsMemberRef, TypeArgArray, GenEntry))
        {
            // 实例化失败
            OutResult.I4 = 0;
            return -1;
        }

        // 在锁内完成AOT函数查找和解释器指针读取，避免持锁期间执行方法 
        // 内联GetAotFunction查找逻辑，避免嵌套加锁 
        FIrAotFunctionPtr AotFuncPtr = nullptr;
        FIrInterpreter* LocalInterpreter = nullptr;
        bool bAotFuncFound = false;            // 是否找到AOT函数指针 
        bool bFallbackToDispatchCall = false;  // 是否回退到DispatchCall 
        bool bExecuteIr = false;               // 是否执行IR方法 

        {
            std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护查找操作 

            // AOT方法：通过函数指针调用（内联GetAotFunction查找，避免嵌套加锁）
            if (GenEntry.bIsAot)
            {
                auto AotIt = AotFunctions_.find(GenEntry.InstantiatedMethodIndex);
                if (AotIt != AotFunctions_.end() && AotIt->second != nullptr)
                {
                    AotFuncPtr = AotIt->second;
                    bAotFuncFound = true;
                }
                else
                {
                    // AOT函数指针未注册，回退到DispatchCall尝试（锁外调用，避免嵌套加锁）
                    bFallbackToDispatchCall = true;
                }
            }
            else
            {
                // IR方法：委托给解释器执行实例化方法
                if (Interpreter_ != nullptr)
                {
                    LocalInterpreter = Interpreter_;
                    bExecuteIr = true;
                }
            }
        }  // 读锁释放

        // 在锁外执行方法，避免持锁期间长时间运行 
        if (bAotFuncFound)
        {
            // 设置DHE方法调用上下文，供被修补虚方法的跳板函数获取参数 
            // 注意：此上下文仅提供当前调用的参数，AOT方法内部调用的虚方法参数可能不同 
            // 此机制仅在AOT方法直接转发参数给虚方法的场景下有效 
            FIrVTablePatcher::FDheMethodCallContext CallCtx;
            CallCtx.IrMethodIndex = GenEntry.InstantiatedMethodIndex;
            CallCtx.Args = Args;
            CallCtx.ArgCount = ArgCount;
            CallCtx.bActive = true;
            FIrVTablePatcher::SetCurrentCallContext(CallCtx);

            int32_t Result = AotFuncPtr(Args, ArgCount, OutResult);

            // 清除调用上下文 
            FIrVTablePatcher::ClearCurrentCallContext();

            return Result;
        }

        if (bFallbackToDispatchCall)
        {
            // AOT函数指针未注册，回退到DispatchCall尝试
            return DispatchCall(GenEntry.InstantiatedMethodIndex, Args, ArgCount, OutResult);
        }

        if (bExecuteIr)
        {
            // IR方法：委托给解释器执行实例化方法
            return LocalInterpreter->ExecuteMethod(
                GenEntry.InstantiatedMethodIndex, Args, ArgCount, OutResult);
        }

        // 无解释器实例，无法执行
        OutResult.I4 = 0;
        return -1;
    }

    int32_t FIrCallDispatcher::DispatchVirtualCall(int32_t TypeIndex, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 虚方法调用需要从对象的实际运行时类型解析
        // Args[0] 为 this 指针
        if (Args == nullptr || ArgCount < 1)
        {
            OutResult.I4 = 0;
            return -1;
        }

        void* ObjPtr = Args[0].Obj;
        if (ObjPtr == nullptr)
        {
            // 空引用调用虚方法
            OutResult.I4 = 0;
            return -1;
        }

        // 获取共享锁并传入ResolveAndCallVirtual，helper在查找完成后释放锁再执行方法 
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护虚表查找 
        return ResolveAndCallVirtual(Lock, ObjPtr, Slot, Args, ArgCount, OutResult);
    }

    int32_t FIrCallDispatcher::DispatchInterfaceCall(int32_t TypeIndex, int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 接口方法调用需要从对象的实际运行时类型解析
        // Args[0] 为 this 指针
        if (Args == nullptr || ArgCount < 1)
        {
            OutResult.I4 = 0;
            return -1;
        }

        void* ObjPtr = Args[0].Obj;
        if (ObjPtr == nullptr)
        {
            OutResult.I4 = 0;
            return -1;
        }

        // 获取共享锁并传入ResolveAndCallInterface，helper在查找完成后释放锁再执行方法 
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护接口映射查找 
        return ResolveAndCallInterface(Lock, ObjPtr, TypeIndex, MethodIndex, Args, ArgCount, OutResult);
    }

    void FIrCallDispatcher::RegisterAotFunction(int32_t MethodIndex, FIrAotFunctionPtr FuncPtr)
    {
        if (FuncPtr != nullptr)
        {
            std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护AotFunctions_写入 
            AotFunctions_[MethodIndex] = FuncPtr;
        }
    }

    bool FIrCallDispatcher::IsAotMethod(int32_t MethodIndex)
    {
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护AotFunctions_读取 
        return AotFunctions_.find(MethodIndex) != AotFunctions_.end();
    }

    void FIrCallDispatcher::RegisterVTable(int32_t TypeIndex, const FIrVTableEntry* Entries, int32_t EntryCount)
    {
        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护VTables_写入 
        TArray<FIrVTableEntry>& VTable = VTables_[TypeIndex];
        VTable.clear();
        VTable.reserve(EntryCount);
        for (int32_t i = 0; i < EntryCount; ++i)
        {
            VTable.push_back(Entries[i]);
        }
    }

    void FIrCallDispatcher::RegisterInterfaceMap(int32_t TypeIndex, const FIrInterfaceMapEntry* Entries, int32_t EntryCount)
    {
        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护InterfaceMaps_写入 
        TArray<FIrInterfaceMapEntry>& IfaceMap = InterfaceMaps_[TypeIndex];
        IfaceMap.clear();
        IfaceMap.reserve(EntryCount);
        for (int32_t i = 0; i < EntryCount; ++i)
        {
            IfaceMap.push_back(Entries[i]);
        }
    }

    void FIrCallDispatcher::SetInterpreter(FIrInterpreter* Interpreter)
    {
        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护Interpreter_写入 
        Interpreter_ = Interpreter;
    }

    FIrInterpreter* FIrCallDispatcher::GetInterpreter()
    {
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护Interpreter_读取 
        return Interpreter_;
    }

    FIrAotFunctionPtr FIrCallDispatcher::GetAotFunction(int32_t MethodIndex)
    {
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护AotFunctions_读取 
        auto It = AotFunctions_.find(MethodIndex);
        if (It != AotFunctions_.end())
        {
            return It->second;
        }
        return nullptr;
    }

    void FIrCallDispatcher::Clear()
    {
        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护所有清空操作
        AotFunctions_.clear();
        DheReplacements_.clear();
        VTables_.clear();
        InterfaceMaps_.clear();
        DelegateCombineIndices_.clear();
        DelegateRemoveIndices_.clear();
        Interpreter_ = nullptr;  // 重置解释器指针，避免Clear后DispatchCall使用悬垂指针
    }

    void FIrCallDispatcher::RegisterDheReplacement(int32_t MethodDefIndex, int32_t IrMethodDefIndex, bool bIsAot)
    {
        if (MethodDefIndex < 0)
        {
            return;
        }

        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护DheReplacements_写入
        // 将DHE替换方法轻量信息存入替换注册表
        // DispatchCall会优先查找此表，将调用路由到替换后的IR方法
        // 仅存储DispatchCall所需的最小字段（MethodDefIndex和bIsAot），避免悬垂指针风险
        FIrDheReplacementInfo Info;
        Info.MethodDefIndex = IrMethodDefIndex;
        Info.bIsAot = bIsAot;
        DheReplacements_[MethodDefIndex] = Info;
    }

    void FIrCallDispatcher::UnregisterDheReplacement(int32_t MethodDefIndex)
    {
        if (MethodDefIndex < 0)
        {
            return;
        }

        std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护DheReplacements_擦除 
        // 从DHE替换注册表中移除，恢复原始的AOT方法路由
        auto It = DheReplacements_.find(MethodDefIndex);
        if (It != DheReplacements_.end())
        {
            DheReplacements_.erase(It);
        }
    }

    void FIrCallDispatcher::RegisterDelegateCombine(int32_t MethodIdx)
    {
        if (MethodIdx >= 0)
        {
            std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护DelegateCombineIndices_插入 
            DelegateCombineIndices_.insert(MethodIdx);
        }
    }

    void FIrCallDispatcher::RegisterDelegateRemove(int32_t MethodIdx)
    {
        if (MethodIdx >= 0)
        {
            std::unique_lock<std::shared_mutex> Lock(Mutex_);  // 写锁，保护DelegateRemoveIndices_插入 
            DelegateRemoveIndices_.insert(MethodIdx);
        }
    }

    bool FIrCallDispatcher::IsDelegateCombine(int32_t MethodIdx)
    {
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护DelegateCombineIndices_读取 
        return DelegateCombineIndices_.find(MethodIdx) != DelegateCombineIndices_.end();
    }

    bool FIrCallDispatcher::IsDelegateRemove(int32_t MethodIdx)
    {
        std::shared_lock<std::shared_mutex> Lock(Mutex_);  // 读锁，保护DelegateRemoveIndices_读取 
        return DelegateRemoveIndices_.find(MethodIdx) != DelegateRemoveIndices_.end();
    }

    int32_t FIrCallDispatcher::ResolveAndCallVirtual(std::shared_lock<std::shared_mutex>& Lock, void* ObjPtr, int32_t Slot, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 注意：调用者必须持有 Mutex_ 的共享锁，本函数在虚表查找完成后释放锁，避免持锁期间执行方法 
        // 从对象头获取运行时类型索引
        FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjPtr) - 1;
        int32_t RuntimeTypeIndex = Header->TypeDefIndex;

        // 在虚表注册表中查找该类型的虚表
        auto It = VTables_.find(RuntimeTypeIndex);
        if (It == VTables_.end())
        {
            OutResult.I4 = 0;
            return -1;
        }

        TArray<FIrVTableEntry>& VTable = It->second;
        if (Slot < 0 || Slot >= static_cast<int32_t>(VTable.size()))
        {
            OutResult.I4 = 0;
            return -1;
        }

        // 拷贝虚表条目数据，避免持锁期间执行方法 
        FIrVTableEntry EntryCopy = VTable[Slot];
        Lock.unlock();  // 释放锁，避免持锁期间执行方法 

        // 如果有AOT函数指针，直接调用
        if (EntryCopy.FuncPtr != nullptr)
        {
            // 设置DHE方法调用上下文，供被修补虚方法的跳板函数获取参数 
            // 注意：此上下文仅提供当前调用的参数，AOT方法内部调用的虚方法参数可能不同 
            // 此机制仅在AOT方法直接转发参数给虚方法的场景下有效 
            FIrVTablePatcher::FDheMethodCallContext CallCtx;
            CallCtx.IrMethodIndex = EntryCopy.MethodIndex;
            CallCtx.Args = Args;
            CallCtx.ArgCount = ArgCount;
            CallCtx.bActive = true;
            FIrVTablePatcher::SetCurrentCallContext(CallCtx);

            int32_t Result = EntryCopy.FuncPtr(Args, ArgCount, OutResult);

            // 清除调用上下文 
            FIrVTablePatcher::ClearCurrentCallContext();

            return Result;
        }

        // 否则作为IR方法调用（DispatchCall会自行加锁）
        return DispatchCall(EntryCopy.MethodIndex, Args, ArgCount, OutResult);
    }

    int32_t FIrCallDispatcher::ResolveAndCallInterface(std::shared_lock<std::shared_mutex>& Lock, void* ObjPtr, int32_t TypeIndex, int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 注意：调用者必须持有 Mutex_ 的共享锁，本函数在接口映射查找完成后释放锁，避免持锁期间执行方法 
        // 从对象头获取运行时类型索引
        FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjPtr) - 1;
        int32_t RuntimeTypeIndex = Header->TypeDefIndex;

        // 在接口映射注册表中查找
        auto It = InterfaceMaps_.find(RuntimeTypeIndex);
        if (It == InterfaceMaps_.end())
        {
            OutResult.I4 = 0;
            return -1;
        }

        TArray<FIrInterfaceMapEntry>& IfaceMap = It->second;

        // 查找匹配的接口方法映射
        for (auto& Entry : IfaceMap)
        {
            if (Entry.InterfaceTypeIndex == TypeIndex && Entry.InterfaceMethodIndex == MethodIndex)
            {
                // 拷贝接口映射条目数据，避免持锁期间执行方法 
                FIrInterfaceMapEntry EntryCopy = Entry;
                Lock.unlock();  // 释放锁，避免持锁期间执行方法 

                // 如果有AOT函数指针，直接调用
                if (EntryCopy.FuncPtr != nullptr)
                {
                    // 设置DHE方法调用上下文，供被修补虚方法的跳板函数获取参数 
                    // 注意：此上下文仅提供当前调用的参数，AOT方法内部调用的虚方法参数可能不同 
                    // 此机制仅在AOT方法直接转发参数给虚方法的场景下有效 
                    FIrVTablePatcher::FDheMethodCallContext CallCtx;
                    CallCtx.IrMethodIndex = EntryCopy.ImplMethodIndex;
                    CallCtx.Args = Args;
                    CallCtx.ArgCount = ArgCount;
                    CallCtx.bActive = true;
                    FIrVTablePatcher::SetCurrentCallContext(CallCtx);

                    int32_t Result = EntryCopy.FuncPtr(Args, ArgCount, OutResult);

                    // 清除调用上下文 
                    FIrVTablePatcher::ClearCurrentCallContext();

                    return Result;
                }

                // 否则作为IR方法调用（DispatchCall会自行加锁）
                return DispatchCall(EntryCopy.ImplMethodIndex, Args, ArgCount, OutResult);
            }
        }

        // 未找到接口方法实现
        OutResult.I4 = 0;
        return -1;
    }

} // namespace ir2cpp_runtime
