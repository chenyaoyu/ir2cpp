#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"
#include "IrMethod.h"
#include "IrOpcodes.h"

/**
 * 依赖分析结果 
 */
struct FIrDependencyInfo
{
    /** 直接依赖的类型索引列表 */
    TSet<int32_t> DependentTypeIndices;
    /** 直接依赖的方法索引列表 */
    TSet<int32_t> DependentMethodIndices;
    /** 直接依赖的字段索引列表 */
    TSet<int32_t> DependentFieldIndices;
};

/**
 * 依赖分析器
 * 从入口方法开始递归解析类型/方法/字段依赖关系
 * 参考 il2cpp TypeManager.ResolveAll 
 */
class IR2CPP_API FIrDependencyAnalyzer
{
public:
    FIrDependencyAnalyzer();
    ~FIrDependencyAnalyzer();

    /** 设置全局类型定义表 */
    void SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs);
    /** 设置全局方法定义表 */
    void SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs);
    /** 设置全局字段定义表 */
    void SetFieldDefs(const TArray<FIrpFieldDefinition>& InFieldDefs);
    /** 设置全局 IR 方法体表（用于分析方法体中的调用引用） */
    void SetIrMethods(const TArray<FIrpMethod>& InIrMethods);

    /** 从入口方法开始分析所有依赖 */
    bool AnalyzeFromEntry(int32_t EntryMethodIndex, FIrDependencyInfo& OutDeps);

    /** 分析指定类型的所有依赖 */
    bool AnalyzeType(int32_t TypeIndex, FIrDependencyInfo& OutDeps);

    /** 分析指定方法的所有依赖 */
    bool AnalyzeMethod(int32_t MethodIndex, FIrDependencyInfo& OutDeps);

    /** 获取所有可达的类型索引（从入口方法可达） */
    const TSet<int32_t>& GetReachableTypes() const;

    /** 获取所有可达的方法索引 */
    const TSet<int32_t>& GetReachableMethods() const;

    /** 获取分析错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 递归分析类型依赖 */
    void AnalyzeTypeRecursive(int32_t TypeIndex, FIrDependencyInfo& OutDeps, TSet<int32_t>& VisitedTypes);
    /** 递归分析方法依赖 */
    void AnalyzeMethodRecursive(int32_t MethodIndex, FIrDependencyInfo& OutDeps, TSet<int32_t>& VisitedMethods);

    /** 类型定义表 */
    const TArray<FIrpTypeDefinition>* TypeDefs = nullptr;
    /** 方法定义表 */
    const TArray<FIrpMethodDefinition>* MethodDefs = nullptr;
    /** 字段定义表 */
    const TArray<FIrpFieldDefinition>* FieldDefs = nullptr;
    /** IR 方法体表（方法定义索引 → 方法体 IR 指令） */
    const TArray<FIrpMethod>* IrMethods = nullptr;
    /** 可达类型集合 */
    TSet<int32_t> ReachableTypes;
    /** 可达方法集合 */
    TSet<int32_t> ReachableMethods;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
