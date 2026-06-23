#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "DllFormat.h"

/**
 * 泛型共享分类枚举
 * 描述泛型参数在共享机制中的分类，决定是否可以共享代码
 * 引用类型可共享（底层都是指针大小），值类型和原始类型需独立实例化
 */
enum class EIrGenericCategory : uint8_t
{
    ReferenceType = 0,  // 引用类型（可共享，底层为指针）
    ValueType     = 1,  // 值类型（不可共享，需独立实例化）
    PrimitiveType = 2,  // 原始类型（不可共享，如int/float等，需独立实例化）
};

/**
 * 泛型共享键
 * 用于标识可共享的泛型实例化分组
 * 相同共享键的实例化共享同一份 IR 代码
 */
struct FIrGenericSharingKey
{
    /** 泛型类型定义索引 */
    int32_t GenericTypeDefIndex;
    /** 每个泛型参数的分类列表（引用类型统一标记为 ReferenceType，值类型保持原样） */
    TArray<EIrGenericCategory> CategoryList;

    /**
     * 判断两个共享键是否相等
     * @param Other 另一个共享键
     * @return true 表示相等
     */
    bool operator==(const FIrGenericSharingKey& Other) const
    {
        if (GenericTypeDefIndex != Other.GenericTypeDefIndex)
        {
            return false;
        }
        if (CategoryList.Num() != Other.CategoryList.Num())
        {
            return false;
        }
        for (int32_t i = 0; i < CategoryList.Num(); ++i)
        {
            if (CategoryList[i] != Other.CategoryList[i])
            {
                return false;
            }
        }
        return true;
    }

    /**
     * 判断两个共享键是否不等
     * @param Other 另一个共享键
     * @return true 表示不等
     */
    bool operator!=(const FIrGenericSharingKey& Other) const
    {
        return !(*this == Other);
    }
};

/**
 * 泛型共享键哈希函数，用于 TMap 键值查找
 */
struct FIrGenericSharingKeyFuncs
{
    /**
     * 计算共享键的哈希值
     * @param Key 共享键
     * @return 哈希值
     */
    static uint32 GetKeyHash(const FIrGenericSharingKey& Key)
    {
        uint32 Hash = GetTypeHash(Key.GenericTypeDefIndex);
        for (const EIrGenericCategory& Cat : Key.CategoryList)
        {
            Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(Cat)));
        }
        return Hash;
    }

    /**
     * 判断两个共享键是否相等
     * @param A 第一个共享键
     * @param B 第二个共享键
     * @return true 表示相等
     */
    static bool Matches(const FIrGenericSharingKey& A, const FIrGenericSharingKey& B)
    {
        return A == B;
    }
};

/**
 * 共享方法条目
 * 记录一个共享键对应的方法索引到共享方法的映射
 */
struct FIrSharedMethodEntry
{
    /** 方法定义索引（泛型类型中的方法索引） */
    int32_t MethodIndex;
    /** 共享方法定义指针（规范实例化的方法） */
    FIrMethodDef* SharedMethod;
    /** 共享方法的 IR 代码大小（用于统计节省量） */
    int32_t IrCodeSize;
};

/**
 * 泛型共享管理器
 * 负责泛型实例化的共享分析、共享方法注册和查找
 * 核心思想：引用类型的泛型实例化可以共享同一份代码（底层都是指针大小），
 * 值类型需要独立的实例化（大小不同）
 * 参考 HybridCLR GenericSharing 机制
 */
class FIrGenericSharingManager
{
public:
    /** 构造函数 */
    FIrGenericSharingManager();
    /** 析构函数 */
    ~FIrGenericSharingManager();

    /**
     * 初始化泛型共享管理器
     * @param InMetadataContext 元数据上下文指针
     */
    void Initialize(FIrMetadataContext* InMetadataContext);

    /**
     * 分类类型
     * 根据类型种类和是否值类型，判断该类型在泛型共享中属于哪个分类
     * @param TypeKind 类型种类
     * @param bIsValueType 是否值类型
     * @return 泛型共享分类
     */
    EIrGenericCategory ClassifyType(EIrTypeKind TypeKind, bool bIsValueType) const;

    /**
     * 获取或创建共享方法
     * 如果指定泛型方法定义和参数类型组合已有共享方法，返回共享方法
     * 否则创建新的共享方法并注册
     * @param GenericMethodDef 泛型方法定义指针
     * @param ArgTypes 泛型参数的类型种类列表
     * @return 共享方法定义指针（如果不可共享则返回 nullptr）
     */
    FIrMethodDef* GetOrCreateSharedMethod(
        FIrMethodDef* GenericMethodDef,
        const TArray<EIrTypeKind>& ArgTypes);

    /**
     * 获取共享类型
     * 根据泛型类型定义和参数类型分类，获取共享的规范类型
     * @param GenericTypeDef 泛型类型定义指针
     * @param ArgTypes 泛型参数的类型种类列表
     * @return 共享类型定义指针（如果不可共享则返回 nullptr）
     */
    FIrTypeDef* GetSharedType(
        FIrTypeDef* GenericTypeDef,
        const TArray<EIrTypeKind>& ArgTypes);

    /**
     * 判断是否可共享泛型实例化
     * 如果所有泛型参数都是引用类型，则可共享
     * 只要有一个值类型或原始类型参数，则不可共享
     * @param GenericTypeDef 泛型类型定义指针
     * @param ArgTypes 泛型参数的类型种类列表
     * @return true 表示可以共享
     */
    bool CanShareGenericInstantiation(
        FIrTypeDef* GenericTypeDef,
        const TArray<EIrTypeKind>& ArgTypes) const;

    /**
     * 计算共享键
     * 引用类型参数统一标记为 ReferenceType，值类型和原始类型保持原样
     * 相同共享键的实例化共享同一份 IR 代码
     * @param GenericTypeDef 泛型类型定义指针
     * @param ArgTypes 泛型参数的类型种类列表
     * @return 共享键
     */
    FIrGenericSharingKey GetSharingKey(
        FIrTypeDef* GenericTypeDef,
        const TArray<EIrTypeKind>& ArgTypes) const;

    /**
     * 注册共享方法
     * 将共享键和方法索引对应的共享方法记录到注册表
     * @param Key 共享键
     * @param MethodIndex 方法定义索引
     * @param SharedMethod 共享方法定义指针
     * @return true 表示注册成功
     */
    bool RegisterSharedMethod(
        const FIrGenericSharingKey& Key,
        int32_t MethodIndex,
        FIrMethodDef* SharedMethod);

    /**
     * 查找共享方法
     * 根据共享键和方法索引查找已注册的共享方法
     * @param Key 共享键
     * @param MethodIndex 方法定义索引
     * @return 共享方法定义指针，未找到返回 nullptr
     */
    FIrMethodDef* FindSharedMethod(
        const FIrGenericSharingKey& Key,
        int32_t MethodIndex) const;

    /**
     * 获取所有共享方法
     * @return 共享方法条目数组
     */
    const TArray<FIrSharedMethodEntry>& GetAllSharedMethods() const;

    /**
     * 获取共享统计信息
     * @return 共享统计信息
     */
    FIrGenericSharingStats GetSharingStats() const;

    /**
     * 清除所有注册信息
     */
    void Clear();

private:
    /**
     * 生成共享方法的唯一键字符串
     * @param Key 共享键
     * @param MethodIndex 方法定义索引
     * @return 唯一键字符串
     */
    FString MakeSharedMethodKey(
        const FIrGenericSharingKey& Key,
        int32_t MethodIndex) const;

    /**
     * 判断类型种类是否为引用类型
     * Class、Array、SzArray、GenericInst、Ptr 等在底层都是指针大小
     * @param TypeKind 类型种类
     * @return true 表示为引用类型
     */
    bool IsReferenceTypeKind(EIrTypeKind TypeKind) const;

    /**
     * 判断类型种类是否为原始类型
     * I4、I8、R4、R8 等原始数值类型
     * @param TypeKind 类型种类
     * @return true 表示为原始类型
     */
    bool IsPrimitiveTypeKind(EIrTypeKind TypeKind) const;

    /** 元数据上下文指针 */
    FIrMetadataContext* MetadataContext;
    /** 共享方法注册表（唯一键字符串→共享方法条目） */
    TMap<FString, FIrSharedMethodEntry> SharedMethodRegistry;
    /** 共享键到规范类型定义的映射 */
    TMap<uint32, FIrTypeDef*> SharedTypeMap;
    /** 共享方法条目数组（用于 GetAllSharedMethods） */
    TArray<FIrSharedMethodEntry> AllSharedMethods;
    /** 共享统计信息 */
    mutable FIrGenericSharingStats Stats;
    /** 线程安全锁 */
    mutable FCriticalSection SharingLock;
};
