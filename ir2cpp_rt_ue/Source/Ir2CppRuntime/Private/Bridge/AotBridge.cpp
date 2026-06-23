#include "Bridge/AotBridge.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrAotBridge::FIrAotBridge()
    : ReverseCallback(nullptr)
    , bInitialized(false)
{
}

FIrAotBridge::~FIrAotBridge()
{
    Shutdown();
}

bool FIrAotBridge::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    AotMethodRegistry.Empty();
    ReverseCallback = nullptr;

    bInitialized = true;
    return true;
}

void FIrAotBridge::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    AotMethodRegistry.Empty();
    ReverseCallback = nullptr;

    bInitialized = false;
}

bool FIrAotBridge::RegisterAotMethod(const FString& MethodName, void* FnPtr, const FIrAotMethodSignature& Signature)
{
    if (MethodName.IsEmpty() || !FnPtr)
    {
        LastError = TEXT("RegisterAotMethod: 方法名或函数指针为空");
        return false;
    }

    FIrScopeLock Lock(BridgeLock);

    /* 检查是否已注册 */
    if (AotMethodRegistry.Contains(MethodName))
    {
        /* 已注册，更新函数指针和签名 */
        FIrAotMethodEntry& Entry = AotMethodRegistry[MethodName];
        Entry.FnPtr = FnPtr;
        Entry.Signature = Signature;
        Entry.bRegistered = true;
        return true;
    }

    /* 创建新的注册条目 */
    FIrAotMethodEntry NewEntry;
    NewEntry.MethodName = MethodName;
    NewEntry.FnPtr = FnPtr;
    NewEntry.Signature = Signature;
    NewEntry.bRegistered = true;

    AotMethodRegistry.Add(MethodName, NewEntry);
    return true;
}

bool FIrAotBridge::UnregisterAotMethod(const FString& MethodName)
{
    if (MethodName.IsEmpty())
    {
        LastError = TEXT("UnregisterAotMethod: 方法名为空");
        return false;
    }

    FIrScopeLock Lock(BridgeLock);

    if (!AotMethodRegistry.Contains(MethodName))
    {
        LastError = FString::Printf(TEXT("UnregisterAotMethod: 方法 %s 未注册"), *MethodName);
        return false;
    }

    AotMethodRegistry.Remove(MethodName);
    return true;
}

const FIrAotMethodEntry* FIrAotBridge::FindAotMethod(const FString& MethodName) const
{
    if (MethodName.IsEmpty())
    {
        return nullptr;
    }

    const FIrAotMethodEntry* Entry = AotMethodRegistry.Find(MethodName);
    return Entry;
}

bool FIrAotBridge::InvokeAotMethod(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue)
{
    if (MethodName.IsEmpty())
    {
        LastError = TEXT("InvokeAotMethod: 方法名为空");
        return false;
    }

    /* 修复 P0-5：缩小锁粒度，避免持锁执行外部代码导致死锁
     *  原实现持 BridgeLock 期间调用 InvokeAotMethodByPtr 执行 AOT 方法，
     *  如果 AOT 方法内部再次调用 InvokeAotMethod（AOT→AOT 调用链），
     *  同线程二次获取 BridgeLock 会导致死锁（FCriticalSection 不可重入）
     *  修复方案：仅在查找注册表时持锁，查找完成后释放锁再调用 AOT 方法 */
    FIrAotMethodEntry Entry;
    {
        FIrScopeLock Lock(BridgeLock);
        const FIrAotMethodEntry* Found = AotMethodRegistry.Find(MethodName);
        if (!Found || !Found->bRegistered || !Found->FnPtr)
        {
            LastError = FString::Printf(TEXT("InvokeAotMethod: AOT 方法 %s 未注册或函数指针为空"), *MethodName);
            return false;
        }
        /* 拷贝条目数据到局部变量，避免锁外访问注册表时迭代器失效 */
        Entry = *Found;
    }

    /* 适配 IR 参数到 AOT 调用约定（锁外执行，不访问共享数据） */
    TArray<void*> NativeArgs;
    if (!AdaptIrArgsToAotCall(Entry, Args, ArgCount, NativeArgs))
    {
        LastError = FString::Printf(TEXT("InvokeAotMethod: 方法 %s 参数适配失败"), *MethodName);
        return false;
    }

    /* 锁外调用 AOT 方法，避免 AOT→AOT 调用链死锁 */
    return InvokeAotMethodByPtr(Entry.FnPtr, NativeArgs.GetData(), NativeArgs.Num(), RetValue, Entry.Signature);
}

bool FIrAotBridge::InvokeAotMethodByPtr(void* FnPtr, void** Args, int32_t ArgCount, void** RetValue, const FIrAotMethodSignature& Signature)
{
    if (!FnPtr)
    {
        LastError = TEXT("InvokeAotMethodByPtr: 函数指针为空");
        return false;
    }

    /* 修复 P0-6：根据调用约定分派调用路径
     *  原实现直接 reinterpret_cast 为 void(*)(void**, void**)，
     *  假设所有 AOT 方法都是 Generic 调用约定，对于 Native 或 Unknown 调用约定是不安全的
     *  修复方案：显式校验 CallConvention 字段，仅 Generic 走通用路径，
     *  Native/Unknown 返回错误避免不安全的函数指针转换 */
    switch (Signature.CallConvention)
    {
    case EIrCallConvention::Generic:
    {
        /* 通用调用约定：void(*)(void**, void**)
         * 第一个参数是参数指针数组，第二个参数是返回值指针
         * 这与 CallDispatcher::CallAotMethod 保持一致 */
        typedef void(*AotMethodGeneric)(void**, void**);
        AotMethodGeneric AotFn = reinterpret_cast<AotMethodGeneric>(FnPtr);

        /* 执行 AOT 方法 */
        AotFn(Args, RetValue);
        return true;
    }
    case EIrCallConvention::Native:
    {
        /* 原生 C++ 调用约定：直接按 C++ ABI 传递参数
         *  当前版本不支持，需要平台相关的 ABI 适配代码
         *  返回错误避免不安全的函数指针转换 */
        LastError = TEXT("InvokeAotMethodByPtr: Native 调用约定当前版本不支持");
        return false;
    }
    case EIrCallConvention::Unknown:
    {
        /* 未知调用约定，拒绝调用以避免未定义行为 */
        LastError = TEXT("InvokeAotMethodByPtr: 未知调用约定，拒绝调用");
        return false;
    }
    default:
    {
        /* 未识别的调用约定枚举值，拒绝调用 */
        LastError = TEXT("InvokeAotMethodByPtr: 未识别的调用约定枚举值");
        return false;
    }
    }
}

void FIrAotBridge::SetReverseCallCallback(FReverseCallCallback Callback)
{
    FIrScopeLock Lock(BridgeLock);
    ReverseCallback = Callback;
}

bool FIrAotBridge::ReverseCall(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue)
{
    if (!ReverseCallback)
    {
        LastError = TEXT("ReverseCall: 反向调用回调未设置");
        return false;
    }

    if (MethodName.IsEmpty())
    {
        LastError = TEXT("ReverseCall: 方法名为空");
        return false;
    }

    /* 通过回调桥接到解释器执行热更新方法 */
    return ReverseCallback(MethodName, Args, ArgCount, RetValue);
}

int32_t FIrAotBridge::GetRegisteredMethodCount() const
{
    return AotMethodRegistry.Num();
}

TArray<FString> FIrAotBridge::GetRegisteredMethodNames() const
{
    TArray<FString> Names;
    AotMethodRegistry.GetKeys(Names);
    return Names;
}

void FIrAotBridge::Clear()
{
    FIrScopeLock Lock(BridgeLock);
    AotMethodRegistry.Empty();
}

FString FIrAotBridge::GetLastError() const
{
    return LastError;
}

bool FIrAotBridge::AdaptIrArgsToAotCall(const FIrAotMethodEntry& Entry, void** Args, int32_t ArgCount, TArray<void*>& OutNativeArgs)
{
    OutNativeArgs.Empty();

    const FIrAotMethodSignature& Sig = Entry.Signature;

    /* 如果签名信息不完整，直接传递原始参数 */
    if (Sig.ParamCount == 0 && ArgCount == 0)
    {
        /* 无参数方法 */
        return true;
    }

    /* 修复 P0-6：根据签名校验参数数量
     *  原实现直接传递参数，未校验 ArgCount 与 Signature.ParamCount 是否匹配，
     *  当调用方传入的参数数量与签名不一致时会导致越界访问或参数错位
     *  修复方案：严格校验参数数量，包括 ParamCount==0 但 ArgCount>0 的场景
     *  架构师审查 P2 修复：移除 Sig.ParamCount > 0 前置条件，
     *  避免签名信息不完整时校验被跳过的漏洞 */
    if (ArgCount != Sig.ParamCount)
    {
        LastError = FString::Printf(TEXT("AdaptIrArgsToAotCall: 参数数量不匹配，期望 %d 实际 %d（方法 %s）"),
            Sig.ParamCount, ArgCount, *Entry.MethodName);
        return false;
    }

    /* 根据签名信息适配参数
     * IR 参数格式：void** 数组，每个元素指向参数值
     * AOT 调用格式：void** 数组，与 IR 格式兼容
     * 当前实现中两者格式一致，直接传递即可
     * 未来如果需要不同的调用约定，可以在此处进行转换 */
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        if (Args && Args[i])
        {
            OutNativeArgs.Add(Args[i]);
        }
        else
        {
            /* 修复 P0-6：参数为空时记录错误日志，便于调试参数传递问题
             *  仍然传递 nullptr 以保持与原实现一致的兼容性，
             *  由 AOT 方法侧决定是否允许 nullptr 参数 */
            UE_LOG(LogTemp, Verbose, TEXT("AdaptIrArgsToAotCall: 方法 %s 第 %d 个参数为空，传递 nullptr"),
                *Entry.MethodName, i);
            OutNativeArgs.Add(nullptr);
        }
    }

    /* 修复 P0-6：校验 ParamSizes 数组与实际参数数量一致
     *  当签名中 ParamSizes 数组长度与 ParamCount 不一致时，
     *  说明签名信息本身有问题，记录警告但继续执行（保持向后兼容） */
    if (Sig.ParamSizes.Num() > 0 && Sig.ParamSizes.Num() != Sig.ParamCount)
    {
        UE_LOG(LogTemp, Warning, TEXT("AdaptIrArgsToAotCall: 方法 %s 签名 ParamSizes 数组长度 %d 与 ParamCount %d 不一致"),
            *Entry.MethodName, Sig.ParamSizes.Num(), Sig.ParamCount);
    }

    /* 实例方法需要补充 this 指针 */
    if (Sig.bIsInstance && ArgCount > 0)
    {
        /* 第一个参数已经是 this 指针，无需额外处理 */
    }

    return true;
}
