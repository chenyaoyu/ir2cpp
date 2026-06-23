#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "TypeSystem/GenericSharingManager.h"

class FIrMetadataContext;
class FIrVTableManager;
class FIrAotGenericSupplement;

/**
 * 泛型实例化方法注册条目
 * 记录一个泛型方法定义与其具体泛型参数的实例化映射
 */
struct FIrGenericInstantiationEntry
{
    /** 泛型方法定义索引 */
    int32_t GenericMethodDefIndex;
    /** 泛型参数类型索引列表（实例化时的具体类型） */
    TArray<int32_t> GenericArgTypeIndices;
    /** 实例化后的运行时方法定义指针 */
    FIrMethodDef* InstantiatedMethod;
    /** 实例化方法的唯一键（由 MakeGenericInstantiationKey 生成） */
    FString InstantiationKey;
};

/**
 * 泛型约束信息
 * 描述泛型参数的类型约束
 */
struct FIrGenericConstraint
{
    /** 泛型参数索引 */
    int32_t GenericParamIndex;
    /** 约束类型索引（-1 表示无约束） */
    int32_t ConstraintTypeIndex;
    /** 是否有 new() 约束 */
    bool bHasDefaultCtorConstraint;
    /** 是否有 class 约束 */
    bool bHasReferenceTypeConstraint;
    /** 是否有 struct 约束 */
    bool bHasValueTypeConstraint;
};

/**
 * 泛型方法管理器
 * 负责泛型实例化方法的注册、查找、热更新和约束检查
 * 参考 HybridCLR GenericMethod2 和 Il2CppClass::GetGenericMethod
 */
class FIrGenericMethodManager
{
public:
    /** 构造函数 */
    FIrGenericMethodManager();
    /** 析构函数 */
    ~FIrGenericMethodManager();

    /**
     * 初始化泛型方法管理器
     * @param InMetadataContext 元数据上下文指针
     * @param InVTableManager 虚函数表管理器指针
     */
    void Initialize(FIrMetadataContext* InMetadataContext, FIrVTableManager* InVTableManager);

    /**
     * 注册泛型实例化方法
     * 将泛型方法定义与具体泛型参数的实例化结果记录到注册表
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @param InstantiatedMethod 实例化后的运行时方法定义
     * @return true 表示注册成功，false 表示已存在或参数无效
     */
    bool RegisterGenericInstantiation(
        int32_t GenericMethodDefIndex,
        const TArray<int32_t>& GenericArgTypeIndices,
        FIrMethodDef* InstantiatedMethod);

    /**
     * 查找已注册的泛型实例化方法
     * 根据泛型方法定义索引和泛型参数类型列表查找实例化后的方法
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @return 实例化后的 FIrMethodDef 指针，未找到返回 nullptr
     */
    FIrMethodDef* FindGenericInstantiation(
        int32_t GenericMethodDefIndex,
        const TArray<int32_t>& GenericArgTypeIndices) const;

    /**
     * 热更新泛型方法
     * 当泛型方法定义变更时，更新所有已实例化的方法
     * 重新生成实例化方法的 IR 代码（替换泛型参数为具体类型），并更新虚函数表
     * @param GenericMethodDefIndex 变更的泛型方法定义索引
     * @param NewIrCode 新的 IR 代码指针
     * @param NewIrCodeSize 新的 IR 代码大小
     * @param bIsVirtual 是否虚方法（决定是否更新虚函数表）
     * @return true 表示热更新成功
     */
    bool HotUpdateGenericMethod(
        int32_t GenericMethodDefIndex,
        uint8* NewIrCode,
        uint32_t NewIrCodeSize,
        bool bIsVirtual);

    /**
     * 批量热更新泛型方法
     * 根据差分补丁中的泛型方法变更记录，批量更新所有受影响的实例化方法
     * @param GenericMethodChanges 泛型方法变更记录数组
     * @param GenericInstantiations 泛型实例化记录数组
     * @param GenericArgTypePool 泛型参数类型索引池
     * @param IrCodeData IR 代码数据
     * @return 成功更新的实例化方法数量
     */
    int32_t HotUpdateGenericMethods(
        const TArray<FIrpSerializedGenericMethodChange>& GenericMethodChanges,
        const TArray<FIrpSerializedGenericInstantiation>& GenericInstantiations,
        const TArray<int32_t>& GenericArgTypePool,
        const TArray<uint8>& IrCodeData);

    /**
     * 获取指定泛型方法的所有实例化
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param OutInstantiations 输出实例化条目列表
     * @return 实例化数量
     */
    int32_t GetAllInstantiations(
        int32_t GenericMethodDefIndex,
        TArray<FIrGenericInstantiationEntry*>& OutInstantiations);

    /**
     * 替换 IR 指令中的泛型参数引用
     * 将 IR 指令中的 GenericVar/GenericMVar 替换为具体类型
     * @param IrCode 原始 IR 代码指针
     * @param IrCodeSize 原始 IR 代码大小
     * @param ClassGenericArgs 类级别泛型参数映射（GenericVar 索引→类型索引）
     * @param MethodGenericArgs 方法级别泛型参数映射（GenericMVar 索引→类型索引）
     * @param OutReplacedIrCode 输出替换后的 IR 代码
     * @param OutReplacedIrCodeSize 输出替换后的 IR 代码大小
     * @return true 表示替换成功
     */
    bool ReplaceGenericArgs(
        const uint8* IrCode,
        uint32_t IrCodeSize,
        const TMap<int32_t, int32_t>& ClassGenericArgs,
        const TMap<int32_t, int32_t>& MethodGenericArgs,
        TArray<uint8>& OutReplacedIrCode,
        uint32_t& OutReplacedIrCodeSize);

    /**
     * 验证泛型参数约束
     * 检查给定的泛型参数类型是否满足泛型约束条件
     * @param GenericParamIndex 泛型参数索引
     * @param ArgTypeIndex 实际参数类型索引
     * @param Constraints 泛型约束列表
     * @param OutErrorMsg 输出错误信息（约束不满足时）
     * @return true 表示满足所有约束
     */
    bool ValidateConstraints(
        int32_t GenericParamIndex,
        int32_t ArgTypeIndex,
        const TArray<FIrGenericConstraint>& Constraints,
        FString& OutErrorMsg) const;

    /**
     * 注册泛型约束
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param Constraints 泛型约束列表
     */
    void RegisterConstraints(
        int32_t GenericMethodDefIndex,
        const TArray<FIrGenericConstraint>& Constraints);

    /**
     * 获取泛型约束
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @return 泛型约束列表
     */
    const TArray<FIrGenericConstraint>& GetConstraints(int32_t GenericMethodDefIndex) const;

    /**
     * 清除所有注册信息
     */
    void Clear();

    /**
     * 获取已注册的泛型实例化方法总数
     */
    int32_t GetTotalInstantiationCount() const;

    /**
     * 获取错误信息列表
     */
    const TArray<FString>& GetErrors() const;

    /**
     * 获取泛型共享管理器
     * @return 泛型共享管理器引用
     */
    FIrGenericSharingManager& GetSharingManager();

    /**
     * 获取泛型共享管理器（const 版本）
     * @return 泛型共享管理器常引用
     */
    const FIrGenericSharingManager& GetSharingManager() const;

    /**
     * 注册泛型共享映射
     * 记录实例化方法到共享方法的映射关系
     * @param InstantiationKey 实例化方法的唯一键
     * @param SharedMethod 共享方法定义指针
     */
    void RegisterSharingMapping(const FString& InstantiationKey, FIrMethodDef* SharedMethod);

    /**
     * 查找泛型共享映射
     * 根据实例化方法的唯一键查找对应的共享方法
     * @param InstantiationKey 实例化方法的唯一键
     * @return 共享方法定义指针，未找到返回 nullptr
     */
    FIrMethodDef* FindSharingMapping(const FString& InstantiationKey) const;

    /**
     * 获取或创建泛型方法实例化
     * 集成 AOT 泛型补充机制：
     *   1. 先检查是否已有实例化（缓存命中）
     *   2. 如果没有，检查是否是 AOT 泛型方法
     *   3. 如果是 AOT 泛型方法，委托给 AotGenericSupplement 处理
     *   4. 如果是热更新泛型方法，使用原有逻辑
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @param MethodArgTypeIndices 方法级别泛型参数类型索引列表（可为空）
     * @return 实例化后的 FIrMethodDef 指针，失败返回 nullptr
     */
    FIrMethodDef* GetOrCreateGenericMethod(
        int32_t GenericMethodDefIndex,
        const TArray<int32_t>& GenericArgTypeIndices,
        const TArray<int32_t>& MethodArgTypeIndices);

    /**
     * 设置 AOT 泛型补充管理器
     * @param InAotSupplement AOT 泛型补充管理器指针
     */
    void SetAotGenericSupplement(FIrAotGenericSupplement* InAotSupplement);

    /**
     * 获取 AOT 泛型补充管理器
     * @return AOT 泛型补充管理器指针
     */
    FIrAotGenericSupplement* GetAotGenericSupplement() const;

private:
    /**
     * 生成实例化方法的唯一键
     * @param GenericMethodDefIndex 泛型方法定义索引
     * @param GenericArgTypeIndices 泛型参数类型索引列表
     * @return 唯一键字符串
     */
    FString MakeInstantiationKey(
        int32_t GenericMethodDefIndex,
        const TArray<int32_t>& GenericArgTypeIndices) const;

    /**
     * 检查类型是否满足引用类型约束
     * @param ArgTypeIndex 参数类型索引
     * @return true 表示满足引用类型约束
     */
    bool SatisfiesReferenceTypeConstraint(int32_t ArgTypeIndex) const;

    /**
     * 检查类型是否满足值类型约束
     * @param ArgTypeIndex 参数类型索引
     * @return true 表示满足值类型约束
     */
    bool SatisfiesValueTypeConstraint(int32_t ArgTypeIndex) const;

    /**
     * 检查类型是否满足默认构造函数约束
     * @param ArgTypeIndex 参数类型索引
     * @return true 表示满足默认构造函数约束
     */
    bool SatisfiesDefaultCtorConstraint(int32_t ArgTypeIndex) const;

    /**
     * 检查类型是否为指定类型的子类（用于约束类型检查）
     * @param ArgTypeIndex 参数类型索引
     * @param ConstraintTypeIndex 约束类型索引
     * @return true 表示满足约束类型
     */
    bool IsConstraintSatisfied(int32_t ArgTypeIndex, int32_t ConstraintTypeIndex) const;

    /** 元数据上下文指针 */
    FIrMetadataContext* MetadataContext;
    /** 虚函数表管理器指针 */
    FIrVTableManager* VTableManager;
    /** 泛型实例化方法注册表（唯一键→实例化条目） */
    TMap<FString, FIrGenericInstantiationEntry> InstantiationRegistry;
    /** 泛型方法定义索引→实例化键列表映射（用于快速查找某泛型方法的所有实例化） */
    TMap<int32_t, TArray<FString>> MethodDefToInstantiationKeys;
    /** 泛型方法定义索引→约束列表映射 */
    TMap<int32_t, TArray<FIrGenericConstraint>> ConstraintMap;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 泛型共享管理器 */
    FIrGenericSharingManager SharingManager;
    /** 泛型共享映射表（实例化键→共享方法指针） */
    TMap<FString, FIrMethodDef*> SharingMapping;
    /** AOT 泛型补充管理器指针（非拥有，由 HotUpdateManager 管理生命周期） */
    FIrAotGenericSupplement* AotGenericSupplementPtr;
    /** 线程安全锁 */
    mutable FCriticalSection RegistryLock;
};
