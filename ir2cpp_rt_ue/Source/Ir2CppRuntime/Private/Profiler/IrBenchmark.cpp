#include "Profiler/IrBenchmark.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/PlatformTime.h"

/** 添加基准测试用例 */
void FIrBenchmarkSuite::AddBenchmark(TUniquePtr<IIrBenchmark> Benchmark)
{
    if (Benchmark)
    {
        Benchmarks.Add(MoveTemp(Benchmark));
    }
}

/** 构造测试运行器 */
FIrBenchmarkRunner::FIrBenchmarkRunner()
    : WarmupIterations(10)
{
}

/** 运行单个测试套件 */
FIrBenchmarkResult FIrBenchmarkRunner::RunSuite(FIrBenchmarkSuite& Suite, int32 Iterations)
{
    FIrBenchmarkResult Result;
    Result.SuiteName = Suite.GetName();
    Result.StartTimeUnix = FDateTime::Now().ToUnixTimestamp();

    /* 收集环境信息 */
    Result.EnvironmentInfo = FString::Printf(TEXT("Platform: %s, CPU: %s"),
        *FPlatformMisc::GetOSVersion(),
        *FPlatformMisc::GetCPUBrand());

    for (const TUniquePtr<IIrBenchmark>& Benchmark : Suite.GetBenchmarks())
    {
        if (!Benchmark)
        {
            continue;
        }

        int32 EffectiveIterations = Iterations > 0 ? Iterations : Benchmark->GetSuggestedIterations();
        FIrBenchmarkStats Stats = RunBenchmark(*Benchmark, EffectiveIterations);
        Result.Stats.Add(Stats);
    }

    Result.EndTimeUnix = FDateTime::Now().ToUnixTimestamp();
    return Result;
}

/** 运行单个测试用例 */
FIrBenchmarkStats FIrBenchmarkRunner::RunBenchmark(IIrBenchmark& Benchmark, int32 Iterations)
{
    FIrBenchmarkStats Stats;
    Stats.Name = Benchmark.GetName();
    Stats.Description = Benchmark.GetDescription();
    Stats.Iterations = Iterations;

    /* 初始化测试 */
    if (!Benchmark.SetUp())
    {
        UE_LOG(LogTemp, Error, TEXT("IrBenchmark: 测试初始化失败: %s "), *Stats.Name);
        return Stats;
    }

    /* 预热阶段：避免冷启动影响测量结果 */
    for (int32 i = 0; i < WarmupIterations; ++i)
    {
        Benchmark.Run();
    }

    /* 正式测量阶段 */
    double MinTime = MAX_dbl;
    double MaxTime = 0.0;
    double TotalTime = 0.0;
    int32 SuccessCount = 0;

    for (int32 i = 0; i < Iterations; ++i)
    {
        double StartTime = FPlatformTime::Seconds();
        bool bSuccess = Benchmark.Run();
        double Elapsed = FPlatformTime::Seconds() - StartTime;

        if (bSuccess)
        {
            ++SuccessCount;
            TotalTime += Elapsed;

            /* 转换为微秒 */
            double ElapsedUs = Elapsed * 1000000.0;
            if (ElapsedUs < MinTime)
            {
                MinTime = ElapsedUs;
            }
            if (ElapsedUs > MaxTime)
            {
                MaxTime = ElapsedUs;
            }
        }
    }

    /* 计算统计信息 */
    Stats.TotalTimeSeconds = TotalTime;
    if (SuccessCount > 0)
    {
        Stats.AvgTimeUs = (TotalTime * 1000000.0) / SuccessCount;
        Stats.MinTimeUs = MinTime;
        Stats.MaxTimeUs = MaxTime;
        if (TotalTime > 0.0)
        {
            Stats.OperationsPerSecond = SuccessCount / TotalTime;
        }
    }

    /* 清理测试 */
    Benchmark.TearDown();

    UE_LOG(LogTemp, Log, TEXT("IrBenchmark: %s - 迭代: %d, 平均: %.2f us, OPS: %.0f "),
        *Stats.Name, Stats.Iterations, Stats.AvgTimeUs, Stats.OperationsPerSecond);

    return Stats;
}

/** 生成文本格式报告 */
FString FIrBenchmarkReporter::GenerateTextReport(const FIrBenchmarkResult& Result)
{
    FString Report;
    Report += FString::Printf(TEXT("========================================\n"));
    Report += FString::Printf(TEXT("基准测试报告: %s\n"), *Result.SuiteName);
    Report += FString::Printf(TEXT("========================================\n"));
    Report += FString::Printf(TEXT("环境: %s\n"), *Result.EnvironmentInfo);
    Report += FString::Printf(TEXT("开始时间: %lld\n"), Result.StartTimeUnix);
    Report += FString::Printf(TEXT("结束时间: %lld\n"), Result.EndTimeUnix);
    Report += FString::Printf(TEXT("总耗时: %lld 秒\n"), Result.EndTimeUnix - Result.StartTimeUnix);
    Report += FString::Printf(TEXT("----------------------------------------\n"));
    Report += FString::Printf(TEXT("%-40s %10s %12s %12s %12s %15s\n"),
        TEXT("测试名称"), TEXT("迭代"), TEXT("平均(us)"), TEXT("最小(us)"), TEXT("最大(us)"), TEXT("OPS"));
    Report += FString::Printf(TEXT("----------------------------------------\n"));

    for (const FIrBenchmarkStats& Stats : Result.Stats)
    {
        Report += FString::Printf(TEXT("%-40s %10d %12.2f %12.2f %12.2f %15.0f\n"),
            *Stats.Name, Stats.Iterations, Stats.AvgTimeUs, Stats.MinTimeUs, Stats.MaxTimeUs, Stats.OperationsPerSecond);
    }

    Report += FString::Printf(TEXT("========================================\n"));
    return Report;
}

/** 生成 JSON 格式报告 */
FString FIrBenchmarkReporter::GenerateJsonReport(const FIrBenchmarkResult& Result)
{
    FString Report;
    Report += TEXT("{\n");
    Report += FString::Printf(TEXT("  \"suite_name\": \"%s\",\n"), *Result.SuiteName);
    Report += FString::Printf(TEXT("  \"environment\": \"%s\",\n"), *Result.EnvironmentInfo);
    Report += FString::Printf(TEXT("  \"start_time\": %lld,\n"), Result.StartTimeUnix);
    Report += FString::Printf(TEXT("  \"end_time\": %lld,\n"), Result.EndTimeUnix);
    Report += TEXT("  \"benchmarks\": [\n");

    for (int32 i = 0; i < Result.Stats.Num(); ++i)
    {
        const FIrBenchmarkStats& Stats = Result.Stats[i];
        Report += TEXT("    {\n");
        Report += FString::Printf(TEXT("      \"name\": \"%s\",\n"), *Stats.Name);
        Report += FString::Printf(TEXT("      \"description\": \"%s\",\n"), *Stats.Description);
        Report += FString::Printf(TEXT("      \"iterations\": %d,\n"), Stats.Iterations);
        Report += FString::Printf(TEXT("      \"avg_time_us\": %.4f,\n"), Stats.AvgTimeUs);
        Report += FString::Printf(TEXT("      \"min_time_us\": %.4f,\n"), Stats.MinTimeUs);
        Report += FString::Printf(TEXT("      \"max_time_us\": %.4f,\n"), Stats.MaxTimeUs);
        Report += FString::Printf(TEXT("      \"ops\": %.2f,\n"), Stats.OperationsPerSecond);
        Report += FString::Printf(TEXT("      \"allocated_bytes\": %lld\n"), Stats.AllocatedBytes);
        Report += TEXT("    }");
        if (i < Result.Stats.Num() - 1)
        {
            Report += TEXT(",");
        }
        Report += TEXT("\n");
    }

    Report += TEXT("  ]\n");
    Report += TEXT("}\n");
    return Report;
}

/** 生成 CSV 格式报告 */
FString FIrBenchmarkReporter::GenerateCsvReport(const FIrBenchmarkResult& Result)
{
    FString Report;
    Report += TEXT("SuiteName,TestName,Description,Iterations,AvgTimeUs,MinTimeUs,MaxTimeUs,OPS,AllocatedBytes\n");

    for (const FIrBenchmarkStats& Stats : Result.Stats)
    {
        Report += FString::Printf(TEXT("%s,%s,%s,%d,%.4f,%.4f,%.4f,%.2f,%lld\n"),
            *Result.SuiteName, *Stats.Name, *Stats.Description,
            Stats.Iterations, Stats.AvgTimeUs, Stats.MinTimeUs, Stats.MaxTimeUs,
            Stats.OperationsPerSecond, Stats.AllocatedBytes);
    }

    return Report;
}

/** 生成 Markdown 格式报告 */
FString FIrBenchmarkReporter::GenerateMarkdownReport(const FIrBenchmarkResult& Result)
{
    FString Report;
    Report += FString::Printf(TEXT("# 基准测试报告: %s\n\n"), *Result.SuiteName);
    Report += FString::Printf(TEXT("**环境**: %s\n\n"), *Result.EnvironmentInfo);
    Report += FString::Printf(TEXT("**时间**: %lld - %lld (%lld 秒)\n\n"),
        Result.StartTimeUnix, Result.EndTimeUnix, Result.EndTimeUnix - Result.StartTimeUnix);

    Report += TEXT("| 测试名称 | 迭代 | 平均(us) | 最小(us) | 最大(us) | OPS |\n");
    Report += TEXT("|----------|------|----------|----------|----------|-----|\n");

    for (const FIrBenchmarkStats& Stats : Result.Stats)
    {
        Report += FString::Printf(TEXT("| %s | %d | %.2f | %.2f | %.2f | %.0f |\n"),
            *Stats.Name, Stats.Iterations, Stats.AvgTimeUs, Stats.MinTimeUs, Stats.MaxTimeUs, Stats.OperationsPerSecond);
    }

    return Report;
}

/** 将报告保存到文件 */
bool FIrBenchmarkReporter::SaveToFile(const FString& Report, const FString& FilePath)
{
    return FFileHelper::SaveStringToFile(Report, *FilePath);
}

/** 获取全局单例 */
FIrBenchmarkFramework& FIrBenchmarkFramework::Get()
{
    static FIrBenchmarkFramework Instance;
    return Instance;
}

/** 注册测试套件 */
void FIrBenchmarkFramework::RegisterSuite(TUniquePtr<FIrBenchmarkSuite> Suite)
{
    if (Suite)
    {
        Suites.Add(MoveTemp(Suite));
    }
}

/** 运行所有已注册的测试套件 */
TArray<FIrBenchmarkResult> FIrBenchmarkFramework::RunAll(int32 Iterations)
{
    TArray<FIrBenchmarkResult> Results;
    for (const TUniquePtr<FIrBenchmarkSuite>& Suite : Suites)
    {
        if (Suite)
        {
            Results.Add(Runner.RunSuite(*Suite, Iterations));
        }
    }
    return Results;
}

/** 运行指定名称的测试套件 */
FIrBenchmarkResult FIrBenchmarkFramework::RunSuite(const FString& SuiteName, int32 Iterations)
{
    FIrBenchmarkResult EmptyResult;
    EmptyResult.SuiteName = SuiteName;

    for (const TUniquePtr<FIrBenchmarkSuite>& Suite : Suites)
    {
        if (Suite && Suite->GetName() == SuiteName)
        {
            return Runner.RunSuite(*Suite, Iterations);
        }
    }

    UE_LOG(LogTemp, Warning, TEXT("IrBenchmark: 未找到测试套件: %s "), *SuiteName);
    return EmptyResult;
}

/** 生成所有测试结果的综合报告 */
FString FIrBenchmarkFramework::GenerateReport(const TArray<FIrBenchmarkResult>& Results, const FString& Format)
{
    if (Results.Num() == 0)
    {
        return TEXT("无测试结果");
    }

    if (Results.Num() == 1)
    {
        if (Format == TEXT("json"))
        {
            return FIrBenchmarkReporter::GenerateJsonReport(Results[0]);
        }
        if (Format == TEXT("csv"))
        {
            return FIrBenchmarkReporter::GenerateCsvReport(Results[0]);
        }
        if (Format == TEXT("markdown"))
        {
            return FIrBenchmarkReporter::GenerateMarkdownReport(Results[0]);
        }
        return FIrBenchmarkReporter::GenerateTextReport(Results[0]);
    }

    /* 多个结果合并报告 */
    FString Report;
    for (const FIrBenchmarkResult& Result : Results)
    {
        if (Format == TEXT("json"))
        {
            Report += FIrBenchmarkReporter::GenerateJsonReport(Result);
            Report += TEXT("\n");
        }
        else if (Format == TEXT("csv"))
        {
            Report += FIrBenchmarkReporter::GenerateCsvReport(Result);
        }
        else if (Format == TEXT("markdown"))
        {
            Report += FIrBenchmarkReporter::GenerateMarkdownReport(Result);
            Report += TEXT("\n---\n\n");
        }
        else
        {
            Report += FIrBenchmarkReporter::GenerateTextReport(Result);
            Report += TEXT("\n");
        }
    }
    return Report;
}
