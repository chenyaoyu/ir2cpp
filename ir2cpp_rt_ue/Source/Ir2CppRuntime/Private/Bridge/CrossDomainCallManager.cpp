#include "Bridge/CrossDomainCallManager.h"
#include "Bridge/WrapperCodeGenerator.h"
#include "Interpreter/Interpreter.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrCrossDomainCallManager::FIrCrossDomainCallManager()
    : Interpreter(nullptr)
    , MetadataContext(nullptr)
    , CodeGenerator(nullptr)
    , NextWrapperId(0)
    , bInitialized(false)
    , CacheHitCount(0)
{
}

FIrCrossDomainCallManager::~FIrCrossDomainCallManager()
{
    Shutdown();
}

bool FIrCrossDomainCallManager::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    /* 创建Wrapper代码生成器 */
    CodeGenerator = new FIrWrapperCodeGenerator();
    CodeGenerator->Initialize();
    CodeGenerator->SetInterpreter(Interpreter);
    CodeGenerator->SetMetadataContext(MetadataContext);
    CodeGenerator->SetCrossDomainCallManager(this);

    WrapperCache.Empty();
    WrapperIdToKey.Empty();
    AotMethodPtrRegistry.Empty();
    NextWrapperId = 0;
    CacheHitCount = 0;

    bInitialized = true;
    return true;
}

void FIrCrossDomainCallManager::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    /* 释放Wrapper代码生成器 */
    if (CodeGenerator)
    {
        CodeGenerator->Shutdown();
        delete CodeGenerator;
        CodeGenerator = nullptr;
    }

    WrapperCache.Empty();
    WrapperIdToKey.Empty();
    AotMethodPtrRegistry.Empty();

    bInitialized = false;
}

void FIrCrossDomainCallManager::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
    if (CodeGenerator)
    {
        CodeGenerator->SetInterpreter(InInterpreter);
    }
}

void FIrCrossDomainCallManager::SetMetadataContext(FIrMetadataContext* InContext)
{
    MetadataContext = InContext;
    if (CodeGenerator)
    {
        CodeGenerator->SetMetadataContext(InContext);
    }
}

const FIrWrapperInfo* FIrCrossDomainCallManager::GetOrCreateWrapper(int32_t MethodId, EIrCallDirection Direction)
{
    if (!bInitialized)
    {
        LastError = TEXT("GetOrCreateWrapper: 管理器未初始化");
        return nullptr;
    }

    if (MethodId < 0)
    {
        LastError = TEXT("GetOrCreateWrapper: 方法ID无效");
        return nullptr;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 查询缓存 */
    uint64_t CacheKey = MakeWrapperCacheKey(MethodId, Direction);
    FIrWrapperInfo* Cached = WrapperCache.Find(CacheKey);
    if (Cached)
    {
        /* 缓存命中 */
        ++CacheHitCount;
        return Cached;
    }

    /* 查找方法定义 */
    FIrMethodDef* MethodDef = FindMethodDef(MethodId);
    if (!MethodDef)
    {
        LastError = FString::Printf(TEXT("GetOrCreateWrapper: 方法ID %d 未找到方法定义"), MethodId);
        return nullptr;
    }

    /* 生成新的wrapper */
    FIrWrapperInfo NewWrapper = GenerateNativeWrapper(MethodDef, Direction);
    if (NewWrapper.MethodName.IsEmpty() && NewWrapper.WrapperType != EIrWrapperType::DirectCall)
    {
        /* wrapper生成失败（方法名为空表示生成器返回了空wrapper） */
        LastError = FString::Printf(TEXT("GetOrCreateWrapper: 方法 %s wrapper生成失败"), *MethodDef->Name);
        return nullptr;
    }

    /* 分配wrapper ID并加入缓存 */
    NewWrapper.WrapperId = NextWrapperId++;
    NewWrapper.MethodId = MethodId;

    uint64_t Key = MakeWrapperCacheKey(MethodId, Direction);
    NewWrapper.Direction = Direction;

    FIrWrapperInfo& Added = WrapperCache.Add(Key, NewWrapper);
    WrapperIdToKey.Add(NewWrapper.WrapperId, Key);

    return &Added;
}

const FIrWrapperInfo* FIrCrossDomainCallManager::GetOrCreateAotToHotUpdateWrapper(int32_t MethodId)
{
    return GetOrCreateWrapper(MethodId, EIrCallDirection::AotToHotUpdate);
}

const FIrWrapperInfo* FIrCrossDomainCallManager::GetOrCreateHotUpdateToAotWrapper(int32_t MethodId)
{
    return GetOrCreateWrapper(MethodId, EIrCallDirection::HotUpdateToAot);
}

FIrWrapperInfo FIrCrossDomainCallManager::GenerateNativeWrapper(FIrMethodDef* MethodDef, EIrCallDirection Direction)
{
    FIrWrapperInfo EmptyWrapper;

    if (!bInitialized)
    {
        LastError = TEXT("GenerateNativeWrapper: 管理器未初始化");
        return EmptyWrapper;
    }

    if (!MethodDef)
    {
        LastError = TEXT("GenerateNativeWrapper: 方法定义为空");
        return EmptyWrapper;
    }

    if (!CodeGenerator)
    {
        LastError = TEXT("GenerateNativeWrapper: 代码生成器为空");
        return EmptyWrapper;
    }

    /* 根据调用方向调用对应的代码生成器接口 */
    FIrWrapperInfo Result;
    switch (Direction)
    {
    case EIrCallDirection::AotToHotUpdate:
        Result = CodeGenerator->GenerateAotToHotUpdateWrapper(MethodDef);
        break;
    case EIrCallDirection::HotUpdateToAot:
        {
            /* 热更新→AOT方向采用延迟绑定
             * 生成wrapper时不查找AOT方法原生指针（因为GenerateNativeWrapper无MethodId参数）
             * 实际调用时在InvokeWrapper中通过MethodId查找AOT方法原生指针
             * 传递nullptr给代码生成器，生成延迟绑定的wrapper */
            Result = CodeGenerator->GenerateHotUpdateToAotWrapper(MethodDef, nullptr);
        }
        break;
    case EIrCallDirection::HotUpdateToHotUpdate:
        /* 同域调用，使用直接调用 */
        Result.WrapperType = EIrWrapperType::DirectCall;
        Result.MethodName = MethodDef->Name;
        Result.ParamCount = MethodDef->ParamCount;
        Result.bHasReturn = (MethodDef->ReturnType != EIrTypeKind::Void);
        Result.bIsValueTypeReturn = (MethodDef->ReturnType == EIrTypeKind::ValueType);
        Result.NativeFunctionPtr = nullptr;
        break;
    default:
        LastError = TEXT("GenerateNativeWrapper: 未知调用方向");
        return EmptyWrapper;
    }

    /* 填充通用字段 */
    Result.Direction = Direction;
    if (Result.MethodName.IsEmpty())
    {
        Result.MethodName = MethodDef->Name;
    }

    return Result;
}

bool FIrCrossDomainCallManager::InvokeWrapper(int32_t WrapperId, void* ThisPtr, void** Args, int32_t ArgCount, void* RetValue)
{
    if (!bInitialized)
    {
        LastError = TEXT("InvokeWrapper: 管理器未初始化");
        return false;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 通过wrapper ID查找缓存键 */
    const uint64_t* KeyPtr = WrapperIdToKey.Find(WrapperId);
    if (!KeyPtr)
    {
        LastError = FString::Printf(TEXT("InvokeWrapper: wrapper ID %d 未找到"), WrapperId);
        return false;
    }

    /* 查找wrapper信息 */
    FIrWrapperInfo* Wrapper = WrapperCache.Find(*KeyPtr);
    if (!Wrapper)
    {
        LastError = FString::Printf(TEXT("InvokeWrapper: wrapper ID %d 缓存查找失败"), WrapperId);
        return false;
    }

    /* 根据调用方向执行wrapper */
    if (Wrapper->Direction == EIrCallDirection::AotToHotUpdate)
    {
        /* AOT→热更新方向：通过解释器执行热更新方法 */
        if (!Interpreter)
        {
            LastError = TEXT("InvokeWrapper: 解释器为空");
            return false;
        }

        FIrMethodDef* MethodDef = FindMethodDef(Wrapper->MethodId);
        if (!MethodDef)
        {
            LastError = FString::Printf(TEXT("InvokeWrapper: 方法ID %d 未找到方法定义"), Wrapper->MethodId);
            return false;
        }

        /* 构建调用参数（包含this指针） */
        TArray<void*> CallArgs;
        if (ThisPtr)
        {
            CallArgs.Add(ThisPtr);
        }
        for (int32_t i = 0; i < ArgCount && Args; ++i)
        {
            CallArgs.Add(Args[i]);
        }

        EIrExecResult Result = Interpreter->Execute(
            MethodDef, CallArgs.GetData(), CallArgs.Num(), RetValue);

        if (Result != EIrExecResult::Success)
        {
            LastError = FString::Printf(TEXT("InvokeWrapper: 方法 %s 执行失败"), *MethodDef->Name);
            return false;
        }

        return true;
    }
    else if (Wrapper->Direction == EIrCallDirection::HotUpdateToAot)
    {
        /* 热更新→AOT方向：通过原生函数指针调用AOT方法 */
        void* NativePtr = FindAotMethodPtr(Wrapper->MethodId);
        if (!NativePtr)
        {
            LastError = FString::Printf(TEXT("InvokeWrapper: AOT方法ID %d 原生指针未注册"), Wrapper->MethodId);
            return false;
        }

        /* AOT 方法的函数签名为 void(*)(void**, void**)
         * 与 CallDispatcher::CallAotMethod 保持一致 */
        typedef void(*AotMethodGeneric)(void**, void**);
        AotMethodGeneric AotFn = reinterpret_cast<AotMethodGeneric>(NativePtr);

        /* 构建调用参数 */
        TArray<void*> CallArgs;
        if (ThisPtr)
        {
            CallArgs.Add(ThisPtr);
        }
        for (int32_t i = 0; i < ArgCount && Args; ++i)
        {
            CallArgs.Add(Args[i]);
        }

        AotFn(CallArgs.GetData(), RetValue);
        return true;
    }
    else
    {
        /* 同域调用，直接通过解释器执行 */
        if (!Interpreter)
        {
            LastError = TEXT("InvokeWrapper: 解释器为空");
            return false;
        }

        FIrMethodDef* MethodDef = FindMethodDef(Wrapper->MethodId);
        if (!MethodDef)
        {
            LastError = FString::Printf(TEXT("InvokeWrapper: 方法ID %d 未找到方法定义"), Wrapper->MethodId);
            return false;
        }

        TArray<void*> CallArgs;
        if (ThisPtr)
        {
            CallArgs.Add(ThisPtr);
        }
        for (int32_t i = 0; i < ArgCount && Args; ++i)
        {
            CallArgs.Add(Args[i]);
        }

        EIrExecResult Result = Interpreter->Execute(
            MethodDef, CallArgs.GetData(), CallArgs.Num(), RetValue);

        return (Result == EIrExecResult::Success);
    }
}

bool FIrCrossDomainCallManager::RegisterAotMethod(int32_t MethodId, void* NativePtr)
{
    if (MethodId < 0 || !NativePtr)
    {
        LastError = TEXT("RegisterAotMethod: 方法ID或原生指针无效");
        return false;
    }

    FIrScopeLock Lock(ManagerLock);
    AotMethodPtrRegistry.Add(MethodId, NativePtr);
    return true;
}

void* FIrCrossDomainCallManager::FindAotMethodPtr(int32_t MethodId) const
{
    if (MethodId < 0)
    {
        return nullptr;
    }

    FIrScopeLock Lock(const_cast<FCriticalSection&>(ManagerLock));
    const void* const* Ptr = AotMethodPtrRegistry.Find(MethodId);
    return Ptr ? const_cast<void*>(*Ptr) : nullptr;
}

const TMap<uint64_t, FIrWrapperInfo>& FIrCrossDomainCallManager::GetAllWrappers() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ManagerLock));
    return WrapperCache;
}

void FIrCrossDomainCallManager::ClearWrappers()
{
    FIrScopeLock Lock(ManagerLock);
    WrapperCache.Empty();
    WrapperIdToKey.Empty();
    CacheHitCount = 0;
}

FIrWrapperStats FIrCrossDomainCallManager::GetWrapperStats() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ManagerLock));

    FIrWrapperStats Stats;
    Stats.TotalWrappers = WrapperCache.Num();
    Stats.CacheHitCount = CacheHitCount;

    for (const auto& Pair : WrapperCache)
    {
        const FIrWrapperInfo& Info = Pair.Value;
        switch (Info.Direction)
        {
        case EIrCallDirection::AotToHotUpdate:
            ++Stats.AotToHotUpdateCount;
            break;
        case EIrCallDirection::HotUpdateToAot:
            ++Stats.HotUpdateToAotCount;
            break;
        default:
            break;
        }

        switch (Info.WrapperType)
        {
        case EIrWrapperType::DirectCall:
            ++Stats.DirectCallCount;
            break;
        case EIrWrapperType::BoxThunk:
        case EIrWrapperType::UnboxThunk:
            ++Stats.BoxThunkCount;
            break;
        default:
            break;
        }
    }

    return Stats;
}

void* FIrCrossDomainCallManager::BoxValue(void* Value, int32_t TypeId, int32_t Size)
{
    if (!Value || Size <= 0)
    {
        LastError = TEXT("BoxValue: 值指针为空或大小无效");
        return nullptr;
    }

    /* 装箱：分配堆内存，复制值类型数据
     * 装箱后的对象以UIrObject头部 + 值类型数据的形式存储
     * 这里简化实现，分配 Size + sizeof(void*) 的内存
     * 前sizeof(void*)字节存储类型ID，后续存储值数据 */
    int32_t TotalSize = Size + sizeof(intptr_t);
    void* Boxed = FMemory::Malloc(TotalSize, 16);
    if (!Boxed)
    {
        LastError = TEXT("BoxValue: 内存分配失败");
        return nullptr;
    }

    FMemory::Memzero(Boxed, TotalSize);

    /* 写入类型ID */
    intptr_t* TypeIdSlot = static_cast<intptr_t*>(Boxed);
    *TypeIdSlot = static_cast<intptr_t>(TypeId);

    /* 复制值类型数据 */
    uint8* DataPtr = static_cast<uint8*>(Boxed) + sizeof(intptr_t);
    FMemory::Memcpy(DataPtr, Value, Size);

    return Boxed;
}

bool FIrCrossDomainCallManager::UnboxValue(void* BoxedPtr, int32_t TypeId, void* OutValue, int32_t Size)
{
    if (!BoxedPtr || !OutValue || Size <= 0)
    {
        LastError = TEXT("UnboxValue: 指针为空或大小无效");
        return false;
    }

    /* 拆箱：从装箱对象中提取值类型数据
     * 装箱对象格式：前sizeof(intptr_t)字节为类型ID，后续为值数据 */
    const intptr_t* TypeIdSlot = static_cast<const intptr_t*>(BoxedPtr);
    intptr_t StoredTypeId = *TypeIdSlot;

    /* 类型校验（TypeId为-1时跳过校验） */
    if (TypeId >= 0 && StoredTypeId != static_cast<intptr_t>(TypeId))
    {
        LastError = FString::Printf(TEXT("UnboxValue: 类型不匹配（期望 %d，实际 %lld）"),
                                    TypeId, static_cast<int64_t>(StoredTypeId));
        return false;
    }

    /* 复制值类型数据到输出缓冲区 */
    const uint8* DataPtr = static_cast<const uint8*>(BoxedPtr) + sizeof(intptr_t);
    FMemory::Memcpy(OutValue, DataPtr, Size);

    return true;
}

bool FIrCrossDomainCallManager::IsValueType(int32_t TypeId) const
{
    if (!MetadataContext || TypeId < 0)
    {
        return false;
    }

    /* 通过元数据上下文查找类型定义，判断是否值类型 */
    if (TypeId < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeId];
        if (TypeDef)
        {
            return TypeDef->bIsValueType;
        }
    }

    return false;
}

FString FIrCrossDomainCallManager::GetLastError() const
{
    return LastError;
}

FIrMethodDef* FIrCrossDomainCallManager::FindMethodDef(int32_t MethodId) const
{
    if (!MetadataContext || MethodId < 0)
    {
        return nullptr;
    }

    /* 通过方法ID查找方法定义 */
    if (MethodId < MetadataContext->MethodDefs.Num())
    {
        return MetadataContext->MethodDefs[MethodId];
    }

    return nullptr;
}

uint64_t FIrCrossDomainCallManager::MakeWrapperCacheKey(int32_t MethodId, EIrCallDirection Direction)
{
    /* 组合方法ID和调用方向生成缓存键
     * 高32位为方法ID，低32位为调用方向 */
    return (static_cast<uint64_t>(static_cast<uint32_t>(MethodId)) << 32) |
           static_cast<uint64_t>(static_cast<uint32_t>(Direction));
}

EIrWrapperType FIrCrossDomainCallManager::InferWrapperType(FIrMethodDef* MethodDef, EIrCallDirection Direction) const
{
    if (!MethodDef)
    {
        return EIrWrapperType::DirectCall;
    }

    /* 检查是否有值类型参数需要装箱 */
    bool bHasValueTypeParam = false;
    for (int32_t i = 0; i < MethodDef->ParamTypes.Num(); ++i)
    {
        if (MethodDef->ParamTypes[i] == EIrTypeKind::ValueType)
        {
            bHasValueTypeParam = true;
            break;
        }
    }

    /* 检查返回值是否为值类型 */
    bool bIsValueTypeReturn = (MethodDef->ReturnType == EIrTypeKind::ValueType);

    /* 如果有值类型参数或值类型返回，需要装箱/拆箱thunk */
    if (bHasValueTypeParam || bIsValueTypeReturn)
    {
        return EIrWrapperType::BoxThunk;
    }

    /* AOT与热更新调用约定不同时使用适配器调用 */
    if (Direction == EIrCallDirection::AotToHotUpdate ||
        Direction == EIrCallDirection::HotUpdateToAot)
    {
        return EIrWrapperType::AdapterCall;
    }

    return EIrWrapperType::DirectCall;
}

TArray<int32_t> FIrCrossDomainCallManager::CollectBoxedParamIndices(FIrMethodDef* MethodDef) const
{
    TArray<int32_t> Indices;

    if (!MethodDef)
    {
        return Indices;
    }

    /* 收集所有值类型参数的索引 */
    for (int32_t i = 0; i < MethodDef->ParamTypes.Num(); ++i)
    {
        if (MethodDef->ParamTypes[i] == EIrTypeKind::ValueType)
        {
            Indices.Add(i);
        }
    }

    return Indices;
}
