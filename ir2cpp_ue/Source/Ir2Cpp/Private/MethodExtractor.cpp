#include "MethodExtractor.h"
#include "AstVisitor.h"
#include "IrNameKey.h"
#include "IrStackType.h"

/**
 * 构造函数 
 */
FIrMethodExtractor::FIrMethodExtractor()
{
}

/**
 * 析构函数 
 */
FIrMethodExtractor::~FIrMethodExtractor()
{
}

/**
 * 从 AST 数据提取方法定义列表
 * 遍历 FAstData 中的所有类定义和全局函数，
 * 将每个 FAstMethodInfo 转换为 FIrpMethodDefinition
 * @param AstData 输入的 AST 数据
 * @param OutMethodDefs 输出的方法定义列表
 * @return true 表示提取成功
 */
bool FIrMethodExtractor::Extract(const FAstData& AstData, TArray<FIrpMethodDefinition>& OutMethodDefs)
{
    Errors.Reset();
    OutMethodDefs.Reset();

    /* 处理类中的方法 */
    for (const FAstClassInfo& ClassInfo : AstData.Classes)
    {
        for (const FAstMethodInfo& MethodInfo : ClassInfo.Methods)
        {
            FIrpMethodDefinition MethodDef;
            if (!ConvertMethodToMethodDef(MethodInfo, ClassInfo.ClassName, MethodDef))
            {
                Errors.Add(FString::Printf(TEXT("Failed to convert method: %s::%s"),
                    *ClassInfo.ClassName, *MethodInfo.MethodName));
                continue;
            }

            /* 解析方法体语句 */
            if (MethodInfo.Body.Num() > 0)
            {
                ParseStatements(MethodInfo.Body, MethodDef);
            }

            OutMethodDefs.Add(MethodDef);
        }
    }

    /* 处理全局函数 */
    for (const FAstMethodInfo& FuncInfo : AstData.GlobalFunctions)
    {
        FIrpMethodDefinition MethodDef;
        if (!ConvertMethodToMethodDef(FuncInfo, TEXT(""), MethodDef))
        {
            Errors.Add(FString::Printf(TEXT("Failed to convert global function: %s"), *FuncInfo.MethodName));
            continue;
        }

        /* 解析函数体语句 */
        if (FuncInfo.Body.Num() > 0)
        {
            ParseStatements(FuncInfo.Body, MethodDef);
        }

        OutMethodDefs.Add(MethodDef);
    }

    return Errors.Num() == 0;
}

/**
 * 提取方法体语句语义
 * 将 AST 语句列表转换为语义化的语句树
 * @param MethodInfo 方法的 AST 信息
 * @param OutBody 输出的语句信息
 * @return true 表示提取成功
 */
bool FIrMethodExtractor::ExtractMethodBody(const FAstMethodInfo& MethodInfo, FAstStatementInfo& OutBody)
{
    if (MethodInfo.Body.Num() == 0)
    {
        OutBody.StmtType = TEXT("Empty");
        OutBody.Text = TEXT("");
        return true;
    }

    /* 将方法体语句合并为根节点 */
    OutBody.StmtType = TEXT("MethodBody");
    OutBody.Text = MethodInfo.MethodName;
    OutBody.Children = MethodInfo.Body;

    return true;
}

/**
 * 获取提取错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrMethodExtractor::GetErrors() const
{
    return Errors;
}

/**
 * 将 AST 方法信息转换为 IR 方法定义
 * 映射关系：
 * - MethodName → NameStringRef（通过全局字符串表分配）
 * - ClassName → DeclaringTypeIndex（通过类型名查找）
 * - ReturnType → ReturnTypeIndex（通过类型系统查找）
 * - Parameters → ParameterTypeIndices
 * - bIsStatic → bIsStatic
 * - bIsVirtual → bIsVirtual, Slot
 * - bIsAbstract → bIsAbstract
 * - bIsConstructor → bIsCtor
 * - Body → IrCodeOffset/IrCodeSize（后续由 IR 代码生成阶段填充）
 * @param MethodInfo 方法的 AST 信息
 * @param ClassName 所属类名（空字符串表示全局函数）
 * @param OutMethodDef 输出的方法定义
 * @return true 表示转换成功
 */
bool FIrMethodExtractor::ConvertMethodToMethodDef(const FAstMethodInfo& MethodInfo,
                                                   const FString& ClassName,
                                                   FIrpMethodDefinition& OutMethodDef)
{
    /* 初始化方法定义 */
    FMemory::Memzero(&OutMethodDef, sizeof(FIrpMethodDefinition));
    OutMethodDef.MethodIndex = INDEX_NONE;
    OutMethodDef.NameStringRef = 0;
    OutMethodDef.DeclaringTypeIndex = INDEX_NONE;
    OutMethodDef.ReturnTypeIndex = INDEX_NONE;
    OutMethodDef.IrCodeOffset = INDEX_NONE;
    OutMethodDef.IrCodeSize = 0;
    OutMethodDef.LocalCount = 0;
    OutMethodDef.ParamCount = 0;
    OutMethodDef.RegCount = 0;
    OutMethodDef.Slot = -1;
    OutMethodDef.Flags = 0;

    /* 设置方法属性 */
    OutMethodDef.bIsStatic = MethodInfo.bIsStatic;
    OutMethodDef.bIsVirtual = MethodInfo.bIsVirtual;
    OutMethodDef.bIsAbstract = MethodInfo.bIsPureVirtual;
    OutMethodDef.bIsCtor = MethodInfo.bIsConstructor;

    /* 设置参数数量 */
    OutMethodDef.ParamCount = MethodInfo.Parameters.Num();

    /* 设置参数类型索引列表（索引值后续由全局类型表分配） */
    OutMethodDef.ParameterTypeIndices.Reset();
    for (int32_t i = 0; i < MethodInfo.Parameters.Num(); ++i)
    {
        OutMethodDef.ParameterTypeIndices.Add(INDEX_NONE);
    }

    /* 设置虚表槽位 */
    if (MethodInfo.bIsVirtual)
    {
        OutMethodDef.Slot = 0; /* 实际槽位由 VTableBuilder 分配 */
    }

    /* 设置方法标志 */
    if (MethodInfo.bIsStatic)
    {
        OutMethodDef.Flags |= 0x0010;
    }
    if (MethodInfo.bIsVirtual)
    {
        OutMethodDef.Flags |= 0x0040;
    }
    if (MethodInfo.bIsPureVirtual)
    {
        OutMethodDef.Flags |= 0x0080;
    }
    if (MethodInfo.bIsConstructor)
    {
        OutMethodDef.Flags |= 0x0008;
    }
    if (MethodInfo.bIsDestructor)
    {
        OutMethodDef.Flags |= 0x0004;
    }
    if (MethodInfo.bIsConst)
    {
        OutMethodDef.Flags |= 0x0100;
    }
    if (MethodInfo.bHasUFunction)
    {
        OutMethodDef.Flags |= 0x0200;
    }

    /* 设置 UFUNCTION 标记参数 */
    if (MethodInfo.bHasUFunction)
    {
        OutMethodDef.Flags |= 0x0200;
    }

    return true;
}

/**
 * 解析语句列表为语义节点
 * 遍历 AST 语句列表，根据语句类型提取语义信息，
 * 更新方法定义中的局部变量数和寄存器数
 * @param Statements 语句列表
 * @param OutMethodDef 输出的方法定义（会更新 LocalCount 和 RegCount）
 * @return true 表示解析成功
 */
bool FIrMethodExtractor::ParseStatements(const TArray<FAstStatementInfo>& Statements,
                                         FIrpMethodDefinition& OutMethodDef)
{
    int32_t LocalCount = OutMethodDef.LocalCount;
    int32_t RegCount = OutMethodDef.RegCount;

    for (const FAstStatementInfo& Stmt : Statements)
    {
        /* 根据语句类型提取语义信息 */
        if (Stmt.StmtType == TEXT("Return"))
        {
            /* 返回语句，可能需要一个临时寄存器存储返回值 */
            RegCount = FMath::Max(RegCount, LocalCount + 1);
        }
        else if (Stmt.StmtType == TEXT("If"))
        {
            /* 条件语句，条件表达式需要一个寄存器 */
            RegCount = FMath::Max(RegCount, LocalCount + 1);

            /* 递归处理 then 和 else 分支 */
            if (Stmt.Children.Num() > 0)
            {
                ParseStatements(Stmt.Children, OutMethodDef);
            }
        }
        else if (Stmt.StmtType == TEXT("For") || Stmt.StmtType == TEXT("While"))
        {
            /* 循环语句，条件表达式需要一个寄存器 */
            RegCount = FMath::Max(RegCount, LocalCount + 1);

            /* 递归处理循环体 */
            if (Stmt.Children.Num() > 0)
            {
                ParseStatements(Stmt.Children, OutMethodDef);
            }
        }
        else if (Stmt.StmtType == TEXT("Expr"))
        {
            /* 表达式语句，可能需要临时寄存器 */
            RegCount = FMath::Max(RegCount, LocalCount + 2);
        }
        else if (Stmt.StmtType == TEXT("Block"))
        {
            /* 代码块，递归处理子语句 */
            if (Stmt.Children.Num() > 0)
            {
                ParseStatements(Stmt.Children, OutMethodDef);
            }
        }
        else if (Stmt.StmtType == TEXT("Decl"))
        {
            /* 声明语句，增加局部变量计数 */
            ++LocalCount;
            RegCount = FMath::Max(RegCount, LocalCount);
        }
    }

    /* 更新方法定义 */
    OutMethodDef.LocalCount = LocalCount;
    OutMethodDef.RegCount = RegCount;

    return true;
}
