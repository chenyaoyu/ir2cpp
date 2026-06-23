#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "IrGenericReplacer.h"
#include "IrMetadata.h"
#include "IrMethod.h"

class FIrSerializer;

/**
 * 泛型实例化信息（编译器端）
 * 记录一个泛型方法在 AOT 编译时的具体实例化
 */
struct FIrGenericInstantiationInfo
{
    /** 泛型方法定义索引 */
    int32_t GenericMethodDefIndex;
    /** 泛型参数类型索引列表 */
    TArray<int32_t> GenericArgTypeIndices;
    /** 实例化后的方法定义索引 */
    int32_t InstantiatedMethodDefIndex;
    /** 实例化方法的 IR 代码偏移 */
    int32_t IrCodeOffset;
    /** 实例化方法的 IR 代码大小 */
    int32_t IrCodeSize;
};

/**
 * 泛型方法变更检测结果
 * 记录一个泛型方法定义的变更状态
 */
struct FIrGenericMethodChangeInfo
{
    /** 泛型方法定义索引 */
    int32_t GenericMethodDefIndex;
    /** 变更类型 */
    EIrGenericMethodChangeType ChangeType;
    /** 该泛型方法的所有实例化信息 */
    TArray<FIrGenericInstantiationInfo> Instantiations;
};

/**
 * 泛型热更新编译器
 * 负责收集泛型实例化信息、检测泛型方法变更、
 * 生成泛型补丁和序列化泛型信息
 * 参考 HybridCLR GenericMethod2 编译流程
 */
class IR2CPP_API FIrGenericHotUpdateCompiler
{
public:
    /** 构造函数 */
    FIrGenericHotUpdateCompiler();
    /** 析构函数 */
    ~FIrGenericHotUpdateCompiler();

    /**
     * 设置基线泛型实例化信息
     * 从 AOT 代码中收集所有已实例化的泛型方法
     * @param BaselineInstantiations 基线泛型实例化信息列表
     */
    void SetBaselineInstantiations(const TArray<FIrGenericInstantiationInfo>& BaselineInstantiations);

    /**
     * 收集泛型实例化信息
     * 从当前类型定义和方法定义中收集所有泛型方法的实例化信息
     * @param TypeDefs 当前所有类型定义
     * @param MethodDefs 当前所有方法定义
     * @param OutInstantiations 输出泛型实例化信息列表
     * @return 收集到的泛型实例化数量
     */
    int32_t CollectGenericInstantiations(
        const TArray<FIrpTypeDefinition>& TypeDefs,
        const TArray<FIrpMethodDefinition>& MethodDefs,
        TArray<FIrGenericInstantiationInfo>& OutInstantiations);

    /**
     * 检测泛型方法变更
     * 对比基线和当前泛型方法定义，检测哪些泛型方法发生了变更
     * @param BaselineMethodDefs 基线方法定义列表
     * @param CurrentMethodDefs 当前方法定义列表
     * @param CurrentMethods 当前 IR 方法列表
     * @param BaselineMethods 基线 IR 方法列表
     * @param OutChanges 输出泛型方法变更信息列表
     * @return 发生变更的泛型方法数量
     */
    int32_t DetectGenericMethodChanges(
        const TArray<FIrpMethodDefinition>& BaselineMethodDefs,
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        const TArray<FIrpMethod>& CurrentMethods,
        const TArray<FIrpMethod>& BaselineMethods,
        TArray<FIrGenericMethodChangeInfo>& OutChanges);

    /**
     * 生成泛型补丁
     * 为变更的泛型方法生成所有实例化版本的 IR 代码
     * @param Changes 泛型方法变更信息
     * @param CurrentMethodDefs 当前方法定义列表
     * @param CurrentMethods 当前 IR 方法列表
     * @param TypeTable 类型表
     * @param OutSerializedChanges 输出序列化泛型方法变更记录
     * @param OutSerializedInstantiations 输出序列化泛型实例化记录
     * @param OutGenericArgTypePool 输出泛型参数类型索引池
     * @param OutPatchIrCode 输出补丁 IR 代码数据
     * @return true 表示生成成功
     */
    bool GenerateGenericPatch(
        const TArray<FIrGenericMethodChangeInfo>& Changes,
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        const TArray<FIrpMethod>& CurrentMethods,
        const TArray<FIrpTypeInfo>& TypeTable,
        TArray<FIrpSerializedGenericMethodChange>& OutSerializedChanges,
        TArray<FIrpSerializedGenericInstantiation>& OutSerializedInstantiations,
        TArray<int32_t>& OutGenericArgTypePool,
        TArray<uint8>& OutPatchIrCode);

    /**
     * 序列化泛型信息到补丁 DLL
     * 将泛型方法变更记录和实例化信息写入补丁 DLL 的二进制数据
     * @param SerializedChanges 序列化泛型方法变更记录
     * @param SerializedInstantiations 序列化泛型实例化记录
     * @param GenericArgTypePool 泛型参数类型索引池
     * @param PatchIrCode 补丁 IR 代码数据
     * @param OutData 输出二进制数据
     * @return true 表示序列化成功
     */
    bool SerializeGenericInfo(
        const TArray<FIrpSerializedGenericMethodChange>& SerializedChanges,
        const TArray<FIrpSerializedGenericInstantiation>& SerializedInstantiations,
        const TArray<int32_t>& GenericArgTypePool,
        const TArray<uint8>& PatchIrCode,
        TArray<uint8>& OutData);

    /**
     * 为变更的泛型方法生成实例化版本的 IR 代码
     * 使用泛型替换器将泛型参数替换为具体类型，生成实例化方法的 IR 代码
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param Instantiation 实例化信息
     * @param CurrentMethods 当前 IR 方法列表
     * @param TypeTable 类型表
     * @param OutMethod 输出实例化后的 IR 方法
     * @return true 表示生成成功
     */
    bool InstantiateGenericMethod(
        int32_t GenericMethodDefIndex,
        const FIrGenericInstantiationInfo& Instantiation,
        const TArray<FIrpMethod>& CurrentMethods,
        const TArray<FIrpTypeInfo>& TypeTable,
        FIrpMethod& OutMethod);

    /**
     * 计算方法签名哈希
     * 用于检测泛型方法定义是否发生变更
     * @param MethodDef 方法定义
     * @param Method IR 方法
     * @return 方法签名哈希值
     */
    static uint64_t ComputeMethodSignatureHash(
        const FIrpMethodDefinition& MethodDef,
        const FIrpMethod& Method);

    /**
     * 获取错误信息列表
     */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 判断方法是否为泛型方法
     * 检查方法定义是否包含泛型参数
     * @param MethodDef 方法定义
     * @param TypeDefs 类型定义列表
     * @return true 表示为泛型方法
     */
    bool IsGenericMethod(
        const FIrpMethodDefinition& MethodDef,
        const TArray<FIrpTypeDefinition>& TypeDefs) const;

    /**
     * 构建泛型参数映射
     * 从泛型参数类型索引列表构建泛型替换器所需的映射
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @param TypeTable 类型表
     * @param OutClassArgs 输出类级别泛型参数映射
     * @param OutMethodArgs 输出方法级别泛型参数映射
     */
    void BuildGenericArgMappings(
        const TArray<int32_t>& GenericArgTypeIndices,
        const TArray<FIrpTypeInfo>& TypeTable,
        TMap<int32_t, FIrpTypeInfo>& OutClassArgs,
        TMap<int32_t, FIrpTypeInfo>& OutMethodArgs);

    /** 基线泛型实例化信息 */
    TArray<FIrGenericInstantiationInfo> BaselineInstantiations;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
