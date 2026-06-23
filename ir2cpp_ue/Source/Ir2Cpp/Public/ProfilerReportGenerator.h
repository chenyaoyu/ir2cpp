#pragma once

#include "CoreMinimal.h"

/**
 * 方法性能统计数据（编译器端）
 * 与运行时端 FIrMethodProfileData 对应，用于编译器端报告生成
 */
struct FIrReportMethodProfile
{
    /** 方法名 */
    FString MethodName;
    /** 调用次数 */
    int64_t CallCount;
    /** 总耗时（毫秒） */
    double TotalTimeMs;
    /** 最小单次耗时（毫秒） */
    double MinTimeMs;
    /** 最大单次耗时（毫秒） */
    double MaxTimeMs;
    /** 平均耗时（毫秒） */
    double AvgTimeMs;
    /** 自身耗时（毫秒） */
    double SelfTimeMs;
    /** 最近一次调用耗时（毫秒） */
    double LastCallTimeMs;

    /** 默认构造 */
    FIrReportMethodProfile()
        : CallCount(0)
        , TotalTimeMs(0.0)
        , MinTimeMs(0.0)
        , MaxTimeMs(0.0)
        , AvgTimeMs(0.0)
        , SelfTimeMs(0.0)
        , LastCallTimeMs(0.0)
    {
    }
};

/**
 * 性能对比差异条目（编译器端）
 * 描述同一方法在两个版本间的性能差异
 */
struct FIrReportDiffEntry
{
    /** 方法名 */
    FString MethodName;
    /** 基线调用次数 */
    int64_t BaselineCallCount;
    /** 对比调用次数 */
    int64_t CompareCallCount;
    /** 基线平均耗时（毫秒） */
    double BaselineAvgTimeMs;
    /** 对比平均耗时（毫秒） */
    double CompareAvgTimeMs;
    /** 耗时变化百分比（正数=变慢，负数=变快） */
    double TimeChangePercent;
    /** 调用次数变化百分比 */
    double CallCountChangePercent;

    /** 默认构造 */
    FIrReportDiffEntry()
        : BaselineCallCount(0)
        , CompareCallCount(0)
        , BaselineAvgTimeMs(0.0)
        , CompareAvgTimeMs(0.0)
        , TimeChangePercent(0.0)
        , CallCountChangePercent(0.0)
    {
    }
};

/**
 * Profiler 报告生成器
 * 解析运行时导出的 JSON 报告，生成 HTML/CSV 可视化报告，
 * 并支持对比两个版本的性能差异
 */
class FIrProfilerReportGenerator
{
public:
    /**
     * 解析运行时导出的 JSON 报告
     * @param JsonStr JSON 格式的性能分析报告字符串
     * @param OutMethods 输出方法性能数据数组
     * @return 解析是否成功
     */
    static bool ParseProfilerJson(const FString& JsonStr, TArray<FIrReportMethodProfile>& OutMethods);

    /**
     * 生成 HTML 可视化报告
     * @param Data 方法性能数据数组
     * @return HTML 格式的可视化报告字符串
     */
    static FString GenerateHtmlReport(const TArray<FIrReportMethodProfile>& Data);

    /**
     * 生成 CSV 报告
     * @param Data 方法性能数据数组
     * @return CSV 格式的报告字符串
     */
    static FString GenerateCsvReport(const TArray<FIrReportMethodProfile>& Data);

    /**
     * 对比两个版本的性能差异
     * @param Before 变更前的方法性能数据
     * @param After 变更后的方法性能数据
     * @return 性能差异列表
     */
    static TArray<FIrReportDiffEntry> CompareReports(
        const TArray<FIrReportMethodProfile>& Before,
        const TArray<FIrReportMethodProfile>& After);
};
