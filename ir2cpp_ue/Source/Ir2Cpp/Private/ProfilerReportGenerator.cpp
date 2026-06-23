#include "ProfilerReportGenerator.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"

bool FIrProfilerReportGenerator::ParseProfilerJson(const FString& JsonStr, TArray<FIrReportMethodProfile>& OutMethods)
{
    OutMethods.Empty();

    /* 解析 JSON 字符串 */
    TSharedPtr<FJsonObject> RootObject;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
    if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
    {
        return false;
    }

    /* 读取 method_profiles 数组 */
    const TArray<TSharedPtr<FJsonValue>>* MethodProfilesArray = nullptr;
    if (!RootObject->TryGetArrayField(TEXT("method_profiles"), MethodProfilesArray))
    {
        return false;
    }

    for (const TSharedPtr<FJsonValue>& ProfileValue : *MethodProfilesArray)
    {
        const TSharedPtr<FJsonObject>* ProfileObj = nullptr;
        if (!ProfileValue->TryGetObject(ProfileObj) || !ProfileObj->IsValid())
        {
            continue;
        }

        FIrReportMethodProfile Profile;

        /* 读取方法名 */
        Profile.MethodName = (*ProfileObj)->GetStringField(TEXT("method_name"));

        /* 读取调用次数 */
        Profile.CallCount = static_cast<int64_t>((*ProfileObj)->GetNumberField(TEXT("call_count")));

        /* 读取耗时数据 */
        Profile.TotalTimeMs = (*ProfileObj)->GetNumberField(TEXT("total_time_ms"));
        Profile.MinTimeMs = (*ProfileObj)->GetNumberField(TEXT("min_time_ms"));
        Profile.MaxTimeMs = (*ProfileObj)->GetNumberField(TEXT("max_time_ms"));
        Profile.AvgTimeMs = (*ProfileObj)->GetNumberField(TEXT("avg_time_ms"));
        Profile.SelfTimeMs = (*ProfileObj)->GetNumberField(TEXT("self_time_ms"));
        Profile.LastCallTimeMs = (*ProfileObj)->GetNumberField(TEXT("last_call_time_ms"));

        OutMethods.Add(Profile);
    }

    return OutMethods.Num() > 0;
}

FString FIrProfilerReportGenerator::GenerateHtmlReport(const TArray<FIrReportMethodProfile>& Data)
{
    /* 按总耗时降序排序 */
    TArray<FIrReportMethodProfile> SortedData = Data;
    SortedData.Sort([](const FIrReportMethodProfile& A, const FIrReportMethodProfile& B)
    {
        return A.TotalTimeMs > B.TotalTimeMs;
    });

    /* 计算总耗时 */
    double TotalTimeMs = 0.0;
    for (const FIrReportMethodProfile& Profile : SortedData)
    {
        TotalTimeMs += Profile.TotalTimeMs;
    }

    FString Html;
    Html += TEXT("<!DOCTYPE html>\n");
    Html += TEXT("<html lang=\"zh-CN\">\n");
    Html += TEXT("<head>\n");
    Html += TEXT("  <meta charset=\"UTF-8\">\n");
    Html += TEXT("  <title>IR2CPP 性能分析报告</title>\n");
    Html += TEXT("  <style>\n");
    Html += TEXT("    body { font-family: 'Segoe UI', Arial, sans-serif; margin: 20px; background: #1a1a2e; color: #e0e0e0; }\n");
    Html += TEXT("    h1 { color: #00d4ff; border-bottom: 2px solid #00d4ff; padding-bottom: 10px; }\n");
    Html += TEXT("    h2 { color: #7b68ee; margin-top: 30px; }\n");
    Html += TEXT("    .summary { background: #16213e; padding: 15px; border-radius: 8px; margin: 15px 0; }\n");
    Html += TEXT("    .summary span { color: #00d4ff; font-weight: bold; }\n");
    Html += TEXT("    table { width: 100%; border-collapse: collapse; margin: 15px 0; }\n");
    Html += TEXT("    th { background: #0f3460; color: #00d4ff; padding: 12px 8px; text-align: left; font-size: 13px; }\n");
    Html += TEXT("    td { padding: 10px 8px; border-bottom: 1px solid #2a2a4a; font-size: 12px; }\n");
    Html += TEXT("    tr:hover { background: #1a1a3e; }\n");
    Html += TEXT("    .hot { color: #ff6b6b; font-weight: bold; }\n");
    Html += TEXT("    .warm { color: #ffa502; }\n");
    Html += TEXT("    .cool { color: #2ed573; }\n");
    Html += TEXT("    .bar { height: 8px; border-radius: 4px; transition: width 0.3s; }\n");
    Html += TEXT("    .bar-hot { background: linear-gradient(90deg, #ff6b6b, #ee5a24); }\n");
    Html += TEXT("    .bar-warm { background: linear-gradient(90deg, #ffa502, #ff7f50); }\n");
    Html += TEXT("    .bar-cool { background: linear-gradient(90deg, #2ed573, #7bed9f); }\n");
    Html += TEXT("  </style>\n");
    Html += TEXT("</head>\n");
    Html += TEXT("<body>\n");

    /* 标题 */
    Html += TEXT("  <h1>IR2CPP 性能分析报告</h1>\n");

    /* 概要信息 */
    Html += TEXT("  <div class=\"summary\">\n");
    Html += FString::Printf(TEXT("    <p>分析方法数: <span>%d</span></p>\n"), SortedData.Num());
    Html += FString::Printf(TEXT("    <p>总耗时: <span>%.3f ms</span></p>\n"), TotalTimeMs);
    Html += TEXT("  </div>\n");

    /* 性能数据表格 */
    Html += TEXT("  <h2>方法性能排名（按总耗时降序）</h2>\n");
    Html += TEXT("  <table>\n");
    Html += TEXT("    <thead>\n");
    Html += TEXT("      <tr>\n");
    Html += TEXT("        <th>排名</th>\n");
    Html += TEXT("        <th>方法名</th>\n");
    Html += TEXT("        <th>调用次数</th>\n");
    Html += TEXT("        <th>总耗时(ms)</th>\n");
    Html += TEXT("        <th>耗时占比</th>\n");
    Html += TEXT("        <th>平均(ms)</th>\n");
    Html += TEXT("        <th>最小(ms)</th>\n");
    Html += TEXT("        <th>最大(ms)</th>\n");
    Html += TEXT("        <th>自身(ms)</th>\n");
    Html += TEXT("        <th>最近(ms)</th>\n");
    Html += TEXT("      </tr>\n");
    Html += TEXT("    </thead>\n");
    Html += TEXT("    <tbody>\n");

    for (int32_t i = 0; i < SortedData.Num(); ++i)
    {
        const FIrReportMethodProfile& Profile = SortedData[i];
        double TimePercent = (TotalTimeMs > 0.0) ? (Profile.TotalTimeMs / TotalTimeMs * 100.0) : 0.0;

        /* 根据耗时占比设置样式 */
        FString RowClass;
        FString BarClass;
        if (TimePercent > 10.0)
        {
            RowClass = TEXT("hot");
            BarClass = TEXT("bar-hot");
        }
        else if (TimePercent > 3.0)
        {
            RowClass = TEXT("warm");
            BarClass = TEXT("bar-warm");
        }
        else
        {
            RowClass = TEXT("cool");
            BarClass = TEXT("bar-cool");
        }

        Html += TEXT("      <tr>\n");
        Html += FString::Printf(TEXT("        <td>%d</td>\n"), i + 1);
        Html += FString::Printf(TEXT("        <td class=\"%s\">%s</td>\n"), *RowClass, *Profile.MethodName);
        Html += FString::Printf(TEXT("        <td>%lld</td>\n"), static_cast<int64>(Profile.CallCount));
        Html += FString::Printf(TEXT("        <td class=\"%s\">%.3f</td>\n"), *RowClass, Profile.TotalTimeMs);
        Html += FString::Printf(TEXT("        <td><div class=\"bar %s\" style=\"width: %.1f%%\"></div> %.1f%%</td>\n"),
            *BarClass, TimePercent, TimePercent);
        Html += FString::Printf(TEXT("        <td>%.3f</td>\n"), Profile.AvgTimeMs);
        Html += FString::Printf(TEXT("        <td>%.3f</td>\n"), Profile.MinTimeMs);
        Html += FString::Printf(TEXT("        <td>%.3f</td>\n"), Profile.MaxTimeMs);
        Html += FString::Printf(TEXT("        <td>%.3f</td>\n"), Profile.SelfTimeMs);
        Html += FString::Printf(TEXT("        <td>%.3f</td>\n"), Profile.LastCallTimeMs);
        Html += TEXT("      </tr>\n");
    }

    Html += TEXT("    </tbody>\n");
    Html += TEXT("  </table>\n");

    Html += TEXT("</body>\n");
    Html += TEXT("</html>\n");

    return Html;
}

FString FIrProfilerReportGenerator::GenerateCsvReport(const TArray<FIrReportMethodProfile>& Data)
{
    /* 按总耗时降序排序 */
    TArray<FIrReportMethodProfile> SortedData = Data;
    SortedData.Sort([](const FIrReportMethodProfile& A, const FIrReportMethodProfile& B)
    {
        return A.TotalTimeMs > B.TotalTimeMs;
    });

    FString Csv;

    /* CSV 表头 */
    Csv += TEXT("Rank,MethodName,CallCount,TotalTimeMs,AvgTimeMs,MinTimeMs,MaxTimeMs,SelfTimeMs,LastCallTimeMs\n");

    /* CSV 数据行 */
    for (int32_t i = 0; i < SortedData.Num(); ++i)
    {
        const FIrReportMethodProfile& Profile = SortedData[i];
        Csv += FString::Printf(TEXT("%d,\"%s\",%lld,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n"),
            i + 1,
            *Profile.MethodName,
            static_cast<int64>(Profile.CallCount),
            Profile.TotalTimeMs,
            Profile.AvgTimeMs,
            Profile.MinTimeMs,
            Profile.MaxTimeMs,
            Profile.SelfTimeMs,
            Profile.LastCallTimeMs);
    }

    return Csv;
}

TArray<FIrReportDiffEntry> FIrProfilerReportGenerator::CompareReports(
    const TArray<FIrReportMethodProfile>& Before,
    const TArray<FIrReportMethodProfile>& After)
{
    TArray<FIrReportDiffEntry> Diffs;

    /* 构建基线方法名映射 */
    TMap<FString, const FIrReportMethodProfile*> BeforeMap;
    for (const FIrReportMethodProfile& Profile : Before)
    {
        BeforeMap.Add(Profile.MethodName, &Profile);
    }

    /* 构建当前方法名映射 */
    TMap<FString, const FIrReportMethodProfile*> AfterMap;
    for (const FIrReportMethodProfile& Profile : After)
    {
        AfterMap.Add(Profile.MethodName, &Profile);
    }

    /* 收集所有方法名 */
    TSet<FString> AllMethodNames;
    for (const auto& Pair : BeforeMap)
    {
        AllMethodNames.Add(Pair.Key);
    }
    for (const auto& Pair : AfterMap)
    {
        AllMethodNames.Add(Pair.Key);
    }

    /* 逐方法对比 */
    for (const FString& MethodName : AllMethodNames)
    {
        FIrReportDiffEntry Diff;
        Diff.MethodName = MethodName;

        const FIrReportMethodProfile* BeforeData = BeforeMap.FindRef(MethodName);
        const FIrReportMethodProfile* AfterData = AfterMap.FindRef(MethodName);

        /* 基线数据 */
        if (BeforeData)
        {
            Diff.BaselineCallCount = BeforeData->CallCount;
            Diff.BaselineAvgTimeMs = BeforeData->AvgTimeMs;
        }

        /* 当前数据 */
        if (AfterData)
        {
            Diff.CompareCallCount = AfterData->CallCount;
            Diff.CompareAvgTimeMs = AfterData->AvgTimeMs;
        }

        /* 计算耗时变化百分比 */
        if (BeforeData && AfterData && BeforeData->AvgTimeMs > 0.0)
        {
            Diff.TimeChangePercent = ((AfterData->AvgTimeMs - BeforeData->AvgTimeMs) / BeforeData->AvgTimeMs) * 100.0;
        }
        else if (!BeforeData && AfterData)
        {
            /* 新增方法 */
            Diff.TimeChangePercent = 100.0;
        }
        else if (BeforeData && !AfterData)
        {
            /* 已移除方法 */
            Diff.TimeChangePercent = -100.0;
        }

        /* 计算调用次数变化百分比 */
        if (BeforeData && AfterData && BeforeData->CallCount > 0)
        {
            Diff.CallCountChangePercent = ((static_cast<double>(AfterData->CallCount) - static_cast<double>(BeforeData->CallCount))
                / static_cast<double>(BeforeData->CallCount)) * 100.0;
        }
        else if (!BeforeData && AfterData)
        {
            Diff.CallCountChangePercent = 100.0;
        }
        else if (BeforeData && !AfterData)
        {
            Diff.CallCountChangePercent = -100.0;
        }

        Diffs.Add(Diff);
    }

    /* 按耗时变化幅度降序排序（变慢最多的排在前面） */
    Diffs.Sort([](const FIrReportDiffEntry& A, const FIrReportDiffEntry& B)
    {
        return FMath::Abs(A.TimeChangePercent) > FMath::Abs(B.TimeChangePercent);
    });

    return Diffs;
}
