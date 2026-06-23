#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "Reflection/IrReflection.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMetadataContext;

/**
 * 实例化类型布局信息
 * 描述泛型类型实例化后的内存布局，包含字段偏移和实例大小
 */
struct FIrInstantiatedLayout
{
    /** 实例大小（字节） */
    uint32_t InstanceSize;
    /** 对齐要求 */
    int32_t Alignment;
    /** 字段偏移列表（与类型定义的字段数组一一对应） */
    TArray<int32_t> FieldOffsets;
    /** 字段大小列表（与类型定义的字段数组一一对应） */
    TArray<int32_t> FieldSizes;
    /** 字段是否为引用类型列表（用于 GC 扫描） */
    TArray<bool> FieldIsReference;

    /** 默认构造函数 */
    FIrInstantiatedLayout()
        : InstanceSize(0)
        , Alignment(1)
    {
    }
};

/**
 * 泛型实例化代码生成器
 * 负责运行时动态生成泛型类型和方法的实例化代码
 * 核心功能：
 *   1. 复制泛型类型定义，替换泛型参数为实际类型
 *   2. 重新计算字段布局和 vtable
 *   3. 复制方法体 IR 代码，替换泛型参数引用
 *   4. 重新计算栈帧大小
 * 参考 HybridCLR GenericInstatiateType 和 InstantiateMethod 机制
 */
class FIrGenericInstantiationGenerator
{
public:
    /** 构造函数 */
    FIrGenericInstantiationGenerator();
    /** 析构函数 */
    ~FIrGenericInstantiationGenerator();

    /**
     * 初始化泛型实例化代码生成器
     * @param InMetadataContext 元数据上下文指针
     */
    void Initialize(FIrMetadataContext* InMetadataContext);

    /**
     * 设置元数据上下文
     * 在热更新管理器加载 DLL 后调用，更新生成器持有的元数据上下文指针
     * @param InMetadataContext 元数据上下文指针
     */
    void SetMetadataContext(FIrMetadataContext* InMetadataContext);

    /** 关闭生成器，释放资源 */
    void Shutdown();

    /**
     * 实例化泛型类型
     * 复制类型定义，替换泛型参数为实际类型，重新计算字段布局，生成 vtable
     * @param GenericTypeDef 泛型类型定义指针
     * @param TypeArgs 类型参数句柄列表
     * @return 实例化后的类型定义指针，失败返回 nullptr
     */
    FIrTypeDef* InstantiateType(
        FIrTypeDef* GenericTypeDef,
        const TArray<FIrTypeHandle*>& TypeArgs);

    /**
     * 实例化泛型方法
     * 复制方法体 IR 代码，替换泛型参数引用为实际类型，重新计算栈帧大小
     * @param GenericMethodDef 泛型方法定义指针
     * @param TypeArgs 类型参数句柄列表（类级别泛型参数）
     * @param MethodArgs 方法参数句柄列表（方法级别泛型参数，可为空）
     * @return 实例化后的方法定义指针，失败返回 nullptr
     */
    FIrMethodDef* InstantiateMethod(
        FIrMethodDef* GenericMethodDef,
        const TArray<FIrTypeHandle*>& TypeArgs,
        const TArray<FIrTypeHandle*>& MethodArgs);

    /**
     * 替换类型参数
     * 将类型中的泛型参数引用替换为实际类型
     * @param Type 待替换的类型句柄
     * @param ParamIndex 泛型参数索引
     * @param ActualType 实际类型句柄
     * @return 替换后的类型句柄，失败返回 nullptr
     */
    FIrTypeHandle* SubstituteTypeParameter(
        FIrTypeHandle* Type,
        int32_t ParamIndex,
        FIrTypeHandle* ActualType);

    /**
     * 在方法体中替换类型参数
     * 遍历 IR 代码，将 GenericVar/GenericMVar 引用替换为具体类型索引
     * @param IrCode IR 代码字节数组（会被原地修改）
     * @param TypeArgs 类级别类型参数句柄列表（对应 GenericVar）
     * @param MethodArgs 方法级别类型参数句柄列表（对应 GenericMVar，可为空）
     * @return true 表示替换成功
     */
    bool SubstituteInMethodBody(
        TArray<uint8>& IrCode,
        const TArray<FIrTypeHandle*>& TypeArgs,
        const TArray<FIrTypeHandle*>& MethodArgs);

    /**
     * 计算实例化后的内存布局
     * 根据泛型类型定义和类型参数，计算实例化后的字段布局和实例大小
     * @param TypeDef 泛型类型定义指针
     * @param TypeArgs 类型参数句柄列表
     * @return 实例化布局信息
     */
    FIrInstantiatedLayout ComputeInstantiatedLayout(
        FIrTypeDef* TypeDef,
        const TArray<FIrTypeHandle*>& TypeArgs);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

    /** 清理所有已生成的实例化资源 */
    void Clear();

private:
    /**
     * 根据类型种类获取类型大小
     * @param TypeKind 类型种类
     * @param TypeDef 类型定义指针（值类型时使用，可为 nullptr）
     * @return 类型大小（字节）
     */
    int32_t GetTypeSize(EIrTypeKind TypeKind, FIrTypeDef* TypeDef) const;

    /**
     * 根据类型种类获取对齐要求
     * @param TypeKind 类型种类
     * @param TypeDef 类型定义指针（值类型时使用，可为 nullptr）
     * @return 对齐要求
     */
    int32_t GetTypeAlignment(EIrTypeKind TypeKind, FIrTypeDef* TypeDef) const;

    /**
     * 判断类型是否为引用类型
     * @param TypeKind 类型种类
     * @return true 表示为引用类型
     */
    bool IsReferenceType(EIrTypeKind TypeKind) const;

    /**
     * 构建类级别泛型参数映射
     * @param TypeArgs 类型参数句柄列表
     * @return 泛型参数索引到类型定义指针的映射
     */
    TMap<int32_t, FIrTypeDef*> BuildClassGenericArgMap(const TArray<FIrTypeHandle*>& TypeArgs) const;

    /**
     * 构建方法级别泛型参数映射
     * @param MethodArgs 方法参数句柄列表
     * @return 泛型参数索引到类型定义指针的映射
     */
    TMap<int32_t, FIrTypeDef*> BuildMethodGenericArgMap(const TArray<FIrTypeHandle*>& MethodArgs) const;

    /**
     * 对齐偏移到指定对齐要求
     * @param Offset 当前偏移
     * @param Alignment 对齐要求
     * @return 对齐后的偏移
     */
    int32_t AlignOffset(int32_t Offset, int32_t Alignment) const;

    /** 元数据上下文指针 */
    FIrMetadataContext* MetadataContext;
    /** 已生成的实例化类型定义数组（用于生命周期管理） */
    TArray<FIrTypeDef*> GeneratedTypeDefs;
    /** 已生成的实例化方法定义数组（用于生命周期管理） */
    TArray<FIrMethodDef*> GeneratedMethodDefs;
    /** 已生成的实例化类型句柄数组（用于生命周期管理） */
    TArray<FIrTypeHandle*> GeneratedTypeHandles;
    /** 已生成的 IR 代码缓冲区数组（用于生命周期管理） */
    TArray<TArray<uint8>*> GeneratedIrCodeBuffers;
    /** 线程安全锁 */
    mutable FCriticalSection GeneratorLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
