#pragma once

#include "CoreMinimal.h"
#include "IrTypes.h"
#include "IrMethod.h"

/**
 * 泛型签名替换器
 * 将 C++ 模板参数替换为具体类型
 * 参考 il2cpp IGenericReplacer + ReplaceGenericSig
 */
class IR2CPP_API FIrGenericReplacer
{
public:
    FIrGenericReplacer();
    ~FIrGenericReplacer();

    /** 设置类级别泛型参数映射 */
    void SetClassGenericArgs(const TMap<int32_t, FIrpTypeInfo>& InClassArgs);
    /** 设置方法级别泛型参数映射 */
    void SetMethodGenericArgs(const TMap<int32_t, FIrpTypeInfo>& InMethodArgs);

    /** 替换类型信息中的泛型参数 */
    FIrpTypeInfo ReplaceGenericSig(const FIrpTypeInfo& Type) const;

    /** 替换类型名中的泛型参数 */
    FString ReplaceGenericTypeName(const FString& TypeName) const;

    /** 判断类型是否包含泛型参数 */
    bool ContainsGenericParam(const FIrpTypeInfo& Type) const;

    /**
     * 替换 IR 指令序列中的泛型参数引用
     * 遍历指令中的类型操作数，将 GenericVar/GenericMVar 替换为具体类型
     * @param Instructions 输入的 IR 指令数组
     * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
     * @return 替换后的 IR 指令数组
     */
    TArray<FIrpInstruction> ReplaceInstructions(
        const TArray<FIrpInstruction>& Instructions,
        const TArray<FIrpTypeInfo>& TypeTable) const;

    /**
     * 替换 IR 方法体中的泛型参数引用
     * 对方法的返回类型、参数类型、局部变量类型和指令中的类型引用进行泛型替换
     * @param Method 输入的 IR 方法
     * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
     * @return 替换后的 IR 方法
     */
    FIrpMethod ReplaceIrMethod(
        const FIrpMethod& Method,
        const TArray<FIrpTypeInfo>& TypeTable) const;

    /**
     * 替换嵌套泛型类型中的泛型参数
     * 处理如 List<T> 中 T 是另一个泛型参数的情况
     * 递归替换泛型实例化类型的参数列表中的泛型参数
     * @param GenericInstTypes 泛型实例化的参数类型列表
     * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
     * @param OutReplacedTypes 输出替换后的类型索引列表
     * @return true 表示有泛型参数被替换
     */
    bool ReplaceNestedGenericArgs(
        const TArray<int32_t>& GenericInstTypes,
        const TArray<FIrpTypeInfo>& TypeTable,
        TArray<int32_t>& OutReplacedTypes) const;

    /**
     * 生成泛型实例化方法的唯一键
     * 格式：MethodDefIndex:ArgType1,ArgType2,...
     * @param MethodDefIndex 泛型方法定义索引
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @return 唯一键字符串
     */
    static FString MakeGenericInstantiationKey(
        int32_t MethodDefIndex,
        const TArray<int32_t>& GenericArgTypeIndices);

private:
    /** 递归替换泛型参数 */
    FIrpTypeInfo ReplaceRecursive(const FIrpTypeInfo& Type, TSet<int32_t>& Visited) const;

    /**
     * 替换单条 IR 指令中的泛型参数引用
     * 根据指令操作码类型，处理指令操作数中引用的类型索引
     * @param Inst 输入的 IR 指令
     * @param TypeTable 类型表
     * @param OutReplacedTypes 替换后新增的类型（需追加到类型表）
     * @return 替换后的 IR 指令
     */
    FIrpInstruction ReplaceSingleInstruction(
        const FIrpInstruction& Inst,
        const TArray<FIrpTypeInfo>& TypeTable,
        TArray<FIrpTypeInfo>& OutReplacedTypes) const;

    /** 类级别泛型参数映射（GenericVar 索引→具体类型） */
    TMap<int32_t, FIrpTypeInfo> ClassGenericArgs;
    /** 方法级别泛型参数映射（GenericMVar 索引→具体类型） */
    TMap<int32_t, FIrpTypeInfo> MethodGenericArgs;
};
