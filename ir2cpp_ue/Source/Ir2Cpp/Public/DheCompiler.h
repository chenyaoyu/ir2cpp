#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "IncrCompiler.h"

class FIrpMethod;
class FIrpMethodDefinition;
class FIrpTypeDefinition;
class FIrpFieldDefinition;

/**
 * DHE 方法执行决策结果条目
 * 记录每个方法的执行模式决策和变更类型
 */
struct FDheMethodDecision
{
    int32_t MethodIndex;                // 方法定义索引
    EIrMethodExecMode ExecMode;        // 方法执行模式
    EIrMethodChangeType ChangeType;    // 方法变更类型
};

/**
 * DHE 编译管线配置
 * 控制 DHE 编译过程中的各种决策参数
 */
struct FDheCompilerConfig
{
    /** 是否强制所有变更方法走解释器模式（默认 false，由决策算法自动选择） */
    bool bForceInterpreterMode = false;
    /** 是否允许混合模式（AOT 入口 + 解释器执行体） */
    bool bAllowHybridMode = true;
    /** 方法体大小阈值（指令数），超过此阈值的新增方法建议走 AOT 模式 */
    int32_t AotMethodSizeThreshold = 100;
    /** 是否在补丁 DLL 中包含未变更方法的执行模式标记 */
    bool bIncludeUnchangedMethods = false;
};

/**
 * DHE（差分混合执行）编译管线
 * 管理 AOT 基线 DLL 和热更新补丁 DLL 的编译流程，
 * 决策哪些方法应该走 AOT 执行，哪些走解释器执行，
 * 生成方法执行模式标记和签名映射表
 */
class IR2CPP_API FIrDheCompiler
{
public:
    /** 构造函数 */
    FIrDheCompiler();
    /** 析构函数 */
    ~FIrDheCompiler();

    /**
     * 设置 AOT 基线 DLL 路径
     * @param DllPath 基线 DLL 文件路径
     */
    void SetBaselineDll(const FString& DllPath);

    /**
     * 设置 DHE 编译配置
     * @param Config 编译配置
     */
    void SetConfig(const FDheCompilerConfig& Config);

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
    bool Compile(
        const TArray<FIrpTypeDefinition>& CurrentTypes,
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        const TArray<FIrpFieldDefinition>& CurrentFieldDefs,
        const TArray<FIrpMethod>& CurrentMethods,
        const FString& OutputPath
    );

    /**
     * 决策方法的执行模式
     * 根据方法变更类型、方法体大小、虚方法等因素，
     * 决定方法应该走 AOT、解释器还是混合模式
     * @param ChangedMethodIndices 变更方法索引列表
     * @param CurrentMethods 当前所有 IR 方法
     * @param CurrentMethodDefs 当前所有方法定义
     * @param OutDecisions 输出方法执行决策列表
     */
    void DecideMethodExecModes(
        const TArray<int32_t>& ChangedMethodIndices,
        const TArray<FIrpMethod>& CurrentMethods,
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        TArray<FDheMethodDecision>& OutDecisions
    );

    /**
     * 生成方法执行模式标记数组
     * 为所有方法生成执行模式标记，用于运行时快速查找
     * @param MethodCount 方法总数
     * @param Decisions 方法执行决策列表
     * @param OutExecModes 输出方法执行模式数组（索引为方法索引，值为执行模式）
     */
    void GenerateMethodExecModeMarks(
        int32_t MethodCount,
        const TArray<FDheMethodDecision>& Decisions,
        TArray<EIrMethodExecMode>& OutExecModes
    );

    /**
     * 构建方法签名映射表
     * 为变更方法建立 AOT 侧与解释器侧的对应关系，
     * 用于运行时 AOT 与解释器之间的方法切换
     * @param CurrentMethodDefs 当前所有方法定义
     * @param Decisions 方法执行决策列表
     * @param OutMappings 输出方法签名映射表
     */
    void BuildMethodSignatureMappings(
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        const TArray<FDheMethodDecision>& Decisions,
        TArray<FIrpMethodSignatureMapping>& OutMappings
    );

    /**
     * 获取方法执行决策结果
     * @return 方法执行决策列表
     */
    const TArray<FDheMethodDecision>& GetMethodDecisions() const;

    /**
     * 获取方法签名映射表
     * @return 方法签名映射表
     */
    const TArray<FIrpMethodSignatureMapping>& GetMethodSignatureMappings() const;

    /**
     * 获取方法执行模式标记数组
     * @return 方法执行模式数组
     */
    const TArray<EIrMethodExecMode>& GetMethodExecModes() const;

    /**
     * 获取编译错误信息
     * @return 错误信息列表
     */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 判断方法是否为虚方法
     * @param MethodDef 方法定义
     * @return true 表示为虚方法
     */
    bool IsVirtualMethod(const FIrpMethodDefinition& MethodDef) const;

    /**
     * 判断方法是否适合 AOT 执行
     * 根据方法体大小、是否虚方法、是否构造函数等因素判断
     * @param Method IR 方法
     * @param MethodDef 方法定义
     * @return true 表示适合 AOT 执行
     */
    bool ShouldUseAot(const FIrpMethod& Method, const FIrpMethodDefinition& MethodDef) const;

    /** 增量编译器实例 */
    FIrIncrCompiler IncrCompiler;
    /** DHE 编译配置 */
    FDheCompilerConfig CompilerConfig;
    /** 方法执行决策结果 */
    TArray<FDheMethodDecision> MethodDecisions;
    /** 方法签名映射表 */
    TArray<FIrpMethodSignatureMapping> SignatureMappings;
    /** 方法执行模式标记数组 */
    TArray<EIrMethodExecMode> MethodExecModes;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
