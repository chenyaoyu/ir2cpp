#include "Profiler/IrProfiler.h"
#include "Profiler/UEProfilerBridge.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"

FIrProfiler::FIrProfiler()
    : bEnabled(false)
    , SampleRate(1.0f)
    , AutoFlushInterval(0.0f)
    , CurrentAllocatedBytes(0)
    , SampleCounter(0)
    , UEProfilerBridgePtr(nullptr)
{
}

FIrProfiler::~FIrProfiler()
{
    Reset();
}

void FIrProfiler::Enable()
{
    FIrScopeLock Lock(ProfileLock);
    bEnabled = true;
}

void FIrProfiler::Disable()
{
    FIrScopeLock Lock(ProfileLock);
    bEnabled = false;
}

bool FIrProfiler::IsEnabled() const
{
    return bEnabled;
}

void FIrProfiler::BeginMethodCall(const FString& MethodName)
{
    /* 仅在启用时采集，避免性能开销 */
    if (!bEnabled)
    {
        return;
    }

    /* 同步通知 UE Profiler 桥接器，将方法调用事件上报到 UE Trace 系统 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->BeginMethodTrace(MethodName);
    }

    /* 采样率控制：随机采样跳过逻辑
     * 当采样率小于1.0时，使用随机数决定是否跳过本次采集
     * 采样率=0.5表示约50%的方法调用会被采集
     * 采样率=0.1表示约10%的方法调用会被采集 */
    if (SampleRate < 1.0f)
    {
        /* 使用快速随机数生成器进行采样决策 */
        float RandomValue = FMath::FRand();
        if (RandomValue >= SampleRate)
        {
            return;
        }
    }

    FIrScopeLock Lock(ProfileLock);

    /* 记录调用栈帧 */
    FIrProfileStackEntry StackEntry;
    StackEntry.MethodName = MethodName;
    StackEntry.StartTimeSeconds = FPlatformTime::Seconds();
    StackEntry.ChildTimeMs = 0.0;
    CallStack.Add(StackEntry);
}

void FIrProfiler::EndMethodCall(const FString& MethodName)
{
    /* 仅在启用时采集 */
    if (!bEnabled)
    {
        return;
    }

    /* 同步通知 UE Profiler 桥接器，将方法返回事件上报到 UE Trace 系统 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->EndMethodTrace(MethodName);
    }

    double EndTimeSeconds = FPlatformTime::Seconds();

    FIrScopeLock Lock(ProfileLock);

    /* 从调用栈中查找匹配的栈帧（从栈顶向下查找，支持递归调用） */
    int32_t StackIndex = -1;
    for (int32_t i = CallStack.Num() - 1; i >= 0; --i)
    {
        if (CallStack[i].MethodName == MethodName)
        {
            StackIndex = i;
            break;
        }
    }

    if (StackIndex < 0)
    {
        /* 未找到匹配的 BeginMethodCall，忽略 */
        return;
    }

    /* 计算本次调用耗时 */
    FIrProfileStackEntry& Entry = CallStack[StackIndex];
    double ElapsedMs = (EndTimeSeconds - Entry.StartTimeSeconds) * 1000.0;

    /* 计算自身耗时（总耗时 - 子方法耗时） */
    double SelfMs = ElapsedMs - Entry.ChildTimeMs;
    if (SelfMs < 0.0)
    {
        SelfMs = 0.0;
    }

    /* 更新方法性能数据 */
    UpdateMethodProfile(MethodName, ElapsedMs);

    /* 更新自身耗时 */
    FIrMethodProfileData* ProfileData = MethodProfileMap.Find(MethodName);
    if (ProfileData)
    {
        ProfileData->SelfTimeMs += SelfMs;
    }

    /* 将本次调用的耗时累加到父栈帧的子方法耗时中 */
    if (StackIndex > 0)
    {
        CallStack[StackIndex - 1].ChildTimeMs += ElapsedMs;
    }

    /* 弹出栈帧 */
    CallStack.RemoveAt(StackIndex);
}

void FIrProfiler::UpdateMethodProfile(const FString& MethodName, double ElapsedMs)
{
    FIrMethodProfileData* Existing = MethodProfileMap.Find(MethodName);
    if (!Existing)
    {
        /* 首次调用，创建性能数据 */
        FIrMethodProfileData NewData;
        NewData.MethodName = MethodName;
        NewData.CallCount = 1;
        NewData.TotalTimeMs = ElapsedMs;
        NewData.MinTimeMs = ElapsedMs;
        NewData.MaxTimeMs = ElapsedMs;
        NewData.AvgTimeMs = ElapsedMs;
        NewData.SelfTimeMs = 0.0;
        NewData.LastCallTimeMs = ElapsedMs;
        MethodProfileMap.Add(MethodName, NewData);
    }
    else
    {
        /* 累加统计 */
        Existing->CallCount += 1;
        Existing->TotalTimeMs += ElapsedMs;
        Existing->AvgTimeMs = Existing->TotalTimeMs / static_cast<double>(Existing->CallCount);
        Existing->LastCallTimeMs = ElapsedMs;

        /* 更新最小/最大耗时 */
        if (ElapsedMs < Existing->MinTimeMs || Existing->CallCount == 1)
        {
            Existing->MinTimeMs = ElapsedMs;
        }
        if (ElapsedMs > Existing->MaxTimeMs)
        {
            Existing->MaxTimeMs = ElapsedMs;
        }
    }
}

const FIrMethodProfileData* FIrProfiler::GetMethodProfile(const FString& MethodName) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));
    return MethodProfileMap.Find(MethodName);
}

TArray<FIrMethodProfileData> FIrProfiler::GetAllMethodProfiles() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));

    TArray<FIrMethodProfileData> Result;
    Result.Reserve(MethodProfileMap.Num());
    for (const auto& Pair : MethodProfileMap)
    {
        Result.Add(Pair.Value);
    }
    return Result;
}

TArray<FIrMethodProfileData> FIrProfiler::GetTopHotMethods(int32_t Count) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));

    /* 收集所有方法性能数据 */
    TArray<FIrMethodProfileData> AllProfiles;
    AllProfiles.Reserve(MethodProfileMap.Num());
    for (const auto& Pair : MethodProfileMap)
    {
        AllProfiles.Add(Pair.Value);
    }

    /* 按总耗时降序排序 */
    AllProfiles.Sort([](const FIrMethodProfileData& A, const FIrMethodProfileData& B)
    {
        return A.TotalTimeMs > B.TotalTimeMs;
    });

    /* 返回前 Count 个 */
    if (Count >= AllProfiles.Num())
    {
        return AllProfiles;
    }

    TArray<FIrMethodProfileData> Result;
    for (int32_t i = 0; i < Count && i < AllProfiles.Num(); ++i)
    {
        Result.Add(AllProfiles[i]);
    }
    return Result;
}

void FIrProfiler::Reset()
{
    FIrScopeLock Lock(ProfileLock);
    MethodProfileMap.Empty();
    CallStack.Empty();
    MemoryData = FIrMemoryProfileData();
    CurrentAllocatedBytes = 0;
    SampleCounter = 0;
}

FString FIrProfiler::GenerateReport() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));

    FString Report;
    Report += TEXT("========== IR2CPP 性能分析报告 ==========\n");
    Report += FString::Printf(TEXT("生成时间: %s\n"), *FDateTime::Now().ToString());
    Report += FString::Printf(TEXT("分析方法数: %d\n"), MethodProfileMap.Num());
    Report += TEXT("\n");

    /* 按总耗时降序排序输出 */
    TArray<FIrMethodProfileData> SortedProfiles;
    for (const auto& Pair : MethodProfileMap)
    {
        SortedProfiles.Add(Pair.Value);
    }
    SortedProfiles.Sort([](const FIrMethodProfileData& A, const FIrMethodProfileData& B)
    {
        return A.TotalTimeMs > B.TotalTimeMs;
    });

    /* 表头 */
    Report += TEXT("------------------------------------------------------------------------------------------------------------------------\n");
    Report += FString::Printf(TEXT("%-40s %10s %12s %12s %12s %12s %12s %12s\n"),
        TEXT("方法名"), TEXT("调用次数"), TEXT("总耗时(ms)"), TEXT("最小(ms)"),
        TEXT("最大(ms)"), TEXT("平均(ms)"), TEXT("自身(ms)"), TEXT("最近(ms)"));
    Report += TEXT("------------------------------------------------------------------------------------------------------------------------\n");

    /* 数据行 */
    for (const FIrMethodProfileData& Data : SortedProfiles)
    {
        Report += FString::Printf(TEXT("%-40s %10lld %12.3f %12.3f %12.3f %12.3f %12.3f %12.3f\n"),
            *Data.MethodName,
            static_cast<int64>(Data.CallCount),
            Data.TotalTimeMs,
            Data.MinTimeMs,
            Data.MaxTimeMs,
            Data.AvgTimeMs,
            Data.SelfTimeMs,
            Data.LastCallTimeMs);
    }

    Report += TEXT("------------------------------------------------------------------------------------------------------------------------\n");

    /* 内存统计 */
    Report += TEXT("\n========== 内存统计 ==========\n");
    Report += FString::Printf(TEXT("总分配字节数: %lld\n"), static_cast<int64>(MemoryData.TotalAllocatedBytes));
    Report += FString::Printf(TEXT("活跃对象数: %lld\n"), static_cast<int64>(MemoryData.ActiveObjectCount));
    Report += FString::Printf(TEXT("峰值内存使用: %lld 字节\n"), static_cast<int64>(MemoryData.PeakMemoryUsage));
    Report += FString::Printf(TEXT("GC暂停时间: %.3f ms\n"), MemoryData.GCPauseTimeMs);

    return Report;
}

FString FIrProfiler::GenerateJsonReport() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));

    FString Json = TEXT("{\n");

    /* 方法性能数据 */
    Json += TEXT("  \"method_profiles\": [\n");
    int32_t MethodIndex = 0;
    for (const auto& Pair : MethodProfileMap)
    {
        const FIrMethodProfileData& Data = Pair.Value;
        Json += TEXT("    {\n");
        Json += FString::Printf(TEXT("      \"method_name\": \"%s\",\n"), *Data.MethodName);
        Json += FString::Printf(TEXT("      \"call_count\": %lld,\n"), static_cast<int64>(Data.CallCount));
        Json += FString::Printf(TEXT("      \"total_time_ms\": %.6f,\n"), Data.TotalTimeMs);
        Json += FString::Printf(TEXT("      \"min_time_ms\": %.6f,\n"), Data.MinTimeMs);
        Json += FString::Printf(TEXT("      \"max_time_ms\": %.6f,\n"), Data.MaxTimeMs);
        Json += FString::Printf(TEXT("      \"avg_time_ms\": %.6f,\n"), Data.AvgTimeMs);
        Json += FString::Printf(TEXT("      \"self_time_ms\": %.6f,\n"), Data.SelfTimeMs);
        Json += FString::Printf(TEXT("      \"last_call_time_ms\": %.6f\n"), Data.LastCallTimeMs);
        Json += TEXT("    }");
        if (MethodIndex < MethodProfileMap.Num() - 1)
        {
            Json += TEXT(",");
        }
        Json += TEXT("\n");
        ++MethodIndex;
    }
    Json += TEXT("  ],\n");

    /* 内存统计数据 */
    Json += TEXT("  \"memory_profile\": {\n");
    Json += FString::Printf(TEXT("    \"total_allocated_bytes\": %lld,\n"), static_cast<int64>(MemoryData.TotalAllocatedBytes));
    Json += FString::Printf(TEXT("    \"active_object_count\": %lld,\n"), static_cast<int64>(MemoryData.ActiveObjectCount));
    Json += FString::Printf(TEXT("    \"peak_memory_usage\": %lld,\n"), static_cast<int64>(MemoryData.PeakMemoryUsage));
    Json += FString::Printf(TEXT("    \"gc_pause_time_ms\": %.6f\n"), MemoryData.GCPauseTimeMs);
    Json += TEXT("  }\n");

    Json += TEXT("}\n");
    return Json;
}

void FIrProfiler::SetSampleRate(float Rate)
{
    FIrScopeLock Lock(ProfileLock);
    if (Rate < 0.0f)
    {
        SampleRate = 0.0f;
    }
    else if (Rate > 1.0f)
    {
        SampleRate = 1.0f;
    }
    else
    {
        SampleRate = Rate;
    }
}

void FIrProfiler::SetAutoFlushInterval(float Seconds)
{
    FIrScopeLock Lock(ProfileLock);
    AutoFlushInterval = Seconds;
}

void FIrProfiler::RecordAllocation(int32_t Size)
{
    if (!bEnabled)
    {
        return;
    }

    FIrScopeLock Lock(ProfileLock);
    MemoryData.TotalAllocatedBytes += Size;
    MemoryData.ActiveObjectCount += 1;
    CurrentAllocatedBytes += Size;

    /* 更新峰值内存 */
    if (CurrentAllocatedBytes > MemoryData.PeakMemoryUsage)
    {
        MemoryData.PeakMemoryUsage = CurrentAllocatedBytes;
    }
}

void FIrProfiler::RecordDeallocation(int32_t Size)
{
    if (!bEnabled)
    {
        return;
    }

    FIrScopeLock Lock(ProfileLock);
    CurrentAllocatedBytes -= Size;
    if (CurrentAllocatedBytes < 0)
    {
        CurrentAllocatedBytes = 0;
    }
    MemoryData.ActiveObjectCount -= 1;
    if (MemoryData.ActiveObjectCount < 0)
    {
        MemoryData.ActiveObjectCount = 0;
    }
}

void FIrProfiler::RecordGCPause(float DurationMs)
{
    if (!bEnabled)
    {
        return;
    }

    /* 同步通知 UE Profiler 桥接器，将 GC 暂停事件上报到 UE Trace 系统 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordGCEvent(DurationMs);
    }

    FIrScopeLock Lock(ProfileLock);
    MemoryData.GCPauseTimeMs += DurationMs;
}

FIrMemoryProfileData FIrProfiler::GetMemoryProfile() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ProfileLock));
    return MemoryData;
}

void FIrProfiler::SetUEProfilerBridge(FIrUEProfilerBridge* Bridge)
{
    FIrScopeLock Lock(ProfileLock);
    UEProfilerBridgePtr = Bridge;
}

// ==================== FIrPerformanceAnalyzer ====================

TArray<FIrBottleneckInfo> FIrPerformanceAnalyzer::AnalyzeBottlenecks(const TArray<FIrMethodProfileData>& ProfileData)
{
    TArray<FIrBottleneckInfo> Bottlenecks;

    /* 计算总耗时，用于相对评估 */
    double TotalTimeMs = 0.0;
    for (const FIrMethodProfileData& Data : ProfileData)
    {
        TotalTimeMs += Data.TotalTimeMs;
    }

    if (TotalTimeMs <= 0.0)
    {
        return Bottlenecks;
    }

    for (const FIrMethodProfileData& Data : ProfileData)
    {
        FIrBottleneckInfo Info;
        Info.MethodName = Data.MethodName;

        /* 计算耗时占比 */
        double TimePercent = (Data.TotalTimeMs / TotalTimeMs) * 100.0;

        /* 严重程度评估：基于耗时占比和调用频率 */
        int32_t Severity = 0;

        /* 耗时占比贡献 */
        if (TimePercent > 30.0)
        {
            Severity += 50;
            Info.Reason = FString::Printf(TEXT("耗时占比 %.1f%%，为主要耗时方法"), TimePercent);
        }
        else if (TimePercent > 10.0)
        {
            Severity += 30;
            Info.Reason = FString::Printf(TEXT("耗时占比 %.1f%%，为显著耗时方法"), TimePercent);
        }
        else if (TimePercent > 5.0)
        {
            Severity += 15;
            Info.Reason = FString::Printf(TEXT("耗时占比 %.1f%%"), TimePercent);
        }

        /* 调用频率贡献 */
        if (Data.CallCount > 10000)
        {
            Severity += 30;
            if (!Info.Reason.IsEmpty())
            {
                Info.Reason += TEXT("；");
            }
            Info.Reason += FString::Printf(TEXT("调用次数 %lld，频率极高"), static_cast<int64>(Data.CallCount));
        }
        else if (Data.CallCount > 1000)
        {
            Severity += 15;
            if (!Info.Reason.IsEmpty())
            {
                Info.Reason += TEXT("；");
            }
            Info.Reason += FString::Printf(TEXT("调用次数 %lld，频率较高"), static_cast<int64>(Data.CallCount));
        }

        /* 单次耗时贡献 */
        if (Data.AvgTimeMs > 10.0)
        {
            Severity += 20;
            if (!Info.Reason.IsEmpty())
            {
                Info.Reason += TEXT("；");
            }
            Info.Reason += FString::Printf(TEXT("平均耗时 %.3f ms，单次耗时过长"), Data.AvgTimeMs);
        }
        else if (Data.AvgTimeMs > 1.0)
        {
            Severity += 10;
        }

        /* 限制严重程度范围 */
        if (Severity > 100)
        {
            Severity = 100;
        }

        Info.Severity = Severity;

        /* 生成优化建议 */
        if (Severity >= 60)
        {
            Info.Suggestion = FString::Printf(TEXT("建议优化方法 %s：考虑减少调用次数、缓存计算结果或使用AOT编译"), *Data.MethodName);
        }
        else if (Severity >= 30)
        {
            Info.Suggestion = FString::Printf(TEXT("建议关注方法 %s：检查是否存在可优化的循环或重复计算"), *Data.MethodName);
        }
        else
        {
            Info.Suggestion = TEXT("");
        }

        /* 只记录有意义的瓶颈（严重程度 > 0） */
        if (Severity > 0)
        {
            Bottlenecks.Add(Info);
        }
    }

    /* 按严重程度降序排序 */
    Bottlenecks.Sort([](const FIrBottleneckInfo& A, const FIrBottleneckInfo& B)
    {
        return A.Severity > B.Severity;
    });

    return Bottlenecks;
}

TArray<FString> FIrPerformanceAnalyzer::GetSuggestions(const TArray<FIrMethodProfileData>& ProfileData)
{
    TArray<FString> Suggestions;

    /* 分析瓶颈并提取建议 */
    TArray<FIrBottleneckInfo> Bottlenecks = AnalyzeBottlenecks(ProfileData);

    if (Bottlenecks.Num() == 0)
    {
        Suggestions.Add(TEXT("未发现明显性能瓶颈，当前性能表现良好。"));
        return Suggestions;
    }

    /* 高严重度瓶颈建议 */
    int32_t HighSeverityCount = 0;
    for (const FIrBottleneckInfo& Info : Bottlenecks)
    {
        if (Info.Severity >= 60)
        {
            ++HighSeverityCount;
        }
    }

    if (HighSeverityCount > 0)
    {
        Suggestions.Add(FString::Printf(TEXT("发现 %d 个高严重度性能瓶颈，建议优先优化。"), HighSeverityCount));
    }

    /* 逐个瓶颈给出建议 */
    for (const FIrBottleneckInfo& Info : Bottlenecks)
    {
        if (Info.Severity >= 30 && !Info.Suggestion.IsEmpty())
        {
            Suggestions.Add(Info.Suggestion);
        }
    }

    /* 通用建议 */
    double TotalTimeMs = 0.0;
    int64_t TotalCalls = 0;
    for (const FIrMethodProfileData& Data : ProfileData)
    {
        TotalTimeMs += Data.TotalTimeMs;
        TotalCalls += Data.CallCount;
    }

    if (TotalCalls > 100000)
    {
        Suggestions.Add(TEXT("总体调用频率较高，建议检查是否存在不必要的重复调用，考虑引入缓存机制。"));
    }

    /* 检查是否存在自身耗时占比过高的方法 */
    for (const FIrMethodProfileData& Data : ProfileData)
    {
        if (Data.TotalTimeMs > 0.0)
        {
            double SelfPercent = (Data.SelfTimeMs / Data.TotalTimeMs) * 100.0;
            if (SelfPercent > 80.0 && Data.AvgTimeMs > 1.0)
            {
                Suggestions.Add(FString::Printf(
                    TEXT("方法 %s 自身耗时占比 %.1f%%，优化该方法本身可显著提升性能。"),
                    *Data.MethodName, SelfPercent));
            }
        }
    }

    return Suggestions;
}

TArray<FIrProfileDiffEntry> FIrPerformanceAnalyzer::CompareWithBaseline(
    const TArray<FIrMethodProfileData>& Baseline,
    const TArray<FIrMethodProfileData>& Current)
{
    TArray<FIrProfileDiffEntry> Diffs;

    /* 构建基线方法名映射 */
    TMap<FString, const FIrMethodProfileData*> BaselineMap;
    for (const FIrMethodProfileData& Data : Baseline)
    {
        BaselineMap.Add(Data.MethodName, &Data);
    }

    /* 构建当前方法名映射 */
    TMap<FString, const FIrMethodProfileData*> CurrentMap;
    for (const FIrMethodProfileData& Data : Current)
    {
        CurrentMap.Add(Data.MethodName, &Data);
    }

    /* 对比所有方法 */
    TSet<FString> AllMethodNames;
    for (const auto& Pair : BaselineMap)
    {
        AllMethodNames.Add(Pair.Key);
    }
    for (const auto& Pair : CurrentMap)
    {
        AllMethodNames.Add(Pair.Key);
    }

    for (const FString& MethodName : AllMethodNames)
    {
        FIrProfileDiffEntry Diff;
        Diff.MethodName = MethodName;

        const FIrMethodProfileData* BaselineData = BaselineMap.FindRef(MethodName);
        const FIrMethodProfileData* CurrentData = CurrentMap.FindRef(MethodName);

        /* 基线数据 */
        if (BaselineData)
        {
            Diff.BaselineCallCount = BaselineData->CallCount;
            Diff.BaselineAvgTimeMs = BaselineData->AvgTimeMs;
        }

        /* 当前数据 */
        if (CurrentData)
        {
            Diff.CompareCallCount = CurrentData->CallCount;
            Diff.CompareAvgTimeMs = CurrentData->AvgTimeMs;
        }

        /* 计算耗时变化百分比 */
        if (BaselineData && CurrentData && BaselineData->AvgTimeMs > 0.0)
        {
            Diff.TimeChangePercent = ((CurrentData->AvgTimeMs - BaselineData->AvgTimeMs) / BaselineData->AvgTimeMs) * 100.0;
        }
        else if (!BaselineData && CurrentData)
        {
            /* 新增方法 */
            Diff.TimeChangePercent = 100.0;
        }

        /* 计算调用次数变化百分比 */
        if (BaselineData && CurrentData && BaselineData->CallCount > 0)
        {
            Diff.CallCountChangePercent = ((static_cast<double>(CurrentData->CallCount) - static_cast<double>(BaselineData->CallCount))
                / static_cast<double>(BaselineData->CallCount)) * 100.0;
        }
        else if (!BaselineData && CurrentData)
        {
            Diff.CallCountChangePercent = 100.0;
        }

        Diffs.Add(Diff);
    }

    /* 按耗时变化幅度降序排序（变慢最多的排在前面） */
    Diffs.Sort([](const FIrProfileDiffEntry& A, const FIrProfileDiffEntry& B)
    {
        /* 绝对值大的排前面 */
        return FMath::Abs(A.TimeChangePercent) > FMath::Abs(B.TimeChangePercent);
    });

    return Diffs;
}
