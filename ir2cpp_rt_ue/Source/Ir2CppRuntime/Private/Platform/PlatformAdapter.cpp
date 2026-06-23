#include "Platform/PlatformAdapter.h"
#include "Platform/IrIOSMemoryNotifier.h"
#include "HAL/Platform.h"

/**
 * iOS 内存压力通知静态回调函数
 * 将 C 接口的内存压力回调转换为 PlatformAdapter 的 NotifyMemoryPressure 调用
 * @param Level C 接口的内存压力级别
 * @param UserData 用户数据指针，实际为 FIrPlatformAdapter* this 指针
 */
static void IrIOSMemoryPressureCallback(IrMemoryPressureLevel Level, void* UserData)
{
    FIrPlatformAdapter* Adapter = static_cast<FIrPlatformAdapter*>(UserData);
    if (!Adapter)
    {
        return;
    }

    /* 将 C 接口的内存压力级别转换为运行时枚举
     *  数值与 EIrMemoryPressureLevel 对齐 */
    EIrMemoryPressureLevel RuntimeLevel = EIrMemoryPressureLevel::None;
    switch (Level)
    {
    case IrMemoryPressureLevel_None:
        RuntimeLevel = EIrMemoryPressureLevel::None;
        break;
    case IrMemoryPressureLevel_Low:
        RuntimeLevel = EIrMemoryPressureLevel::Low;
        break;
    case IrMemoryPressureLevel_High:
        RuntimeLevel = EIrMemoryPressureLevel::High;
        break;
    case IrMemoryPressureLevel_Critical:
        RuntimeLevel = EIrMemoryPressureLevel::Critical;
        break;
    default:
        RuntimeLevel = EIrMemoryPressureLevel::High;
        break;
    }

    /* 触发 PlatformAdapter 的内存压力通知，通知所有注册的回调 */
    Adapter->NotifyMemoryPressure(RuntimeLevel);
}

FIrPlatformAdapter::FIrPlatformAdapter()
    : CurrentPressureLevel(EIrMemoryPressureLevel::None)
    , bInitialized(false)
    , IOSNotificationObserver(nullptr)
{
}

FIrPlatformAdapter::~FIrPlatformAdapter()
{
    if (bInitialized)
    {
        Shutdown();
    }
}

bool FIrPlatformAdapter::Initialize()
{
    FIrScopeLock Lock(AdapterLock);
    if (bInitialized)
    {
        return true;
    }

    /* 检测当前平台能力，根据编译时宏定义填充 Capabilities */
    DetectPlatformCapabilities();

    /* iOS 平台注册内存压力通知 */
    if (Capabilities.bSupportsMemoryPressureNotification)
    {
        RegisterIOSMemoryPressureNotification();
    }

    bInitialized = true;
    return true;
}

void FIrPlatformAdapter::Shutdown()
{
    FIrScopeLock Lock(AdapterLock);
    if (!bInitialized)
    {
        return;
    }

    /* iOS 平台注销内存压力通知 */
    if (Capabilities.bSupportsMemoryPressureNotification)
    {
        UnregisterIOSMemoryPressureNotification();
    }

    PressureCallbacks.Empty();
    CurrentPressureLevel = EIrMemoryPressureLevel::None;
    bInitialized = false;
}

const FIrPlatformCapabilities& FIrPlatformAdapter::GetCapabilities() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities;
}

bool FIrPlatformAdapter::SupportsJit() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.bSupportsJit;
}

bool FIrPlatformAdapter::SupportsDynamicLoading() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.bSupportsDynamicLoading;
}

bool FIrPlatformAdapter::SupportsExecutableMemory() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.bSupportsExecutableMemory;
}

bool FIrPlatformAdapter::SupportsMemoryPressureNotification() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.bSupportsMemoryPressureNotification;
}

int32_t FIrPlatformAdapter::GetPreferredCardSize() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.PreferredCardSize;
}

EIrMemoryPressureLevel FIrPlatformAdapter::GetMemoryPressureLevel() const
{
    FIrScopeLock Lock(AdapterLock);
    return CurrentPressureLevel;
}

void FIrPlatformAdapter::SetMemoryPressureLevel(EIrMemoryPressureLevel Level)
{
    FIrScopeLock Lock(AdapterLock);
    CurrentPressureLevel = Level;
}

void FIrPlatformAdapter::RegisterMemoryPressureCallback(const FMemoryPressureCallback& Callback)
{
    FIrScopeLock Lock(AdapterLock);
    PressureCallbacks.Add(Callback);
}

void FIrPlatformAdapter::ClearMemoryPressureCallbacks()
{
    /* Phase 7 第二轮审查 P1 修复：清除所有内存压力回调
     *  解绑 GC 集成时调用，避免旧 PlatformAdapter 中残留悬空回调
     *  lambda 捕获了 GCIntegration 的 this 指针，若不清除，
     *  旧适配器触发回调时会访问已析构的 GCIntegration，导致 use-after-free */
    FIrScopeLock Lock(AdapterLock);
    PressureCallbacks.Empty();
}

void FIrPlatformAdapter::NotifyMemoryPressure(EIrMemoryPressureLevel Level)
{
    /* 复制回调列表，避免锁外回调时列表被修改 */
    TArray<FMemoryPressureCallback> CallbacksCopy;
    {
        FIrScopeLock Lock(AdapterLock);
        CurrentPressureLevel = Level;
        CallbacksCopy = PressureCallbacks;
    }

    /* 锁外触发回调，避免回调中再次获取锁导致死锁 */
    for (const auto& Callback : CallbacksCopy)
    {
        if (Callback)
        {
            Callback(Level);
        }
    }
}

bool FIrPlatformAdapter::ShouldDowngradeHybridToInterpreter() const
{
    FIrScopeLock Lock(AdapterLock);
    /* iOS 平台不支持 JIT，Hybrid 模式需要降级为 Interpreter
     *  Hybrid 模式的 AOT 入口+解释器执行体设计在 iOS 上仍然可用，
     *  但由于 iOS 不支持运行时生成可执行代码，Hybrid 模式的优化价值有限
     *  为简化实现和确保合规性，iOS 上 Hybrid 降级为纯 Interpreter */
    return !Capabilities.bSupportsJit;
}

const FString& FIrPlatformAdapter::GetPlatformName() const
{
    FIrScopeLock Lock(AdapterLock);
    return Capabilities.PlatformName;
}

FIrPlatformAdapter& FIrPlatformAdapter::Get()
{
    /* C++11 保证 static 局部变量初始化是线程安全的
     *  调用方负责在首次使用前调用 Initialize() */
    /* Phase 7 架构师审查 P1 修复：此静态单例已废弃
     *  HotUpdateManager::Initialize 创建了独立的 PlatformAdapter 实例
     *  使用此静态单例会得到未初始化的平台能力数据（bInitialized=false）
     *  且静态单例的 iOS 内存通知观察者也不会被正确注销
     *  应通过 FIrHotUpdateManager::GetPlatformAdapter() 获取已初始化的实例
     *  保留此方法仅为向后兼容，后续阶段应移除 */
    static FIrPlatformAdapter Instance;
    return Instance;
}

void FIrPlatformAdapter::DetectPlatformCapabilities()
{
    /* 根据编译时宏定义检测平台能力
     *  iOS 平台限制：
     *  1. W^X 原则：禁止同时拥有可写和可执行权限的内存，不支持 JIT
     *  2. 禁止 dlopen 动态加载动态库
     *  3. 支持内存压力通知（UIApplicationDidReceiveMemoryWarningNotification）
     *  其他平台（Windows/Android/Linux）：
     *  1. 支持 JIT（可分配可执行内存）
     *  2. 支持动态库加载
     *  3. 无内存压力通知（通过其他机制处理内存压力） */

#if PLATFORM_IOS
    Capabilities.bSupportsJit = false;
    Capabilities.bSupportsDynamicLoading = false;
    Capabilities.bSupportsExecutableMemory = false;
    Capabilities.bSupportsMemoryPressureNotification = true;
    Capabilities.bSupportsMmap = true;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 1024;
    Capabilities.PlatformName = TEXT("iOS");
#elif PLATFORM_ANDROID
    Capabilities.bSupportsJit = true;
    Capabilities.bSupportsDynamicLoading = true;
    Capabilities.bSupportsExecutableMemory = true;
    Capabilities.bSupportsMemoryPressureNotification = false;
    Capabilities.bSupportsMmap = true;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 0;
    Capabilities.PlatformName = TEXT("Android");
#elif PLATFORM_WINDOWS
    Capabilities.bSupportsJit = true;
    Capabilities.bSupportsDynamicLoading = true;
    Capabilities.bSupportsExecutableMemory = true;
    Capabilities.bSupportsMemoryPressureNotification = false;
    Capabilities.bSupportsMmap = false;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 0;
    Capabilities.PlatformName = TEXT("Windows");
#elif PLATFORM_LINUX
    Capabilities.bSupportsJit = true;
    Capabilities.bSupportsDynamicLoading = true;
    Capabilities.bSupportsExecutableMemory = true;
    Capabilities.bSupportsMemoryPressureNotification = false;
    Capabilities.bSupportsMmap = true;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 0;
    Capabilities.PlatformName = TEXT("Linux");
#elif PLATFORM_MAC
    Capabilities.bSupportsJit = true;
    Capabilities.bSupportsDynamicLoading = true;
    Capabilities.bSupportsExecutableMemory = true;
    Capabilities.bSupportsMemoryPressureNotification = true;
    Capabilities.bSupportsMmap = true;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 0;
    Capabilities.PlatformName = TEXT("Mac");
#else
    Capabilities.bSupportsJit = true;
    Capabilities.bSupportsDynamicLoading = true;
    Capabilities.bSupportsExecutableMemory = true;
    Capabilities.bSupportsMemoryPressureNotification = false;
    Capabilities.bSupportsMmap = true;
    Capabilities.PreferredCardSize = 512;
    Capabilities.MaxHeapSizeMb = 0;
    Capabilities.PlatformName = TEXT("Unknown");
#endif
}

void FIrPlatformAdapter::RegisterIOSMemoryPressureNotification()
{
#if PLATFORM_IOS
    /* iOS 平台注册内存压力通知
     *  使用 Objective-C 的 NSNotificationCenter 监听
     *  UIApplicationDidReceiveMemoryWarningNotification
     *  通过 IrIOSMemoryNotifier.mm 的 C 接口桥接，避免在 .cpp 文件中混用 Objective-C++ */

    /* 调用 C 接口注册 iOS 内存压力通知
     *  传递 this 指针作为 UserData，回调时用于访问 PlatformAdapter 实例
     *  回调函数 IrIOSMemoryPressureCallback 将 C 接口级别转换为运行时枚举
     *  并调用 NotifyMemoryPressure 通知所有注册的回调（如 GC 集成模块） */
    IOSNotificationObserver = IrRegisterIOSMemoryPressureNotification(IrIOSMemoryPressureCallback, this);

    if (IOSNotificationObserver)
    {
        /* 注册成功，观察者句柄已存储在 IOSNotificationObserver 中 */
    }
    else
    {
        /* 注册失败，可能是 iOS 系统版本不兼容或 NSNotificationCenter 不可用
         *  不影响 PlatformAdapter 初始化，仅缺少内存压力通知能力 */
        UE_LOG(LogTemp, Warning, TEXT("Ir2Cpp: iOS 内存压力通知注册失败 "));
    }
#else
    /* 非 iOS 平台无需注册内存压力通知 */
    IOSNotificationObserver = nullptr;
#endif
}

void FIrPlatformAdapter::UnregisterIOSMemoryPressureNotification()
{
#if PLATFORM_IOS
    /* iOS 平台注销内存压力通知
     *  通过 IrIOSMemoryNotifier.mm 的 C 接口注销 NSNotificationCenter 观察者
     *  注销后释放 Objective-C 观察者对象，避免内存泄漏 */

    if (IOSNotificationObserver)
    {
        /* 调用 C 接口注销观察者
         *  IrUnregisterIOSMemoryPressureNotification 内部会 removeObserver 并 release 对象 */
        IrUnregisterIOSMemoryPressureNotification(IOSNotificationObserver);
        IOSNotificationObserver = nullptr;
    }
#else
    IOSNotificationObserver = nullptr;
#endif
}
