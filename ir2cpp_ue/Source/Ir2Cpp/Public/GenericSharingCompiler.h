#pragma once

#include "CoreMinimal.h"
#include "IrTypes.h"
#include "IrMethod.h"
#include "DllFormat.h"

/**
 * 泛型共享分组条目
 * 描述一组可共享的泛型实例化，共享同一份规范实例化代码
 */
struct FIrSharingGroup
{
    /** 泛型类型定义索引 */
    int32_t GenericTypeDefIndex;
    /** 泛型参数数量 */
    int32_t Arity;
    /** 每个泛型参数的共享分类列表 */
    TArray<uint8_t> CategoryList;
    /** 属于此分组的实例化方法索引列表 */
    TArray<int32_t> InstantiationMethodIndices;
    /** 规范实例化方法索引（-1 表示尚未生成） */
    int32_t CanonicalMethodIndex;
    /** 规范实例化参数类型列表（用于生成规范实例化代码） */
    TArray<EIrpTypeKind> CanonicalArgTypes;
};

/**
 * 泛型共享编译器
 * 在编译期分析泛型实例化，计算共享分组，生成共享代码
 * 将引用类型的泛型实例化合并为同一份规范实例化代码，避免代码膨胀
 * 参考 HybridCLR GenericSharing 编译期分析
 */
class FIrGenericSharingCompiler
{
public:
    /** 构造函数 */
    FIrGenericSharingCompiler();
    /** 析构函数 */
    ~FIrGenericSharingCompiler();

    /**
     * 分析泛型实例化
     * 遍历所有类型定义，收集泛型实例化信息，计算每个泛型参数的共享分类
     * @param TypeDefs 类型定义数组
     */
    void AnalyzeGenericInstantiations(const TArray<FIrpTypeDefinition>& TypeDefs);

    /**
     * 计算共享分组
     * 根据泛型参数的共享分类，将实例化分组
     * 引用类型参数统一归为一组，值类型和原始类型各自独立
     */
    void ComputeSharingGroups();

    /**
     * 生成共享代码
     * 为每个共享分组生成规范实例化代码
     * 规范实例化使用指针类型替代所有引用类型参数
     */
    void GenerateSharedCode();

    /**
     * 生成规范实例化
     * 为指定方法生成规范实例化的 IR 代码
     * 将泛型参数引用替换为规范类型（引用类型替换为指针类型）
     * @param Method 方法定义
     * @param CanonicalArgs 规范参数类型列表
     * @return 生成的规范实例化方法索引（-1 表示失败）
     */
    int32_t EmitCanonicalInstantiation(
        FIrpMethodDefinition& Method,
        const TArray<EIrpTypeKind>& CanonicalArgs);

    /**
     * 序列化共享信息
     * 将共享分组和映射信息序列化为二进制数据，写入 DLL 文件
     * @param OutData 输出序列化数据
     */
    void SerializeSharingInfo(TArray<uint8>& OutData);

    /**
     * 获取共享分组列表
     * @return 共享分组数组
     */
    const TArray<FIrSharingGroup>& GetSharingGroups() const;

    /**
     * 获取共享统计信息
     * @return 共享统计信息
     */
    FIrGenericSharingStats GetSharingStats() const;

    /**
     * 清除所有分析结果
     */
    void Clear();

private:
    /**
     * 分类类型（编译期版本）
     * 根据类型种类判断在泛型共享中的分类
     * @param TypeKind 类型种类
     * @param bIsValueType 是否值类型
     * @return 共享分类（0=引用类型，1=值类型，2=原始类型）
     */
    uint8_t ClassifyTypeCompileTime(EIrpTypeKind TypeKind, bool bIsValueType) const;

    /**
     * 判断类型种类是否为引用类型（编译期版本）
     * @param TypeKind 类型种类
     * @return true 表示为引用类型
     */
    bool IsReferenceTypeKindCompileTime(EIrpTypeKind TypeKind) const;

    /**
     * 判断类型种类是否为原始类型（编译期版本）
     * @param TypeKind 类型种类
     * @return true 表示为原始类型
     */
    bool IsPrimitiveTypeKindCompileTime(EIrpTypeKind TypeKind) const;

    /**
     * 计算共享分组的哈希键
     * @param GenericTypeDefIndex 泛型类型定义索引
     * @param CategoryList 分类列表
     * @return 哈希键
     */
    uint32 ComputeGroupHash(int32_t GenericTypeDefIndex, const TArray<uint8_t>& CategoryList) const;

    /**
     * 生成规范参数类型列表
     * 引用类型参数替换为 Ptr 类型，值类型和原始类型保持不变
     * @param CategoryList 分类列表
     * @return 规范参数类型列表
     */
    TArray<EIrpTypeKind> GenerateCanonicalArgTypes(const TArray<uint8_t>& CategoryList) const;

    /** 类型定义数组引用 */
    TArray<FIrpTypeDefinition> AnalyzedTypeDefs;
    /** 共享分组列表 */
    TArray<FIrSharingGroup> SharingGroups;
    /** 共享分组哈希到分组索引的映射 */
    TMap<uint32, int32_t> GroupHashMap;
    /** 泛型类型定义索引到共享分组索引列表的映射 */
    TMap<int32_t, TArray<int32_t>> TypeDefToGroupMap;
    /** 共享统计信息 */
    FIrGenericSharingStats Stats;
    /** 规范实例化方法列表（索引到 FIrpMethodDefinition） */
    TArray<int32_t> CanonicalMethodIndices;
};
