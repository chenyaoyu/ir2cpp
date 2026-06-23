#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

/* 前向声明 UE Profiler 桥接器，避免头文件循环依赖 */
class FIrUEProfilerBridge;

/**
 * 方法性能统计数据
 * 记录单个方法的调用频率、耗时分布和自身耗时等信息
 */
struct FIrMethodProfileData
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
    /** 自身耗时（毫秒，不含子方法调用） */
    double SelfTimeMs;
    /** 最近一次调用耗时（毫秒） */
    double LastCallTimeMs;

    /** 默认构造 */
    FIrMethodProfileData()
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
 * 内存统计数据
 * 记录运行时内存分配、活跃对象和GC暂停等信息
 */
struct FIrMemoryProfileData
{
    /** 总分配字节数 */
    int64_t TotalAllocatedBytes;
    /** 活跃对象数 */
    int64_t ActiveObjectCount;
    /** 峰值内存使用（字节） */
    int64_t PeakMemoryUsage;
    /** GC暂停时间（毫秒） */
    double GCPauseTimeMs;

    /** 默认构造 */
    FIrMemoryProfileData()
        : TotalAllocatedBytes(0)
        , ActiveObjectCount(0)
        , PeakMemoryUsage(0)
        , GCPauseTimeMs(0.0)
    {
    }
};

/**
 * 性能瓶颈分析结果
 * 描述单个瓶颈的严重程度、位置和原因
 */
struct FIrBottleneckInfo
{
    /** 方法名 */
    FString MethodName;
    /** 瓶颈严重程度（0~100，越高越严重） */
    int32_t Severity;
    /** 瓶颈原因描述 */
    FString Reason;
    /** 建议的优化方向 */
    FString Suggestion;

    /** 默认构造 */
    FIrBottleneckInfo()
        : Severity(0)
    {
    }
};

/**
 * 性能对比差异条目
 * 描述同一方法在两个版本间的性能差异
 */
struct FIrProfileDiffEntry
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
    FIrProfileDiffEntry()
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
 * 方法调用栈帧（用于自身耗时计算）
 * 记录方法调用层级关系，用于扣除子方法耗时
 */
struct FIrProfileStackEntry
{
    /** 方法名 */
    FString MethodName;
    /** 调用开始时间（秒，高精度） */
    double StartTimeSeconds;
    /** 子方法累计耗时（毫秒） */
    double ChildTimeMs;

    /** 默认构造 */
    FIrProfileStackEntry()
        : StartTimeSeconds(0.0)
        , ChildTimeMs(0.0)
    {
    }
};

/**
 * IR 运行时性能分析器
 * 采集热更新代码的执行性能数据，帮助开发者定位性能瓶颈
 * 参考 HybridCLR 的 Profiler 集成设计
 */
class FIrProfiler
{
public:
    /** 构造 Profiler */
    FIrProfiler();
    /** 析构 Profiler */
    ~FIrProfiler();

    /** 启用性能分析 */
    void Enable();
    /** 禁用性能分析 */
    void Disable();
    /** 是否已启用性能分析 */
    bool IsEnabled() const;

    /**
     * 记录方法调用开始
     * @param MethodName 方法名
     */
    void BeginMethodCall(const FString& MethodName);

    /**
     * 记录方法调用结束
     * @param MethodName 方法名
     */
    void EndMethodCall(const FString& MethodName);

    /**
     * 获取方法性能数据
     * @param MethodName 方法名
     * @return 性能数据指针（不存在则返回 nullptr）
     */
    const FIrMethodProfileData* GetMethodProfile(const FString& MethodName) const;

    /**
     * 获取所有方法性能数据
     * @return 所有方法的性能数据数组
     */
    TArray<FIrMethodProfileData> GetAllMethodProfiles() const;

    /**
     * 获取热点方法排名
     * @param Count 返回的方法数量
     * @return 按总耗时降序排列的热点方法列表
     */
    TArray<FIrMethodProfileData> GetTopHotMethods(int32_t Count) const;

    /** 重置所有统计数据 */
    void Reset();

    /**
     * 生成性能分析报告（文本格式）
     * @return 文本格式的性能分析报告
     */
    FString GenerateReport() const;

    /**
     * 生成JSON格式报告
     * @return JSON格式的性能分析报告
     */
    FString GenerateJsonReport() const;

    /**
     * 设置采样率
     * @param Rate 采样率（0.0~1.0，1.0=全量采集）
     */
    void SetSampleRate(float Rate);

    /**
     * 设置自动刷新间隔
     * @param Seconds 自动刷新间隔（秒）
     */
    void SetAutoFlushInterval(float Seconds);

    /** 记录内存分配 */
    void RecordAllocation(int32_t Size);
    /** 记录内存释放 */
    void RecordDeallocation(int32_t Size);
    /**
     * 记录GC暂停
     * @param DurationMs GC暂停时长（毫秒）
     */
    void RecordGCPause(float DurationMs);
    /** 获取内存统计数据 */
    FIrMemoryProfileData GetMemoryProfile() const;

    /**
     * 设置 UE Profiler 桥接器
     * 将 ir2cpp 性能数据同步到 UE Trace/Profiler 系统
     * @param Bridge UE Profiler 桥接器指针（非拥有，调用方负责生命周期）
     */
    void SetUEProfilerBridge(FIrUEProfilerBridge* Bridge);

private:
    /**
     * 内部更新方法性能数据
     * @param MethodName 方法名
     * @param ElapsedMs 本次调用耗时（毫秒）
     */
    void UpdateMethodProfile(const FString& MethodName, double ElapsedMs);

    /** 是否已启用 */
    bool bEnabled;
    /** 采样率（0.0~1.0） */
    float SampleRate;
    /** 自动刷新间隔（秒） */
    float AutoFlushInterval;
    /** 方法性能数据映射 */
    TMap<FString, FIrMethodProfileData> MethodProfileMap;
    /** 方法调用栈（用于自身耗时计算） */
    TArray<FIrProfileStackEntry> CallStack;
    /** 内存统计数据 */
    FIrMemoryProfileData MemoryData;
    /** 当前活跃分配字节数（用于计算峰值） */
    int64_t CurrentAllocatedBytes;
    /** 采样计数器（用于采样率控制） */
    int32_t SampleCounter;
    /** 统计数据锁 */
    FCriticalSection ProfileLock;
    /** UE Profiler 桥接器指针（非拥有，由 HotUpdateManager 管理生命周期） */
    FIrUEProfilerBridge* UEProfilerBridgePtr;
};

/**
 * IR 性能分析器
 * 基于采集数据分析性能瓶颈并提供优化建议
 */
class FIrPerformanceAnalyzer
{
public:
    /**
     * 分析性能瓶颈
     * @param ProfileData 所有方法的性能数据
     * @return 瓶颈信息列表（按严重程度降序）
     */
    static TArray<FIrBottleneckInfo> AnalyzeBottlenecks(const TArray<FIrMethodProfileData>& ProfileData);

    /**
     * 获取优化建议
     * @param ProfileData 所有方法的性能数据
     * @return 优化建议列表
     */
    static TArray<FString> GetSuggestions(const TArray<FIrMethodProfileData>& ProfileData);

    /**
     * 与基线对比
     * @param Baseline 基线性能数据
     * @param Current 当前性能数据
     * @return 性能差异列表（按变化幅度降序）
     */
    static TArray<FIrProfileDiffEntry> CompareWithBaseline(
        const TArray<FIrMethodProfileData>& Baseline,
        const TArray<FIrMethodProfileData>& Current);
};
