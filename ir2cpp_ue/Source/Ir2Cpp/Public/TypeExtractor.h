#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"

/**
 * 类型信息提取器
 * 从 AST 数据提取类型信息（名称、基类、字段布局、虚函数表） 
 */
class IR2CPP_API FIrTypeExtractor
{
public:
    FIrTypeExtractor();
    ~FIrTypeExtractor();

    /** 从 AST 数据提取类型定义列表 */
    bool Extract(const struct FAstData& AstData, TArray<FIrpTypeDefinition>& OutTypeDefs);

    /** 计算类型的字段布局（偏移量和对齐） */
    void CalculateFieldLayout(FIrpTypeDefinition& TypeDef, const struct FAstClassInfo& ClassInfo);

    /** 获取提取错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 将 AST 类信息转换为 IR 类型定义 */
    bool ConvertClassToTypeDef(const struct FAstClassInfo& ClassInfo, FIrpTypeDefinition& OutTypeDef);

    /** 计算字段偏移量 */
    int32_t CalculateFieldOffset(const FIrpTypeDefinition& TypeDef, const FString& FieldType, int32_t CurrentOffset);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
