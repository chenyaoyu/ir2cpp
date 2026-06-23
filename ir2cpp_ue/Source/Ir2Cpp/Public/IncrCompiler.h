#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

class FIrpMethod;
class FIrpMethodDefinition;
class FIrpTypeDefinition;
class FIrpFieldDefinition;

/**
 * 类型变更检测结果条目
 */
struct FIrpTypeChangeEntry
{
    int32_t TypeIndex;                  // 类型索引
    EIrTypeChangeType ChangeType;      // 类型变更类型
};

/**
 * 字段变更检测结果条目
 */
struct FIrpFieldChangeEntry
{
    int32_t FieldIndex;                 // 字段索引
    EIrFieldChangeType ChangeType;     // 字段变更类型
};

/**
 * 增量编译器
 * 增量编译变更方法，生成差异补丁 DLL
 */
class IR2CPP_API FIrIncrCompiler
{
public:
    /** 构造函数 */
    FIrIncrCompiler();
    /** 析构函数 */
    ~FIrIncrCompiler();

    /** 设置基线 DLL 路径（上次编译结果） */
    void SetBaselineDll(const FString& DllPath);

    /** 计算方法变更列表（对比当前方法与基线） */
    bool DetectChanges(
        const TArray<FIrpMethodDefinition>& CurrentMethods,
        TArray<int32_t>& OutChangedMethodIndices
    );

    /** 检测类型定义的变更（字段增删改、接口变更等） */
    bool DetectTypeChanges(
        const TArray<FIrpTypeDefinition>& CurrentTypes,
        TArray<FIrpTypeChangeEntry>& OutChangedTypes
    );

    /** 检测字段定义的变更 */
    bool DetectFieldChanges(
        const TArray<FIrpFieldDefinition>& CurrentFields,
        TArray<FIrpFieldChangeEntry>& OutChangedFields
    );

    /** 生成差异补丁 DLL（仅包含变更方法） */
    bool GeneratePatchDll(
        const TArray<FIrpMethod>& ChangedMethods,
        const TArray<FIrpMethodDefinition>& ChangedMethodDefs,
        const FString& OutputPath
    );

    /** 生成包含类型/方法/字段完整变更信息的差分补丁 DLL */
    bool GenerateFullPatchDll(
        const TArray<FIrpTypeDefinition>& CurrentTypes,
        const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
        const TArray<FIrpFieldDefinition>& CurrentFieldDefs,
        const TArray<FIrpMethod>& CurrentMethods,
        const TArray<FIrpTypeChangeEntry>& ChangedTypes,
        const TArray<int32_t>& ChangedMethodIndices,
        const TArray<FIrpFieldChangeEntry>& ChangedFields,
        const FString& OutputPath
    );

    /** 从变更的方法和类型中收集字符串引用，构建字符串表 */
    void CollectStringTable(
        const TArray<FIrpTypeDefinition>& TypeDefs,
        const TArray<FIrpMethodDefinition>& MethodDefs,
        const TArray<FIrpFieldDefinition>& FieldDefs,
        const TArray<FIrpMethod>& Methods,
        TArray<FString>& OutStringTable,
        TMap<int32_t, int32_t>& OutStringRefMapping
    );

    /** 计算方法的签名哈希（用于变更检测） */
    uint64_t ComputeMethodHash(const FIrpMethod& Method) const;

    /** 计算类型签名哈希（用于变更检测） */
    uint64_t ComputeTypeHash(const FIrpTypeDefinition& TypeDef) const;

    /** 计算字段签名哈希（用于变更检测） */
    uint64_t ComputeFieldHash(const FIrpFieldDefinition& FieldDef) const;

    /** 获取编译错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 加载基线方法哈希表 */
    bool LoadBaselineHashes();

    /** 加载基线类型哈希表 */
    bool LoadBaselineTypeHashes();

    /** 加载基线字段哈希表 */
    bool LoadBaselineFieldHashes();

    /** 基线 DLL 路径 */
    FString BaselineDllPath;
    /** 基线方法哈希表（方法索引→哈希值） */
    TMap<int32_t, uint64_t> BaselineMethodHashes;
    /** 基线类型哈希表（类型索引→哈希值） */
    TMap<int32_t, uint64_t> BaselineTypeHashes;
    /** 基线字段哈希表（字段索引→哈希值） */
    TMap<int32_t, uint64_t> BaselineFieldHashes;
    /** 是否已加载基线方法哈希 */
    bool bBaselineLoaded = false;
    /** 是否已加载基线类型哈希 */
    bool bBaselineTypeHashesLoaded = false;
    /** 是否已加载基线字段哈希 */
    bool bBaselineFieldHashesLoaded = false;
    /** 基线 DLL 的 AOT 签名哈希（用于补丁 DLL 的基线版本标识） */
    uint64_t BaselineAotSignatureHash = 0;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
