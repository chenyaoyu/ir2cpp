#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"

/**
 * 方法信息提取器
 * 从 AST 数据提取方法体语义（语句、表达式、控制流） 
 */
class IR2CPP_API FIrMethodExtractor
{
public:
    FIrMethodExtractor();
    ~FIrMethodExtractor();

    /** 从 AST 数据提取方法定义列表 */
    bool Extract(const struct FAstData& AstData, TArray<FIrpMethodDefinition>& OutMethodDefs);

    /** 提取方法体语句语义 */
    bool ExtractMethodBody(const struct FAstMethodInfo& MethodInfo, struct FAstStatementInfo& OutBody);

    /** 获取提取错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 将 AST 方法信息转换为 IR 方法定义 */
    bool ConvertMethodToMethodDef(const struct FAstMethodInfo& MethodInfo,
                                   const FString& ClassName,
                                   FIrpMethodDefinition& OutMethodDef);

    /** 解析语句列表为语义节点 */
    bool ParseStatements(const TArray<struct FAstStatementInfo>& Statements,
                         FIrpMethodDefinition& OutMethodDef);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
