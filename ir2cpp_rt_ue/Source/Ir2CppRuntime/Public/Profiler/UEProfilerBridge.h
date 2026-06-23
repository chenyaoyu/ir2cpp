#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * IR Trace 事件类型枚举
 * 描述 ir2cpp 运行时上报到 UE Trace 系统的事件类别
 */
enum class EIrTraceEventType : uint8
{
    MethodCall = 0,           // 方法调用
    MethodReturn = 1,         // 方法返回
    HotUpdateLoad = 2,        // 热更新加载
    HotUpdateUnload = 3,      // 热更新卸载
    GCPause = 4,              // GC暂停
    TypeMigration = 5,        // 类型迁移
    PatchApply = 6,           // 补丁应用
    GenericInstantiate = 7,   // 泛型实例化
};

/**
 * IR Trace 事件数据
 * 描述一次上报到 UE Trace 系统的事件完整信息
 */
struct FIrTraceEventData
{
    /** 事件类型 */
    EIrTraceEventType EventType;
    /** 时间戳（微秒） */
    int64_t Timestamp;
    /** 线程ID */
    uint32_t ThreadId;
    /** 事件名 */
    FString EventName;
    /** 持续时间（微秒） */
    int64_t DurationUs;
    /** 附加元数据（键值对） */
    TMap<FString, FString> Metadata;

    /** 默认构造 */
    FIrTraceEventData()
        : EventType(EIrTraceEventType::MethodCall)
        , Timestamp(0)
        , ThreadId(0)
        , DurationUs(0)
    {
    }
};

/**
 * IR UE Profiler 桥接器
 * 将 ir2cpp 运行时的性能分析数据桥接到 Unreal Engine 的 Trace/Profiler 系统
 * 对标 HybridCLR 通过 Unity Profiler API 集成性能分析的实现方式
 */
class FIrUEProfilerBridge
{
public:
    /** 构造 UE Profiler 桥接器 */
    FIrUEProfilerBridge();
    /** 析构 UE Profiler 桥接器 */
    ~FIrUEProfilerBridge();

    /** 初始化 UE Profiler 桥接 */
    void Initialize();
    /** 关闭 UE Profiler 桥接 */
    void Shutdown();

    /**
     * 开始 trace 事件
     * @param EventName 事件名
     * @param EventType 事件类型
     */
    void BeginTraceEvent(const FString& EventName, EIrTraceEventType EventType);

    /**
     * 结束 trace 事件
     * @param EventName 事件名
     * @param EventType 事件类型
     */
    void EndTraceEvent(const FString& EventName, EIrTraceEventType EventType);

    /**
     * 记录一次性 trace 事件
     * @param EventData 事件数据
     */
    void RecordTraceEvent(const FIrTraceEventData& EventData);

    /**
     * 开始方法 trace
     * @param MethodName 方法名
     */
    void BeginMethodTrace(const FString& MethodName);

    /**
     * 结束方法 trace
     * @param MethodName 方法名
     */
    void EndMethodTrace(const FString& MethodName);

    /**
     * 记录热更新事件
     * @param DllName DLL 名
     * @param bSuccess 是否成功
     */
    void RecordHotUpdateEvent(const FString& DllName, bool bSuccess);

    /**
     * 记录 GC 事件
     * @param DurationMs GC 暂停时长（毫秒）
     */
    void RecordGCEvent(float DurationMs);

    /**
     * 记录类型迁移事件
     * @param TypeName 类型名
     * @param ObjectCount 迁移的对象数量
     */
    void RecordTypeMigrationEvent(const FString& TypeName, int32_t ObjectCount);

    /**
     * 记录补丁事件
     * @param PatchName 补丁名
     * @param bSuccess 是否成功
     */
    void RecordPatchEvent(const FString& PatchName, bool bSuccess);

    /**
     * 记录泛型实例化事件
     * @param GenericName 泛型名
     * @param bFromCache 是否来自缓存
     */
    void RecordGenericInstantiation(const FString& GenericName, bool bFromCache);

    /**
     * 启用/禁用 trace
     * @param bEnabled 是否启用
     */
    void SetEnabled(bool bEnabled);

    /** 是否启用 trace */
    bool IsEnabled() const;

    /**
     * 设置 trace 过滤器
     * @param FilterTypes 需要采集的事件类型列表
     */
    void SetTraceFilter(const TArray<EIrTraceEventType>& FilterTypes);

    /**
     * 是否应该 trace 该类型
     * @param EventType 事件类型
     * @return 是否应该采集
     */
    bool ShouldTrace(EIrTraceEventType EventType) const;

    /** 刷新事件缓冲 */
    void FlushEvents();

private:
    /**
     * 获取当前时间戳（微秒）
     * @return 当前时间戳（微秒）
     */
    int64_t GetCurrentTimestampUs() const;

    /**
     * 获取当前线程ID
     * @return 当前线程ID
     */
    uint32_t GetCurrentThreadId() const;

    /**
     * 将事件类型转换为字符串描述
     * @param EventType 事件类型
     * @return 事件类型字符串
     */
    static const TCHAR* EventTypeToString(EIrTraceEventType EventType);

    /**
     * 内部记录事件到 UE 日志和 Trace 系统
     * @param EventData 事件数据
     */
    void EmitEvent(const FIrTraceEventData& EventData);

    /** 是否已启用 */
    bool bEnabled;
    /** 是否已初始化 */
    bool bInitialized;
    /** trace 过滤器（空数组表示采集所有类型） */
    TSet<EIrTraceEventType> TraceFilter;
    /** 活跃 trace 事件栈（线程ID → 事件名 → 开始时间戳，按线程隔离保证线程安全） */
    TMap<uint32, TMap<FString, int64_t>> ActiveEventStack;
    /** 桥接器锁 */
    FCriticalSection BridgeLock;
};

/**
 * IR Scoped Trace 事件守卫
 * RAII 模式确保异常安全，构造时 BeginTraceEvent，析构时 EndTraceEvent
 */
class FIrScopedTraceEvent
{
public:
    /**
     * 构造并开始 trace 事件
     * @param InBridge UE Profiler 桥接器指针
     * @param InEventName 事件名
     * @param InEventType 事件类型
     */
    FIrScopedTraceEvent(FIrUEProfilerBridge* InBridge, const FString& InEventName, EIrTraceEventType InEventType);

    /** 析构并结束 trace 事件 */
    ~FIrScopedTraceEvent();

private:
    /** 禁止拷贝 */
    FIrScopedTraceEvent(const FIrScopedTraceEvent&) = delete;
    FIrScopedTraceEvent& operator=(const FIrScopedTraceEvent&) = delete;
    /** UE Profiler 桥接器指针（非拥有） */
    FIrUEProfilerBridge* Bridge;
    /** 事件名 */
    FString EventName;
    /** 事件类型 */
    EIrTraceEventType EventType;
};
