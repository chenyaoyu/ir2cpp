#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"

/**
 * 基准测试统计信息
 * 记录单个基准测试的运行数据
 */
struct FIrBenchmarkStats
{
    /** 测试名称 */
    FString Name;
    /** 测试描述 */
    FString Description;
    /** 测试运行次数 */
    int32 Iterations;
    /** 总耗时（秒） */
    double TotalTimeSeconds;
    /** 平均单次耗时（微秒） */
    double AvgTimeUs;
    /** 最小单次耗时（微秒） */
    double MinTimeUs;
    /** 最大单次耗时（微秒） */
    double MaxTimeUs;
    /** 每秒操作次数（OPS） */
    double OperationsPerSecond;
    /** 内存分配量（字节） */
    int64 AllocatedBytes;

    /** 默认构造 */
    FIrBenchmarkStats()
        : Iterations(0)
        , TotalTimeSeconds(0.0)
        , AvgTimeUs(0.0)
        , MinTimeUs(0.0)
        , MaxTimeUs(0.0)
        , OperationsPerSecond(0.0)
        , AllocatedBytes(0)
    {
    }
};

/**
 * 基准测试结果
 * 记录一组基准测试的运行结果
 */
struct FIrBenchmarkResult
{
    /** 测试套件名称 */
    FString SuiteName;
    /** 所有测试的统计信息 */
    TArray<FIrBenchmarkStats> Stats;
    /** 测试开始时间（Unix 时间戳） */
    int64 StartTimeUnix;
    /** 测试结束时间（Unix 时间戳） */
    int64 EndTimeUnix;
    /** 测试运行环境信息 */
    FString EnvironmentInfo;

    /** 默认构造 */
    FIrBenchmarkResult()
        : StartTimeUnix(0)
        , EndTimeUnix(0)
    {
    }
};

/**
 * 基准测试接口
 * 所有基准测试用例需实现此接口
 */
class IIrBenchmark
{
public:
    /** 虚析构 */
    virtual ~IIrBenchmark() = default;

    /** 获取测试名称 */
    virtual FString GetName() const = 0;

    /** 获取测试描述 */
    virtual FString GetDescription() const = 0;

    /**
     * 测试初始化（在迭代前调用一次）
     * @return 初始化是否成功
     */
    virtual bool SetUp() { return true; }

    /**
     * 执行单次测试迭代
     * @return 执行是否成功
     */
    virtual bool Run() = 0;

    /**
     * 测试清理（在所有迭代完成后调用一次）
     */
    virtual void TearDown() {}

    /**
     * 获取建议的迭代次数
     * @return 建议的迭代次数
     */
    virtual int32 GetSuggestedIterations() const { return 1000; }
};

/**
 * 基准测试套件
 * 管理一组相关的基准测试用例
 */
class FIrBenchmarkSuite
{
public:
    /** 构造测试套件 */
    FIrBenchmarkSuite() = default;

    /**
     * 带名称构造
     * @param InName 套件名称
     */
    explicit FIrBenchmarkSuite(const FString& InName)
        : Name(InName)
    {
    }

    /**
     * 添加基准测试用例
     * @param Benchmark 测试用例指针（套件接管所有权）
     */
    void AddBenchmark(TUniquePtr<IIrBenchmark> Benchmark);

    /** 获取套件名称 */
    const FString& GetName() const { return Name; }

    /**
     * 设置套件名称
     * @param InName 套件名称
     */
    void SetName(const FString& InName) { Name = InName; }

    /** 获取所有测试用例 */
    const TArray<TUniquePtr<IIrBenchmark>>& GetBenchmarks() const { return Benchmarks; }

    /** 清空所有测试用例 */
    void Clear() { Benchmarks.Empty(); }

private:
    /** 套件名称 */
    FString Name;
    /** 测试用例列表 */
    TArray<TUniquePtr<IIrBenchmark>> Benchmarks;
};

/**
 * 基准测试运行器
 * 负责执行基准测试套件并收集结果
 */
class FIrBenchmarkRunner
{
public:
    /** 构造测试运行器 */
    FIrBenchmarkRunner();

    /**
     * 运行单个测试套件
     * @param Suite 测试套件
     * @param Iterations 每个测试的迭代次数（0 表示使用测试建议值）
     * @return 测试结果
     */
    FIrBenchmarkResult RunSuite(FIrBenchmarkSuite& Suite, int32 Iterations = 0);

    /**
     * 运行单个测试用例
     * @param Benchmark 测试用例
     * @param Iterations 迭代次数（0 表示使用测试建议值）
     * @return 测试统计信息
     */
    FIrBenchmarkStats RunBenchmark(IIrBenchmark& Benchmark, int32 Iterations = 0);

    /**
     * 设置预热迭代次数（正式测量前先运行的迭代，避免冷启动影响）
     * @param Count 预热迭代次数
     */
    void SetWarmupIterations(int32 Count) { WarmupIterations = Count; }

    /** 获取预热迭代次数 */
    int32 GetWarmupIterations() const { return WarmupIterations; }

private:
    /** 预热迭代次数 */
    int32 WarmupIterations;
};

/**
 * 基准测试报告生成器
 * 将测试结果格式化为可读的报告
 */
class FIrBenchmarkReporter
{
public:
    /**
     * 生成文本格式报告
     * @param Result 测试结果
     * @return 文本格式报告
     */
    static FString GenerateTextReport(const FIrBenchmarkResult& Result);

    /**
     * 生成 JSON 格式报告
     * @param Result 测试结果
     * @return JSON 格式报告
     */
    static FString GenerateJsonReport(const FIrBenchmarkResult& Result);

    /**
     * 生成 CSV 格式报告（便于导入电子表格分析）
     * @param Result 测试结果
     * @return CSV 格式报告
     */
    static FString GenerateCsvReport(const FIrBenchmarkResult& Result);

    /**
     * 生成 Markdown 格式报告
     * @param Result 测试结果
     * @return Markdown 格式报告
     */
    static FString GenerateMarkdownReport(const FIrBenchmarkResult& Result);

    /**
     * 将报告保存到文件
     * @param Report 报告内容
     * @param FilePath 文件路径
     * @return 保存是否成功
     */
    static bool SaveToFile(const FString& Report, const FString& FilePath);
};

/**
 * 基准测试框架
 * 提供基准测试的注册、运行和报告生成功能
 */
class FIrBenchmarkFramework
{
public:
    /** 获取全局单例 */
    static FIrBenchmarkFramework& Get();

    /**
     * 注册测试套件
     * @param Suite 测试套件指针（框架接管所有权）
     */
    void RegisterSuite(TUniquePtr<FIrBenchmarkSuite> Suite);

    /**
     * 运行所有已注册的测试套件
     * @param Iterations 每个测试的迭代次数（0 表示使用测试建议值）
     * @return 所有测试结果
     */
    TArray<FIrBenchmarkResult> RunAll(int32 Iterations = 0);

    /**
     * 运行指定名称的测试套件
     * @param SuiteName 套件名称
     * @param Iterations 每个测试的迭代次数（0 表示使用测试建议值）
     * @return 测试结果（套件不存在时 Stats 为空）
     */
    FIrBenchmarkResult RunSuite(const FString& SuiteName, int32 Iterations = 0);

    /**
     * 生成所有测试结果的综合报告
     * @param Results 测试结果列表
     * @param Format 报告格式（text/json/csv/markdown）
     * @return 报告内容
     */
    FString GenerateReport(const TArray<FIrBenchmarkResult>& Results, const FString& Format = TEXT("text"));

    /**
     * 设置预热迭代次数
     * @param Count 预热迭代次数
     */
    void SetWarmupIterations(int32 Count) { Runner.SetWarmupIterations(Count); }

    /** 清空所有已注册的测试套件 */
    void ClearSuites() { Suites.Empty(); }

    /** 获取已注册的测试套件数量 */
    int32 GetSuiteCount() const { return Suites.Num(); }

private:
    /** 构造函数（私有，单例模式） */
    FIrBenchmarkFramework() = default;

    /** 已注册的测试套件列表 */
    TArray<TUniquePtr<FIrBenchmarkSuite>> Suites;
    /** 测试运行器 */
    FIrBenchmarkRunner Runner;
};
