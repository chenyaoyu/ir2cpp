#include "Interpreter/CallDispatcher.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/StackFrame.h"
#include "Interpreter/InlineCacheManager.h"
#include "Metadata/MetadataTypes.h"
#include "Bridge/ReflectionBridge.h"
#include "Bridge/CrossDomainCallManager.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "UObject/UObjectGlobals.h"

FIrCallDispatcher::FIrCallDispatcher()
    : Interpreter(nullptr)
    , MetadataContext(nullptr)
    , CrossDomainManager(nullptr)
    , InlineCacheManager(nullptr)
{
}

FIrCallDispatcher::~FIrCallDispatcher()
{
}

void FIrCallDispatcher::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

void FIrCallDispatcher::SetMetadataContext(FIrMetadataContext* InContext)
{
    MetadataContext = InContext;
}

void FIrCallDispatcher::SetCrossDomainCallManager(FIrCrossDomainCallManager* InManager)
{
    CrossDomainManager = InManager;
}

void FIrCallDispatcher::SetInlineCacheManager(FIrInlineCacheManager* InManager)
{
    InlineCacheManager = InManager;
}

bool FIrCallDispatcher::CallHotUpdateMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue)
{
    /* 调用热更新方法：通过解释器执行 IR 代码 */
    if (!Method || !Interpreter)
    {
        LastError = TEXT("CallHotUpdateMethod: 方法定义或解释器为空");
        return false;
    }

    if (!Method->bIsHotUpdate || !Method->IrCode || Method->IrCodeSize == 0)
    {
        LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 不是热更新方法或 IR 代码为空"), *Method->Name);
        return false;
    }

    /* 通过解释器入口方法执行 */
    EIrExecResult Result = Interpreter->Execute(Method, Args, ArgCount, RetValue);
    if (Result != EIrExecResult::Success)
    {
        switch (Result)
        {
        case EIrExecResult::Exception:
            /* 异常已在 Interpreter 的全局异常状态中，保留异常对象供上层方法处理 */
            LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 执行抛出异常"), *Method->Name);
            break;
        case EIrExecResult::StackOverflow:
            LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 栈溢出"), *Method->Name);
            break;
        case EIrExecResult::NotImplemented:
            LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 包含未实现指令"), *Method->Name);
            break;
        case EIrExecResult::InvalidOpcode:
            LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 包含无效操作码"), *Method->Name);
            break;
        default:
            LastError = FString::Printf(TEXT("CallHotUpdateMethod: 方法 %s 执行失败"), *Method->Name);
            break;
        }
        return false;
    }

    return true;
}

bool FIrCallDispatcher::CallAotMethod(void* FnPtr, void** Args, int32_t ArgCount, void** RetValue)
{
    /* 调用 AOT 方法：通过函数指针直接调用 */
    if (!FnPtr)
    {
        LastError = TEXT("CallAotMethod: 函数指针为空");
        return false;
    }

    /* AOT 方法调用需要根据方法签名构建正确的调用约定
     * 参考 libil2cpp 的 InvokerMethod 机制
     * 当前实现使用通用调用约定，通过 void** 传递参数 */

    /* 构建 AOT 调用栈帧
     * AOT 方法的函数签名为 void(*)(void*, void**) 或类似形式
     * 这里使用通用的间接调用方式 */

    typedef void(*AotMethodGeneric)(void**, void**);

    AotMethodGeneric AotFn = reinterpret_cast<AotMethodGeneric>(FnPtr);

    /* 执行 AOT 方法 */
    AotFn(Args, RetValue);

    return true;
}

bool FIrCallDispatcher::CallUeFunction(UFunction* Function, void** Args, int32_t ArgCount, void** RetValue)
{
    /* 调用 Unreal 反射函数：通过 UFunction::Invoke */
    if (!Function)
    {
        LastError = TEXT("CallUeFunction: UFunction 为空");
        return false;
    }

    /* 分配参数空间
     * UFunction::Invoke 需要连续的参数缓冲区 */
    int32_t ParamsSize = Function->ParmsSize;
    if (ParamsSize <= 0)
    {
        /* 无参数函数 */
        ParamsSize = 1;
    }

    void* ParamsBuffer = FMemory::Malloc(ParamsSize, 16);
    FMemory::Memzero(ParamsBuffer, ParamsSize);

    /* 将 IR 参数转换为 UFunction 参数格式 */
    if (Args && ArgCount > 0)
    {
        uint8* ParamPtr = static_cast<uint8*>(ParamsBuffer);
        int32_t ParamIndex = 0;

        for (TFieldIterator<FProperty> It(Function); It && (It->PropertyFlags & CPF_Parm); ++It)
        {
            FProperty* Prop = *It;
            if (ParamIndex >= ArgCount)
            {
                break;
            }

            /* 跳过返回值属性 */
            if (Prop->HasAnyPropertyFlags(CPF_ReturnParm))
            {
                continue;
            }

            int32_t PropSize = Prop->GetSize();
            if (PropSize > 0 && Args[ParamIndex])
            {
                FMemory::Memcpy(ParamPtr + Prop->GetOffset_ForUFunction(), Args[ParamIndex], PropSize);
            }
            ++ParamIndex;
        }
    }

    /* 调用 UFunction */
    FFrame NewStack(nullptr, Function, nullptr);
    Function->Invoke(nullptr, NewStack, ParamsBuffer);

    /* 提取返回值 */
    if (RetValue)
    {
        FProperty* ReturnProp = Function->GetReturnProperty();
        if (ReturnProp)
        {
            void* RetAddr = static_cast<uint8*>(ParamsBuffer) + ReturnProp->GetOffset_ForUFunction();
            *RetValue = RetAddr;
        }
    }

    FMemory::Free(ParamsBuffer);
    return true;
}

FIrMethodDef* FIrCallDispatcher::DispatchVirtualCall(FIrTypeDef* Type, int32_t SlotIndex)
{
    /* 虚函数调用分派：通过虚表查找实际方法实现 */
    if (!Type)
    {
        LastError = TEXT("DispatchVirtualCall: 类型定义为空");
        return nullptr;
    }

    /* 确保类型已初始化 */
    if (!Type->bIsInitialized)
    {
        Type->Initialize();
    }

    /* 从虚表中查找槽位 */
    FIrMethodDef* Method = Type->VTable.GetMethod(SlotIndex);
    if (!Method)
    {
        LastError = FString::Printf(TEXT("DispatchVirtualCall: 类型 %s 虚表槽位 %d 未找到方法"), *Type->Name, SlotIndex);

        /* 向父类查找 */
        if (Type->Parent)
        {
            return DispatchVirtualCall(Type->Parent, SlotIndex);
        }
        return nullptr;
    }

    return Method;
}

FIrMethodDef* FIrCallDispatcher::DispatchVirtualCallWithCache(FIrTypeDef* Type, int32_t SlotIndex,
                                                                uint32_t CallSiteId, uint32_t ReceiverTypeId)
{
    /* 带内联缓存的虚函数调用分派
     * 先查内联缓存，缓存未命中时走原有vtable查找逻辑，查找成功后更新缓存 */
    if (!Type)
    {
        LastError = TEXT("DispatchVirtualCallWithCache: 类型定义为空");
        return nullptr;
    }

    /* 优先查内联缓存 */
    if (InlineCacheManager)
    {
        FIrCacheLookupResult LookupResult = InlineCacheManager->LookupCache(CallSiteId, ReceiverTypeId);
        if (LookupResult.bHit && LookupResult.MethodPtr)
        {
            /* 缓存命中：直接返回缓存的方法指针 */
            return reinterpret_cast<FIrMethodDef*>(LookupResult.MethodPtr);
        }
    }

    /* 缓存未命中：走原有vtable查找逻辑 */
    FIrMethodDef* Method = DispatchVirtualCall(Type, SlotIndex);

    /* 查找成功后更新缓存 */
    if (Method && InlineCacheManager)
    {
        InlineCacheManager->UpdateCache(CallSiteId, ReceiverTypeId, reinterpret_cast<void*>(Method));
    }

    return Method;
}

FString FIrCallDispatcher::GetLastError() const
{
    return LastError;
}

bool FIrCallDispatcher::DispatchCall(int32_t CallerMethodId, int32_t CalleeMethodId, void* ThisPtr, void** Args, int32_t ArgCount, void** RetValue)
{
    /* 跨域调用分派
     * 检查调用方向（AOT方法 vs 热更新方法），如果是跨域调用则使用CrossDomainCallManager获取wrapper
     * 通过wrapper执行调用 */

    if (CalleeMethodId < 0)
    {
        LastError = TEXT("DispatchCall: 被调用方法ID无效");
        return false;
    }

    /* 判断调用者和被调用者是否为热更新方法 */
    bool bCallerIsHotUpdate = (CallerMethodId >= 0) && IsHotUpdateMethod(CallerMethodId);
    bool bCalleeIsHotUpdate = IsHotUpdateMethod(CalleeMethodId);

    /* 确定调用方向 */
    EIrCallDirection Direction;
    if (!bCallerIsHotUpdate && bCalleeIsHotUpdate)
    {
        /* AOT代码调用热更新方法 */
        Direction = EIrCallDirection::AotToHotUpdate;
    }
    else if (bCallerIsHotUpdate && !bCalleeIsHotUpdate)
    {
        /* 热更新代码调用AOT方法 */
        Direction = EIrCallDirection::HotUpdateToAot;
    }
    else if (bCallerIsHotUpdate && bCalleeIsHotUpdate)
    {
        /* 热更新代码间调用（同域优化） */
        Direction = EIrCallDirection::HotUpdateToHotUpdate;
    }
    else
    {
        /* AOT代码调用AOT方法，无需跨域调用，直接通过函数指针调用 */
        if (CrossDomainManager)
        {
            void* NativePtr = CrossDomainManager->FindAotMethodPtr(CalleeMethodId);
            if (NativePtr)
            {
                /* 合并ThisPtr和Args为完整参数数组 */
                TArray<void*> FullArgs;
                if (ThisPtr)
                {
                    FullArgs.Add(ThisPtr);
                }
                for (int32_t i = 0; i < ArgCount && Args; ++i)
                {
                    FullArgs.Add(Args[i]);
                }
                return CallAotMethod(NativePtr, FullArgs.GetData(), FullArgs.Num(), RetValue);
            }
        }
        LastError = FString::Printf(TEXT("DispatchCall: AOT方法 %d 原生指针未注册"), CalleeMethodId);
        return false;
    }

    /* 如果没有跨域调用管理器，回退到原有调用方式 */
    if (!CrossDomainManager)
    {
        /* 合并ThisPtr和Args为完整参数数组 */
        TArray<void*> FullArgs;
        if (ThisPtr)
        {
            FullArgs.Add(ThisPtr);
        }
        for (int32_t i = 0; i < ArgCount && Args; ++i)
        {
            FullArgs.Add(Args[i]);
        }

        /* 无跨域调用管理器时，热更新方法通过解释器调用，AOT方法通过函数指针调用 */
        if (bCalleeIsHotUpdate)
        {
            if (!MetadataContext || CalleeMethodId >= MetadataContext->MethodDefs.Num())
            {
                LastError = FString::Printf(TEXT("DispatchCall: 方法ID %d 未找到方法定义"), CalleeMethodId);
                return false;
            }
            FIrMethodDef* MethodDef = MetadataContext->MethodDefs[CalleeMethodId];
            return CallHotUpdateMethod(MethodDef, FullArgs.GetData(), FullArgs.Num(), RetValue);
        }
        else
        {
            LastError = TEXT("DispatchCall: 无跨域调用管理器，无法调用AOT方法");
            return false;
        }
    }

    /* 通过跨域调用管理器获取或创建wrapper */
    const FIrWrapperInfo* Wrapper = CrossDomainManager->GetOrCreateWrapper(CalleeMethodId, Direction);
    if (!Wrapper)
    {
        LastError = FString::Printf(TEXT("DispatchCall: 方法 %d wrapper获取失败 - %s"),
                                    CalleeMethodId, *CrossDomainManager->GetLastError());
        return false;
    }

    /* 通过wrapper执行调用 */
    return CrossDomainManager->InvokeWrapper(Wrapper->WrapperId, ThisPtr, Args, ArgCount, RetValue);
}

bool FIrCallDispatcher::IsHotUpdateMethod(int32_t MethodId) const
{
    if (!MetadataContext || MethodId < 0 || MethodId >= MetadataContext->MethodDefs.Num())
    {
        return false;
    }

    FIrMethodDef* MethodDef = MetadataContext->MethodDefs[MethodId];
    if (!MethodDef)
    {
        return false;
    }

    /* 热更新方法标志：bIsHotUpdate为true且有IR代码 */
    return MethodDef->bIsHotUpdate && MethodDef->IrCode && MethodDef->IrCodeSize > 0;
}
