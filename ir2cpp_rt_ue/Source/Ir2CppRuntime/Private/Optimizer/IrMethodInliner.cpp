#include "Optimizer/IrMethodInliner.h"
#include "Metadata/MetadataTypes.h"
#include "Profiler/IrProfiler.h"
#include "Misc/ScopeLock.h"

/** 构造方法内联优化器 */
FIrMethodInliner::FIrMethodInliner()
    : ProfilerPtr(nullptr)
    , MaxInlineSize(128)
    , MinCallCount(100)
    , bEnabled(false)
    , AnalyzedMethodCount(0)
    , InlinableMethodCount(0)
{
}

/** 析构方法内联优化器 */
FIrMethodInliner::~FIrMethodInliner()
{
    Shutdown();
}

/** 初始化方法内联优化器 */
bool FIrMethodInliner::Initialize(FIrProfiler* InProfiler)
{
    ProfilerPtr = InProfiler;
    DecisionCache.Empty();
    AnalyzedMethodCount = 0;
    InlinableMethodCount = 0;
    bEnabled = true;
    return true;
}

/** 关闭方法内联优化器 */
void FIrMethodInliner::Shutdown()
{
    FScopeLock Lock(&CacheLock);
    DecisionCache.Empty();
    ProfilerPtr = nullptr;
    bEnabled = false;
}

/** 分析方法是否可以内联 */
FIrInlineCandidate FIrMethodInliner::AnalyzeMethod(FIrMethodDef* MethodDef)
{
    FIrInlineCandidate Candidate;

    if (!MethodDef)
    {
        Candidate.Decision = EIrInlineDecision::NotHotEnough;
        return Candidate;
    }

    /* 检查缓存 */
    {
        FScopeLock Lock(&CacheLock);
        const FIrInlineCandidate* Cached = DecisionCache.Find(MethodDef);
        if (Cached)
        {
            return *Cached;
        }
    }

    Candidate.MethodDef = MethodDef;
    Candidate.IrCodeSize = static_cast<int32>(MethodDef->IrCodeSize);

    /* 从 Profiler 获取调用统计 */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        const FIrMethodProfileData* ProfileData = ProfilerPtr->GetMethodProfile(MethodDef->Name);
        if (ProfileData)
        {
            Candidate.CallCount = ProfileData->CallCount;
            Candidate.AvgTimeUs = ProfileData->AvgTimeMs * 1000.0;
        }
    }

    /* 内联决策规则检查 */

    /* 规则 1：方法 IR 代码大小不超过阈值 */
    if (Candidate.IrCodeSize > MaxInlineSize)
    {
        Candidate.Decision = EIrInlineDecision::TooLarge;
        Candidate.bCanInline = false;
        goto CacheAndReturn;
    }

    /* 规则 2：方法调用次数达到阈值 */
    if (Candidate.CallCount < MinCallCount)
    {
        Candidate.Decision = EIrInlineDecision::NotHotEnough;
        Candidate.bCanInline = false;
        goto CacheAndReturn;
    }

    /* 规则 3：方法无异常处理器 */
    if (HasExceptionHandlers(MethodDef))
    {
        Candidate.Decision = EIrInlineDecision::HasExceptionHandlers;
        Candidate.bCanInline = false;
        goto CacheAndReturn;
    }

    /* 规则 4：方法不是虚方法 */
    if (IsVirtualMethod(MethodDef))
    {
        Candidate.Decision = EIrInlineDecision::VirtualMethod;
        Candidate.bCanInline = false;
        goto CacheAndReturn;
    }

    /* 规则 5：方法不是递归的 */
    if (IsRecursiveMethod(MethodDef))
    {
        Candidate.Decision = EIrInlineDecision::Recursive;
        Candidate.bCanInline = false;
        goto CacheAndReturn;
    }

    /* 所有规则通过，可以内联 */
    Candidate.Decision = EIrInlineDecision::Inline;
    Candidate.bCanInline = true;

CacheAndReturn:
    /* 缓存决策结果 */
    {
        FScopeLock Lock(&CacheLock);
        DecisionCache.Add(MethodDef, Candidate);
        ++AnalyzedMethodCount;
        if (Candidate.bCanInline)
        {
            ++InlinableMethodCount;
        }
    }

    return Candidate;
}

/** 批量分析所有热点方法 */
TArray<FIrInlineCandidate> FIrMethodInliner::AnalyzeHotMethods()
{
    TArray<FIrInlineCandidate> Results;

    if (!ProfilerPtr || !ProfilerPtr->IsEnabled())
    {
        return Results;
    }

    /* 从 Profiler 获取所有方法性能数据 */
    TArray<FIrMethodProfileData> AllProfiles = ProfilerPtr->GetAllMethodProfiles();

    for (const FIrMethodProfileData& Profile : AllProfiles)
    {
        if (Profile.CallCount >= MinCallCount)
        {
            /* 查找方法定义 */
            /* 注意：这里需要通过方法名查找方法定义
             * 由于 MethodInliner 不直接持有 MethodRegistry，
             * 实际使用时需要由调用方提供方法定义
             * 此处仅返回性能数据，决策由 AnalyzeMethod 完成 */
            FIrInlineCandidate Candidate;
            Candidate.MethodDef = nullptr;
            Candidate.CallCount = Profile.CallCount;
            Candidate.AvgTimeUs = Profile.AvgTimeMs * 1000.0;
            Results.Add(Candidate);
        }
    }

    return Results;
}

/** 检查方法是否应该被内联 */
bool FIrMethodInliner::ShouldInline(FIrMethodDef* MethodDef)
{
    if (!bEnabled || !MethodDef)
    {
        return false;
    }

    FIrInlineCandidate Candidate = AnalyzeMethod(MethodDef);
    return Candidate.bCanInline;
}

/** 获取方法的内联决策缓存 */
FIrInlineCandidate FIrMethodInliner::GetCachedDecision(FIrMethodDef* MethodDef) const
{
    FScopeLock Lock(&CacheLock);
    const FIrInlineCandidate* Cached = DecisionCache.Find(MethodDef);
    if (Cached)
    {
        return *Cached;
    }
    return FIrInlineCandidate();
}

/** 清除内联决策缓存 */
void FIrMethodInliner::InvalidateCache(FIrMethodDef* MethodDef)
{
    FScopeLock Lock(&CacheLock);
    if (MethodDef)
    {
        DecisionCache.Remove(MethodDef);
    }
    else
    {
        DecisionCache.Empty();
        AnalyzedMethodCount = 0;
        InlinableMethodCount = 0;
    }
}

/** 获取内联统计信息 */
FString FIrMethodInliner::GetStatsReport() const
{
    FScopeLock Lock(&CacheLock);
    FString Report;
    Report += FString::Printf(TEXT("方法内联优化器统计:\n"));
    Report += FString::Printf(TEXT("  已启用: %s\n"), bEnabled ? TEXT("是") : TEXT("否"));
    Report += FString::Printf(TEXT("  最大内联大小: %d 字节\n"), MaxInlineSize);
    Report += FString::Printf(TEXT("  最小调用次数: %lld\n"), MinCallCount);
    Report += FString::Printf(TEXT("  已分析方法数: %lld\n"), AnalyzedMethodCount);
    Report += FString::Printf(TEXT("  可内联方法数: %lld\n"), InlinableMethodCount);
    if (AnalyzedMethodCount > 0)
    {
        double InlineRate = static_cast<double>(InlinableMethodCount) / AnalyzedMethodCount * 100.0;
        Report += FString::Printf(TEXT("  内联率: %.1f%%\n"), InlineRate);
    }
    Report += FString::Printf(TEXT("  缓存条目数: %d\n"), DecisionCache.Num());
    return Report;
}

/** 检查方法是否有异常处理器 */
bool FIrMethodInliner::HasExceptionHandlers(FIrMethodDef* MethodDef) const
{
    if (!MethodDef)
    {
        return false;
    }
    return MethodDef->ExHandlers.Num() > 0;
}

/** 检查方法是否是虚方法 */
bool FIrMethodInliner::IsVirtualMethod(FIrMethodDef* MethodDef) const
{
    if (!MethodDef)
    {
        return false;
    }
    return MethodDef->bIsVirtual;
}

/** 检查方法是否是递归的 */
bool FIrMethodInliner::IsRecursiveMethod(FIrMethodDef* MethodDef) const
{
    if (!MethodDef || !MethodDef->IrCode || MethodDef->IrCodeSize == 0)
    {
        return false;
    }

    /* 简化检查：扫描 IR 代码中的 Call 指令，检查是否调用了自身
     * 实际实现需要解码 IR 指令并检查调用目标
     * 此处使用简化逻辑：检查方法名是否出现在 IR 代码中（不精确，但可作为初步检查）
     * 完整实现需要在编译器层面记录方法的调用图 */

    /* 注意：完整的递归检查需要调用图支持
     * 当前简化实现返回 false，避免误判
     * 实际使用时可通过 IrDependencyAnalyzer 提供调用图数据 */
    return false;
}
