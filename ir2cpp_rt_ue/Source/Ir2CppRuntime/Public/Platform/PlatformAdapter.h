#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 平台能力描述结构
 * 描述当前运行时平台支持的执行能力，用于 DHE 决策和 GC 适配
 */
struct FIrPlatformCapabilities
{
    /** 是否支持 JIT 编译（iOS 不支持，Windows/Android/Linux 支持） */
    bool bSupportsJit;
    /** 是否支持动态库加载（iOS 不支持 dlopen，其他平台支持） */
    bool bSupportsDynamicLoading;
    /** 是否支持可执行内存分配（iOS W^X 限制，不支持） */
    bool bSupportsExecutableMemory;
    /** 是否支持内存压力通知（iOS 支持 UIApplicationDidReceiveMemoryWarningNotification） */
    bool bSupportsMemoryPressureNotification;
    /** 是否支持 mmap（Windows 不支持原生 mmap，使用 VirtualAlloc） */
    bool bSupportsMmap;
    /** 推荐的 GC 卡大小（字节，iOS 推荐 512，其他平台可更大） */
    int32_t PreferredCardSize;
    /** 平台推荐的最大堆大小（MB，0 表示不限制） */
    int32_t MaxHeapSizeMb;
    /** 平台名称 */
    FString PlatformName;

    /** 默认构造 */
    FIrPlatformCapabilities()
        : bSupportsJit(true)
        , bSupportsDynamicLoading(true)
        , bSupportsExecutableMemory(true)
        , bSupportsMemoryPressureNotification(false)
        , bSupportsMmap(true)
        , PreferredCardSize(512)
        , MaxHeapSizeMb(0)
        , PlatformName(TEXT("Unknown"))
    {
    }
};

/**
 * 内存压力级别枚举
 * 描述当前平台内存压力的严重程度，用于触发不同级别的 GC 响应
 */
enum class EIrMemoryPressureLevel : uint8
{
    None = 0,       // 无内存压力
    Low = 1,        // 低内存压力，建议增量 GC
    High = 2,       // 高内存压力，触发全量 GC
    Critical = 3,   // 临界内存压力，触发全量 GC 并释放缓存
};

/**
 * 平台适配器
 * 统一封装各平台差异，提供平台能力查询和平台特定操作
 * 参考 HybridCLR 在 iOS/Android/Windows 等平台的差异化处理方式
 */
class FIrPlatformAdapter
{
public:
    /** 构造函数 */
    FIrPlatformAdapter();
    /** 析构函数 */
    ~FIrPlatformAdapter();

    /**
     * 初始化平台适配器
     * 检测当前运行平台，填充平台能力描述
     * @return 初始化是否成功
     */
    bool Initialize();

    /** 关闭平台适配器，释放平台资源 */
    void Shutdown();

    /**
     * 获取当前平台能力描述
     * @return 平台能力结构体引用
     */
    const FIrPlatformCapabilities& GetCapabilities() const;

    /**
     * 查询当前平台是否支持 JIT 编译
     * iOS 平台由于 W^X 限制，返回 false
     * @return true 表示支持 JIT
     */
    bool SupportsJit() const;

    /**
     * 查询当前平台是否支持动态库加载
     * iOS 平台不支持 dlopen，返回 false
     * @return true 表示支持动态库加载
     */
    bool SupportsDynamicLoading() const;

    /**
     * 查询当前平台是否支持可执行内存分配
     * iOS 平台 W^X 限制，返回 false
     * @return true 表示支持可执行内存分配
     */
    bool SupportsExecutableMemory() const;

    /**
     * 查询当前平台是否支持内存压力通知
     * iOS 平台支持 UIApplicationDidReceiveMemoryWarningNotification
     * @return true 表示支持内存压力通知
     */
    bool SupportsMemoryPressureNotification() const;

    /**
     * 获取推荐的 GC 卡大小
     * @return 卡大小（字节）
     */
    int32_t GetPreferredCardSize() const;

    /**
     * 获取当前内存压力级别
     * @return 内存压力级别
     */
    EIrMemoryPressureLevel GetMemoryPressureLevel() const;

    /**
     * 设置内存压力级别（由平台内存警告回调调用）
     * @param Level 新的内存压力级别
     */
    void SetMemoryPressureLevel(EIrMemoryPressureLevel Level);

    /**
     * 注册内存压力回调
     * 当平台发出内存警告时，通过回调通知调用方
     * @param Callback 内存压力回调函数
     */
    typedef TFunction<void(EIrMemoryPressureLevel)> FMemoryPressureCallback;
    void RegisterMemoryPressureCallback(const FMemoryPressureCallback& Callback);

    /**
     * 清除所有内存压力回调（Phase 7 第二轮审查 P1 修复）
     * 解绑 GC 集成时调用，避免旧 PlatformAdapter 中残留悬空回调
     * 场景：SetPlatformAdapter(nullptr) 时，需从旧 PlatformAdapter 注销回调，
     *  否则旧适配器仍持有捕获 this 的 lambda，存在悬空回调风险
     */
    void ClearMemoryPressureCallbacks();

    /**
     * 触发内存压力通知（内部调用，由平台事件触发）
     * @param Level 内存压力级别
     */
    void NotifyMemoryPressure(EIrMemoryPressureLevel Level);

    /**
     * 获取平台推荐的 Hybrid 模式降级策略
     * iOS 平台 Hybrid 模式降级为 Interpreter
     * @return true 表示应将 Hybrid 降级为 Interpreter
     */
    bool ShouldDowngradeHybridToInterpreter() const;

    /**
     * 获取平台名称
     * @return 平台名称字符串
     */
    const FString& GetPlatformName() const;

    /**
     * 获取平台适配器单例
     * @return 平台适配器引用
     */
    static FIrPlatformAdapter& Get();

private:
    /**
     * 检测当前平台能力
     * 根据编译时宏定义填充 FIrPlatformCapabilities
     */
    void DetectPlatformCapabilities();

    /**
     * 注册 iOS 内存压力通知
     * 监听 UIApplicationDidReceiveMemoryWarningNotification
     */
    void RegisterIOSMemoryPressureNotification();

    /**
     * 注销 iOS 内存压力通知
     */
    void UnregisterIOSMemoryPressureNotification();

    /** 平台能力描述 */
    FIrPlatformCapabilities Capabilities;
    /** 当前内存压力级别 */
    EIrMemoryPressureLevel CurrentPressureLevel;
    /** 内存压力回调列表 */
    TArray<FMemoryPressureCallback> PressureCallbacks;
    /** 适配器锁 */
    mutable FCriticalSection AdapterLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** iOS 内存通知观察者指针（iOS 平台使用） */
    void* IOSNotificationObserver;
};
