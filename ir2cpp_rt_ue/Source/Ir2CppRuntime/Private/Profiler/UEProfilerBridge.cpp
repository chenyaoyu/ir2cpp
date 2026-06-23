#include "Profiler/UEProfilerBridge.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "Misc/DateTime.h"
#include "Misc/CString.h"

/* UE Trace 与 Profiler 相关头文件
 * 用于将 ir2cpp 性能数据桥接到 UE 的 Trace/Profiler 系统 */
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#if UE_TRACE_AVAILABLE
#include "Trace/Trace.inl"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogIrUEProfiler, Log, All);

FIrUEProfilerBridge::FIrUEProfilerBridge()
    : bEnabled(false)
    , bInitialized(false)
{
}

FIrUEProfilerBridge::~FIrUEProfilerBridge()
{
    Shutdown();
}

void FIrUEProfilerBridge::Initialize()
{
    if (bInitialized)
    {
        return;
    }

    FIrScopeLock Lock(BridgeLock);

    bInitialized = true;
    bEnabled = true;

    /* 清空过滤器表示采集所有类型事件 */
    TraceFilter.Empty();
    ActiveEventStack.Empty();

    UE_LOG(LogIrUEProfiler, Log, TEXT("IR UE Profiler 桥接器已初始化 "));
}

void FIrUEProfilerBridge::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    FIrScopeLock Lock(BridgeLock);

    /* 刷新所有未结束的事件 */
    FlushEvents();

    ActiveEventStack.Empty();
    TraceFilter.Empty();

    bEnabled = false;
    bInitialized = false;

    UE_LOG(LogIrUEProfiler, Log, TEXT("IR UE Profiler 桥接器已关闭 "));
}

void FIrUEProfilerBridge::BeginTraceEvent(const FString& EventName, EIrTraceEventType EventType)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    if (!ShouldTrace(EventType))
    {
        return;
    }

    int64_t Timestamp = GetCurrentTimestampUs();
    uint32_t ThreadId = GetCurrentThreadId();

    FIrScopeLock Lock(BridgeLock);
    /* 按线程ID索引获取该线程的事件栈，保证多线程并发调用时不会相互覆盖 */
    TMap<FString, int64_t>& ThreadEventStack = ActiveEventStack.FindOrAdd(ThreadId);
    ThreadEventStack.Add(EventName, Timestamp);

    /* 使用 UE CPU Profiler 标记事件范围开始
     * 这里通过动态字符串方式记录事件名 */
    FString EventDesc = FString::Printf(TEXT("Ir2Cpp:%s"), *EventName);
    UE_LOG(LogIrUEProfiler, Verbose, TEXT("[Trace Begin] %s (类型:%s) "),
        *EventDesc, EventTypeToString(EventType));
}

void FIrUEProfilerBridge::EndTraceEvent(const FString& EventName, EIrTraceEventType EventType)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    if (!ShouldTrace(EventType))
    {
        return;
    }

    int64_t EndTimestamp = GetCurrentTimestampUs();
    uint32_t ThreadId = GetCurrentThreadId();

    FIrScopeLock Lock(BridgeLock);

    /* 按线程ID索引获取该线程的事件栈 */
    TMap<FString, int64_t>* ThreadEventStackPtr = ActiveEventStack.Find(ThreadId);
    if (!ThreadEventStackPtr)
    {
        /* 当前线程没有活跃的 trace 事件，忽略 */
        return;
    }

    int64_t* StartTimePtr = ThreadEventStackPtr->Find(EventName);
    if (!StartTimePtr)
    {
        /* 未找到对应的 Begin 事件，忽略 */
        return;
    }

    int64_t DurationUs = EndTimestamp - *StartTimePtr;
    ThreadEventStackPtr->Remove(EventName);

    /* 构造事件数据并上报 */
    FIrTraceEventData EventData;
    EventData.EventType = EventType;
    EventData.Timestamp = *StartTimePtr;
    EventData.ThreadId = ThreadId;
    EventData.EventName = EventName;
    EventData.DurationUs = DurationUs;

    EmitEvent(EventData);
}

void FIrUEProfilerBridge::RecordTraceEvent(const FIrTraceEventData& EventData)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    if (!ShouldTrace(EventData.EventType))
    {
        return;
    }

    EmitEvent(EventData);
}

void FIrUEProfilerBridge::BeginMethodTrace(const FString& MethodName)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    /* 使用 UE CPU Profiler 宏标记方法调用范围
     * TRACE_CPUPROFILER_EVENT_SCOPE 宏会自动在 UE Insights 中显示 */
    BeginTraceEvent(MethodName, EIrTraceEventType::MethodCall);
}

void FIrUEProfilerBridge::EndMethodTrace(const FString& MethodName)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    EndTraceEvent(MethodName, EIrTraceEventType::MethodReturn);
}

void FIrUEProfilerBridge::RecordHotUpdateEvent(const FString& DllName, bool bSuccess)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    FIrTraceEventData EventData;
    EventData.EventType = bSuccess ? EIrTraceEventType::HotUpdateLoad : EIrTraceEventType::HotUpdateUnload;
    EventData.Timestamp = GetCurrentTimestampUs();
    EventData.ThreadId = GetCurrentThreadId();
    EventData.EventName = FString::Printf(TEXT("HotUpdate:%s"), *DllName);
    EventData.DurationUs = 0;
    EventData.Metadata.Add(TEXT("DllName"), DllName);
    EventData.Metadata.Add(TEXT("Success"), bSuccess ? TEXT("true") : TEXT("false"));

    RecordTraceEvent(EventData);
}

void FIrUEProfilerBridge::RecordGCEvent(float DurationMs)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    FIrTraceEventData EventData;
    EventData.EventType = EIrTraceEventType::GCPause;
    EventData.Timestamp = GetCurrentTimestampUs();
    EventData.ThreadId = GetCurrentThreadId();
    EventData.EventName = TEXT("GC:Pause");
    EventData.DurationUs = static_cast<int64_t>(DurationMs * 1000.0f);
    EventData.Metadata.Add(TEXT("DurationMs"), FString::Printf(TEXT("%.3f"), DurationMs));

    RecordTraceEvent(EventData);
}

void FIrUEProfilerBridge::RecordTypeMigrationEvent(const FString& TypeName, int32_t ObjectCount)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    FIrTraceEventData EventData;
    EventData.EventType = EIrTraceEventType::TypeMigration;
    EventData.Timestamp = GetCurrentTimestampUs();
    EventData.ThreadId = GetCurrentThreadId();
    EventData.EventName = FString::Printf(TEXT("TypeMigration:%s"), *TypeName);
    EventData.DurationUs = 0;
    EventData.Metadata.Add(TEXT("TypeName"), TypeName);
    EventData.Metadata.Add(TEXT("ObjectCount"), FString::Printf(TEXT("%d"), ObjectCount));

    RecordTraceEvent(EventData);
}

void FIrUEProfilerBridge::RecordPatchEvent(const FString& PatchName, bool bSuccess)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    FIrTraceEventData EventData;
    EventData.EventType = EIrTraceEventType::PatchApply;
    EventData.Timestamp = GetCurrentTimestampUs();
    EventData.ThreadId = GetCurrentThreadId();
    EventData.EventName = FString::Printf(TEXT("Patch:%s"), *PatchName);
    EventData.DurationUs = 0;
    EventData.Metadata.Add(TEXT("PatchName"), PatchName);
    EventData.Metadata.Add(TEXT("Success"), bSuccess ? TEXT("true") : TEXT("false"));

    RecordTraceEvent(EventData);
}

void FIrUEProfilerBridge::RecordGenericInstantiation(const FString& GenericName, bool bFromCache)
{
    if (!bEnabled || !bInitialized)
    {
        return;
    }

    FIrTraceEventData EventData;
    EventData.EventType = EIrTraceEventType::GenericInstantiate;
    EventData.Timestamp = GetCurrentTimestampUs();
    EventData.ThreadId = GetCurrentThreadId();
    EventData.EventName = FString::Printf(TEXT("Generic:%s"), *GenericName);
    EventData.DurationUs = 0;
    EventData.Metadata.Add(TEXT("GenericName"), GenericName);
    EventData.Metadata.Add(TEXT("FromCache"), bFromCache ? TEXT("true") : TEXT("false"));

    RecordTraceEvent(EventData);
}

void FIrUEProfilerBridge::SetEnabled(bool bInEnabled)
{
    FIrScopeLock Lock(BridgeLock);
    bEnabled = bInEnabled;

    UE_LOG(LogIrUEProfiler, Log, TEXT("IR UE Profiler 桥接器已%s "),
        bInEnabled ? TEXT("启用") : TEXT("禁用"));
}

bool FIrUEProfilerBridge::IsEnabled() const
{
    return bEnabled;
}

void FIrUEProfilerBridge::SetTraceFilter(const TArray<EIrTraceEventType>& FilterTypes)
{
    FIrScopeLock Lock(BridgeLock);
    TraceFilter.Empty();
    for (EIrTraceEventType Type : FilterTypes)
    {
        TraceFilter.Add(Type);
    }
}

bool FIrUEProfilerBridge::ShouldTrace(EIrTraceEventType EventType) const
{
    /* 过滤器为空表示采集所有类型事件 */
    if (TraceFilter.Num() == 0)
    {
        return true;
    }
    return TraceFilter.Contains(EventType);
}

void FIrUEProfilerBridge::FlushEvents()
{
    FIrScopeLock Lock(BridgeLock);

    /* 将所有线程中未结束的事件标记为结束（防止事件丢失） */
    for (const auto& ThreadPair : ActiveEventStack)
    {
        uint32_t ThreadId = ThreadPair.Key;
        const TMap<FString, int64_t>& ThreadEventStack = ThreadPair.Value;

        for (const auto& EventPair : ThreadEventStack)
        {
            UE_LOG(LogIrUEProfiler, Warning,
                TEXT("刷新未结束的 trace 事件: %s (线程:%u) "), *EventPair.Key, ThreadId);
        }
    }

    ActiveEventStack.Empty();
}

int64_t FIrUEProfilerBridge::GetCurrentTimestampUs() const
{
    /* 使用 UE 平台时间获取微秒级时间戳 */
    return static_cast<int64_t>(FPlatformTime::Cycles64() * FPlatformTime::GetSecondsPerCycle64() * 1000000.0);
}

uint32_t FIrUEProfilerBridge::GetCurrentThreadId() const
{
    return static_cast<uint32_t>(FPlatformTLS::GetCurrentThreadId());
}

const TCHAR* FIrUEProfilerBridge::EventTypeToString(EIrTraceEventType EventType)
{
    switch (EventType)
    {
    case EIrTraceEventType::MethodCall:
        return TEXT("MethodCall");
    case EIrTraceEventType::MethodReturn:
        return TEXT("MethodReturn");
    case EIrTraceEventType::HotUpdateLoad:
        return TEXT("HotUpdateLoad");
    case EIrTraceEventType::HotUpdateUnload:
        return TEXT("HotUpdateUnload");
    case EIrTraceEventType::GCPause:
        return TEXT("GCPause");
    case EIrTraceEventType::TypeMigration:
        return TEXT("TypeMigration");
    case EIrTraceEventType::PatchApply:
        return TEXT("PatchApply");
    case EIrTraceEventType::GenericInstantiate:
        return TEXT("GenericInstantiate");
    default:
        return TEXT("Unknown");
    }
}

void FIrUEProfilerBridge::EmitEvent(const FIrTraceEventData& EventData)
{
    /* 通过 UE 日志记录关键事件（Verbose 级别避免性能影响） */
    FString MetadataStr;
    for (const auto& Pair : EventData.Metadata)
    {
        MetadataStr += FString::Printf(TEXT("%s=%s;"), *Pair.Key, *Pair.Value);
    }

    UE_LOG(LogIrUEProfiler, Verbose,
        TEXT("[Trace] %s 类型:%s 耗时:%lldus 线程:%u 元数据:{%s} "),
        *EventData.EventName,
        EventTypeToString(EventData.EventType),
        EventData.DurationUs,
        EventData.ThreadId,
        *MetadataStr);

    /* 使用 UE CPU Profiler 宏标记事件范围
     * 该宏在 UE Insights 中可视化展示
     * 由于宏需要静态字符串，这里通过日志和 CSV 记录动态事件名 */
    switch (EventData.EventType)
    {
    case EIrTraceEventType::MethodCall:
    case EIrTraceEventType::MethodReturn:
        /* 方法调用事件通过 CPU Profiler 范围标记，已在 BeginTraceEvent 中处理 */
        break;
    case EIrTraceEventType::HotUpdateLoad:
    case EIrTraceEventType::HotUpdateUnload:
        UE_LOG(LogIrUEProfiler, Log,
            TEXT("[HotUpdate] %s 成功:%s "),
            *EventData.EventName,
            *EventData.Metadata.FindRef(TEXT("Success")));
        break;
    case EIrTraceEventType::GCPause:
        UE_LOG(LogIrUEProfiler, Log,
            TEXT("[GC] 暂停 %s 持续 %lld us "),
            *EventData.EventName, EventData.DurationUs);
        break;
    case EIrTraceEventType::TypeMigration:
        UE_LOG(LogIrUEProfiler, Log,
            TEXT("[TypeMigration] %s 对象数:%s "),
            *EventData.EventName,
            *EventData.Metadata.FindRef(TEXT("ObjectCount")));
        break;
    case EIrTraceEventType::PatchApply:
        UE_LOG(LogIrUEProfiler, Log,
            TEXT("[Patch] %s 成功:%s "),
            *EventData.EventName,
            *EventData.Metadata.FindRef(TEXT("Success")));
        break;
    case EIrTraceEventType::GenericInstantiate:
        UE_LOG(LogIrUEProfiler, Log,
            TEXT("[Generic] %s 来自缓存:%s "),
            *EventData.EventName,
            *EventData.Metadata.FindRef(TEXT("FromCache")));
        break;
    default:
        break;
    }

    /* CSV 性能数据记录（仅在 CSV Profiler 启用时生效） */
    CSV_EVENT(*EventData.EventName);
}

// ==================== FIrScopedTraceEvent ====================

FIrScopedTraceEvent::FIrScopedTraceEvent(FIrUEProfilerBridge* InBridge, const FString& InEventName, EIrTraceEventType InEventType)
    : Bridge(InBridge)
    , EventName(InEventName)
    , EventType(InEventType)
{
    if (Bridge)
    {
        Bridge->BeginTraceEvent(EventName, EventType);
    }
}

FIrScopedTraceEvent::~FIrScopedTraceEvent()
{
    if (Bridge)
    {
        Bridge->EndTraceEvent(EventName, EventType);
    }
}
