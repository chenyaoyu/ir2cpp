#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"
#include "AstVisitor.h"

/**
 * 字段提取器
 * 从 AST 数据提取字段定义列表，计算字段偏移量，
 * 分配字段索引和字符串引用，并更新类型定义中的字段索引引用
 */
class IR2CPP_API FIrFieldExtractor
{
public:
    FIrFieldExtractor();
    ~FIrFieldExtractor();

    /**
     * 从 AST 数据提取字段定义列表
     * 遍历所有类的字段，转换为 FIrpFieldDefinition，
     * 同时更新 TypeDefs 中的 FieldIndices 和 FieldOffsets
     * @param AstData AST 数据
     * @param InOutTypeDefs 类型定义数组（会被更新 FieldIndices 和 FieldOffsets）
     * @param InOutStringTable 字符串表（会被追加新字符串）
     * @param OutFieldDefs 输出的字段定义列表
     * @return true 表示提取成功
     */
    bool Extract(const FAstData& AstData,
                 TArray<FIrpTypeDefinition>& InOutTypeDefs,
                 TArray<FString>& InOutStringTable,
                 TArray<FIrpFieldDefinition>& OutFieldDefs);

    /** 获取提取错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 将 AST 字段信息转换为 IR 字段定义
     * @param FieldInfo 字段的 AST 信息
     * @param ClassName 所属类名
     * @param TypeDefIndex 所属类型定义索引
     * @param FieldIndex 字段索引
     * @param InOutStringTable 字符串表（会被追加新字符串）
     * @param OutFieldDef 输出的字段定义
     * @return true 表示转换成功
     */
    bool ConvertFieldToFieldDef(const FAstFieldInfo& FieldInfo,
                                const FString& ClassName,
                                int32_t TypeDefIndex,
                                int32_t FieldIndex,
                                TArray<FString>& InOutStringTable,
                                FIrpFieldDefinition& OutFieldDef);

    /**
     * 在字符串表中查找或添加字符串，返回索引
     * @param InOutStringTable 字符串表（会被追加新字符串）
     * @param Str 要查找或添加的字符串
     * @return 字符串在表中的索引
     */
    int32_t FindOrAddString(TArray<FString>& InOutStringTable, const FString& Str);

    /**
     * 根据类型名在 TypeDefs 中查找类型索引
     * 通过字符串表中的类型名与目标类型名比较来查找
     * @param TypeDefs 类型定义数组
     * @param StringTable 字符串表
     * @param TypeName 类型名
     * @return 类型索引，未找到返回 INDEX_NONE
     */
    int32_t FindTypeIndexByName(const TArray<FIrpTypeDefinition>& TypeDefs,
                                const TArray<FString>& StringTable,
                                const FString& TypeName);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
