#include "DheCompiler.h"
#include "DllPackager.h"
#include "VersionSigner.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "IrOpcodes.h"
#include "IrStackType.h"

/**
 * 构造函数
 */
FIrDheCompiler::FIrDheCompiler()
{
}

/**
 * 析构函数
 */
FIrDheCompiler::~FIrDheCompiler()
{
}

/**
 * 设置 AOT 基线 DLL 路径
 * @param DllPath 基线 DLL 文件路径
 */
void FIrDheCompiler::SetBaselineDll(const FString& DllPath)
{
    IncrCompiler.SetBaselineDll(DllPath);
}

/**
 * 设置 DHE 编译配置
 * @param Config 编译配置
 */
void FIrDheCompiler::SetConfig(const FDheCompilerConfig& Config)
{
    CompilerConfig = Config;
}

/**
 * 执行 DHE 编译管线
 * 完整流程：检测变更 → 决策执行模式 → 生成补丁 DLL → 构建签名映射表
 * @param CurrentTypes 当前所有类型定义
 * @param CurrentMethodDefs 当前所有方法定义
 * @param CurrentFieldDefs 当前所有字段定义
 * @param CurrentMethods 当前所有 IR 方法
 * @param OutputPath 输出补丁 DLL 路径
 * @return true 表示编译成功
 */
bool FIrDheCompiler::Compile(
    const TArray<FIrpTypeDefinition>& CurrentTypes,
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    const TArray<FIrpFieldDefinition>& CurrentFieldDefs,
    const TArray<FIrpMethod>& CurrentMethods,
    const FString& OutputPath)
{
    Errors.Reset();
    MethodDecisions.Reset();
    SignatureMappings.Reset();
    MethodExecModes.Reset();

    /* ===== 步骤 1：检测方法变更 ===== */
    TArray<int32_t> ChangedMethodIndices;
    if (!IncrCompiler.DetectChanges(CurrentMethodDefs, ChangedMethodIndices))
    {
        Errors.Append(IncrCompiler.GetErrors());
        Errors.Add(TEXT("DHE 编译管线：检测方法变更失败"));
        return false;
    }

    /* ===== 步骤 2：检测类型变更 ===== */
    TArray<FIrpTypeChangeEntry> ChangedTypes;
    if (!IncrCompiler.DetectTypeChanges(CurrentTypes, ChangedTypes))
    {
        Errors.Append(IncrCompiler.GetErrors());
        Errors.Add(TEXT("DHE 编译管线：检测类型变更失败"));
        return false;
    }

    /* ===== 步骤 3：检测字段变更 ===== */
    TArray<FIrpFieldChangeEntry> ChangedFields;
    if (!IncrCompiler.DetectFieldChanges(CurrentFieldDefs, ChangedFields))
    {
        Errors.Append(IncrCompiler.GetErrors());
        Errors.Add(TEXT("DHE 编译管线：检测字段变更失败"));
        return false;
    }

    /* ===== 步骤 4：决策方法执行模式 ===== */
    DecideMethodExecModes(ChangedMethodIndices, CurrentMethods, CurrentMethodDefs, MethodDecisions);

    /* ===== 步骤 5：生成方法执行模式标记 ===== */
    GenerateMethodExecModeMarks(CurrentMethodDefs.Num(), MethodDecisions, MethodExecModes);

    /* ===== 步骤 6：构建方法签名映射表 ===== */
    BuildMethodSignatureMappings(CurrentMethodDefs, MethodDecisions, SignatureMappings);

    /* ===== 步骤 7：生成差分补丁 DLL ===== */
    if (!IncrCompiler.GenerateFullPatchDll(
        CurrentTypes,
        CurrentMethodDefs,
        CurrentFieldDefs,
        CurrentMethods,
        ChangedTypes,
        ChangedMethodIndices,
        ChangedFields,
        OutputPath))
    {
        Errors.Append(IncrCompiler.GetErrors());
        Errors.Add(TEXT("DHE 编译管线：生成差分补丁 DLL 失败"));
        return false;
    }

    return true;
}

/**
 * 决策方法的执行模式
 * 根据方法变更类型、方法体大小、虚方法等因素，
 * 决定方法应该走 AOT、解释器还是混合模式
 *
 * 决策规则：
 *   - 未变更方法：保持 AOT 模式
 *   - 新增方法：根据方法体大小和是否虚方法决定
 *     - 方法体较大且非虚方法：AOT 模式
 *     - 方法体较小或虚方法：解释器模式
 *   - 修改方法：根据是否影响签名决定
 *     - 仅方法体修改（签名不变）：混合模式（AOT 入口 + 解释器执行体）
 *     - 签名修改：解释器模式
 *   - 删除方法：标记为删除，不分配执行模式
 *   - 强制解释器模式配置时，所有变更方法走解释器
 *
 * @param ChangedMethodIndices 变更方法索引列表
 * @param CurrentMethods 当前所有 IR 方法
 * @param CurrentMethodDefs 当前所有方法定义
 * @param OutDecisions 输出方法执行决策列表
 */
void FIrDheCompiler::DecideMethodExecModes(
    const TArray<int32_t>& ChangedMethodIndices,
    const TArray<FIrpMethod>& CurrentMethods,
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    TArray<FDheMethodDecision>& OutDecisions)
{
    OutDecisions.Reset();

    /* 将变更方法索引转为集合便于快速查找 */
    TSet<int32_t> ChangedSet;
    for (int32_t i = 0; i < ChangedMethodIndices.Num(); ++i)
    {
        ChangedSet.Add(ChangedMethodIndices[i]);
    }

    /* 为所有方法生成执行决策 */
    for (int32_t i = 0; i < CurrentMethodDefs.Num(); ++i)
    {
        FDheMethodDecision Decision;
        Decision.MethodIndex = i;

        if (!ChangedSet.Contains(i))
        {
            /* 未变更方法：保持 AOT 模式 */
            Decision.ExecMode = EIrMethodExecMode::Aot;
            Decision.ChangeType = EIrMethodChangeType::None;

            /* 仅在配置要求时包含未变更方法 */
            if (CompilerConfig.bIncludeUnchangedMethods)
            {
                OutDecisions.Add(Decision);
            }
            continue;
        }

        /* 变更方法：判断是新增还是修改 */
        bool bIsNewMethod = (i >= CurrentMethods.Num());
        if (bIsNewMethod)
        {
            /* 方法定义存在但无 IR 方法体，可能是 AOT 方法签名变更 */
            Decision.ChangeType = EIrMethodChangeType::Modified;
            Decision.ExecMode = EIrMethodExecMode::Interpreter;
            OutDecisions.Add(Decision);
            continue;
        }

        /* 判断方法是否在基线中存在（索引小于基线方法数则为修改，否则为新增） */
        /* 这里简化处理：变更集合中的方法，如果索引在当前方法定义范围内即为修改或新增 */
        /* 通过检查方法定义的 IrCodeOffset 来判断：新增方法通常 IrCodeOffset == INDEX_NONE */
        const FIrpMethodDefinition& MethodDef = CurrentMethodDefs[i];
        const FIrpMethod& Method = CurrentMethods[i];

        if (MethodDef.IrCodeOffset == INDEX_NONE && MethodDef.MethodIndex == i)
        {
            /* 新增方法（之前无 IR 代码） */
            Decision.ChangeType = EIrMethodChangeType::Added;

            if (CompilerConfig.bForceInterpreterMode)
            {
                /* 强制解释器模式 */
                Decision.ExecMode = EIrMethodExecMode::Interpreter;
            }
            else if (ShouldUseAot(Method, MethodDef))
            {
                Decision.ExecMode = EIrMethodExecMode::Aot;
            }
            else
            {
                Decision.ExecMode = EIrMethodExecMode::Interpreter;
            }
        }
        else
        {
            /* 修改方法 */
            Decision.ChangeType = EIrMethodChangeType::Modified;

            if (CompilerConfig.bForceInterpreterMode)
            {
                /* 强制解释器模式 */
                Decision.ExecMode = EIrMethodExecMode::Interpreter;
            }
            else if (CompilerConfig.bAllowHybridMode && !IsVirtualMethod(MethodDef))
            {
                /* 非虚方法的修改可以走混合模式 */
                Decision.ExecMode = EIrMethodExecMode::Hybrid;
            }
            else
            {
                /* 虚方法修改走解释器模式 */
                Decision.ExecMode = EIrMethodExecMode::Interpreter;
            }
        }

        OutDecisions.Add(Decision);
    }

    /* 处理被删除的方法（基线中存在但当前不存在的方法） */
    /* 通过增量编译器的基线方法哈希表检测删除的方法 */
    /* 删除的方法索引会大于等于当前方法定义数量 */
    for (int32_t i = 0; i < ChangedMethodIndices.Num(); ++i)
    {
        int32_t MethodIdx = ChangedMethodIndices[i];
        if (MethodIdx >= CurrentMethodDefs.Num())
        {
            FDheMethodDecision Decision;
            Decision.MethodIndex = MethodIdx;
            Decision.ChangeType = EIrMethodChangeType::Deleted;
            Decision.ExecMode = EIrMethodExecMode::Interpreter;
            OutDecisions.Add(Decision);
        }
    }
}

/**
 * 生成方法执行模式标记数组
 * 为所有方法生成执行模式标记，用于运行时快速查找
 * @param MethodCount 方法总数
 * @param Decisions 方法执行决策列表
 * @param OutExecModes 输出方法执行模式数组（索引为方法索引，值为执行模式）
 */
void FIrDheCompiler::GenerateMethodExecModeMarks(
    int32_t MethodCount,
    const TArray<FDheMethodDecision>& Decisions,
    TArray<EIrMethodExecMode>& OutExecModes)
{
    OutExecModes.Reset();

    /* 初始化所有方法为 AOT 模式（默认） */
    OutExecModes.SetNum(MethodCount);
    for (int32_t i = 0; i < MethodCount; ++i)
    {
        OutExecModes[i] = EIrMethodExecMode::Aot;
    }

    /* 根据决策结果更新执行模式 */
    for (int32_t i = 0; i < Decisions.Num(); ++i)
    {
        int32_t MethodIdx = Decisions[i].MethodIndex;
        if (MethodIdx >= 0 && MethodIdx < OutExecModes.Num())
        {
            OutExecModes[MethodIdx] = Decisions[i].ExecMode;
        }
    }
}

/**
 * 构建方法签名映射表
 * 为变更方法建立 AOT 侧与解释器侧的对应关系，
 * 用于运行时 AOT 与解释器之间的方法切换
 *
 * 映射规则：
 *   - AOT 模式方法：AotMethodIndex = MethodIndex，InterpreterMethodIndex = -1
 *   - 解释器模式方法：AotMethodIndex = -1，InterpreterMethodIndex = MethodIndex
 *   - 混合模式方法：AotMethodIndex = MethodIndex，InterpreterMethodIndex = MethodIndex
 *   - 未变更方法：不生成映射条目（除非配置要求）
 *
 * @param CurrentMethodDefs 当前所有方法定义
 * @param Decisions 方法执行决策列表
 * @param OutMappings 输出方法签名映射表
 */
void FIrDheCompiler::BuildMethodSignatureMappings(
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    const TArray<FDheMethodDecision>& Decisions,
    TArray<FIrpMethodSignatureMapping>& OutMappings)
{
    OutMappings.Reset();

    FIrVersionSigner Signer;

    for (int32_t i = 0; i < Decisions.Num(); ++i)
    {
        const FDheMethodDecision& Decision = Decisions[i];
        FIrpMethodSignatureMapping Mapping;
        FMemory::Memzero(&Mapping, sizeof(Mapping));

        Mapping.MethodIndex = Decision.MethodIndex;
        Mapping.ExecMode = Decision.ExecMode;

        /* 根据执行模式设置 AOT 和解释器侧索引 */
        switch (Decision.ExecMode)
        {
        case EIrMethodExecMode::Aot:
            Mapping.AotMethodIndex = Decision.MethodIndex;
            Mapping.InterpreterMethodIndex = -1;
            break;
        case EIrMethodExecMode::Interpreter:
            Mapping.AotMethodIndex = -1;
            Mapping.InterpreterMethodIndex = Decision.MethodIndex;
            break;
        case EIrMethodExecMode::Hybrid:
            Mapping.AotMethodIndex = Decision.MethodIndex;
            Mapping.InterpreterMethodIndex = Decision.MethodIndex;
            break;
        default:
            Mapping.AotMethodIndex = -1;
            Mapping.InterpreterMethodIndex = -1;
            break;
        }

        /* 计算方法签名哈希 */
        if (Decision.MethodIndex >= 0 && Decision.MethodIndex < CurrentMethodDefs.Num())
        {
            Mapping.MethodSignatureHash = Signer.GenerateMethodSignature(CurrentMethodDefs[Decision.MethodIndex]);
        }
        else
        {
            /* 删除的方法使用零哈希 */
            Mapping.MethodSignatureHash = 0;
        }

        OutMappings.Add(Mapping);
    }
}

/**
 * 获取方法执行决策结果
 * @return 方法执行决策列表
 */
const TArray<FDheMethodDecision>& FIrDheCompiler::GetMethodDecisions() const
{
    return MethodDecisions;
}

/**
 * 获取方法签名映射表
 * @return 方法签名映射表
 */
const TArray<FIrpMethodSignatureMapping>& FIrDheCompiler::GetMethodSignatureMappings() const
{
    return SignatureMappings;
}

/**
 * 获取方法执行模式标记数组
 * @return 方法执行模式数组
 */
const TArray<EIrMethodExecMode>& FIrDheCompiler::GetMethodExecModes() const
{
    return MethodExecModes;
}

/**
 * 获取编译错误信息
 * @return 错误信息列表
 */
const TArray<FString>& FIrDheCompiler::GetErrors() const
{
    return Errors;
}

/**
 * 判断方法是否为虚方法
 * 通过方法定义的 Slot 字段和 Flags 判断
 * @param MethodDef 方法定义
 * @return true 表示为虚方法
 */
bool FIrDheCompiler::IsVirtualMethod(const FIrpMethodDefinition& MethodDef) const
{
    /* Slot >= 0 表示在虚表中有槽位，即为虚方法 */
    if (MethodDef.Slot >= 0)
    {
        return true;
    }
    /* 方法标志中标记为虚方法 */
    if (MethodDef.bIsVirtual)
    {
        return true;
    }
    return false;
}

/**
 * 判断方法是否适合 AOT 执行
 * 根据方法体大小、是否虚方法、是否构造函数等因素判断
 *
 * 判断规则：
 *   - 构造函数不适合 AOT（需要解释器执行以支持热更新对象创建）
 *   - 虚方法不适合 AOT（需要运行时动态分派）
 *   - 方法体指令数超过阈值时适合 AOT（性能优化）
 *   - 其他情况走解释器
 *
 * @param Method IR 方法
 * @param MethodDef 方法定义
 * @return true 表示适合 AOT 执行
 */
bool FIrDheCompiler::ShouldUseAot(const FIrpMethod& Method, const FIrpMethodDefinition& MethodDef) const
{
    /* 构造函数不适合 AOT */
    if (MethodDef.bIsCtor)
    {
        return false;
    }

    /* 虚方法不适合 AOT（需要运行时动态分派） */
    if (IsVirtualMethod(MethodDef))
    {
        return false;
    }

    /* 方法体指令数超过阈值时适合 AOT */
    if (Method.Instructions.Num() >= CompilerConfig.AotMethodSizeThreshold)
    {
        return true;
    }

    /* 默认走解释器 */
    return false;
}
