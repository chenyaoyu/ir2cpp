#include "AstVisitor.h"

/**
 * 构造函数 
 */
FIrAstVisitor::FIrAstVisitor()
{
}

/**
 * 析构函数 
 */
FIrAstVisitor::~FIrAstVisitor()
{
}

/**
 * 访问 AST 数据，提取类型/方法/字段信息
 * 遍历 FAstData 中的所有类定义和全局函数，
 * 对每个类调用 ProcessClass 处理其方法和字段，
 * 对每个全局函数调用 ProcessMethod 处理
 * @param InAstData 输入的 AST 数据
 * @return true 表示访问成功
 */
bool FIrAstVisitor::Visit(const FAstData& InAstData)
{
    ProcessedClasses.Reset();
    ProcessedFunctions.Reset();

    /* 处理所有类定义 */
    for (const FAstClassInfo& ClassInfo : InAstData.Classes)
    {
        ProcessClass(ClassInfo);
    }

    /* 处理所有全局函数 */
    for (const FAstMethodInfo& FuncInfo : InAstData.GlobalFunctions)
    {
        ProcessMethod(FuncInfo, TEXT(""));
    }

    return true;
}

/**
 * 获取提取的类信息列表
 * @return 类信息列表的常引用
 */
const TArray<FAstClassInfo>& FIrAstVisitor::GetClasses() const
{
    return ProcessedClasses;
}

/**
 * 获取提取的全局函数列表
 * @return 全局函数列表的常引用
 */
const TArray<FAstMethodInfo>& FIrAstVisitor::GetGlobalFunctions() const
{
    return ProcessedFunctions;
}

/**
 * 处理类定义
 * 将类信息添加到处理结果列表，并处理其所有方法和字段
 * @param ClassInfo 类定义信息
 */
void FIrAstVisitor::ProcessClass(const FAstClassInfo& ClassInfo)
{
    /* 将类信息添加到处理结果 */
    ProcessedClasses.Add(ClassInfo);

    /* 处理类中的所有方法 */
    for (const FAstMethodInfo& MethodInfo : ClassInfo.Methods)
    {
        ProcessMethod(MethodInfo, ClassInfo.ClassName);
    }

    /* 处理类中的所有字段 */
    for (const FAstFieldInfo& FieldInfo : ClassInfo.Fields)
    {
        ProcessField(FieldInfo, ClassInfo.ClassName);
    }
}

/**
 * 处理方法定义
 * 对方法信息进行验证和规范化处理：
 * 1. 验证方法名非空
 * 2. 规范化访问级别（默认为 private）
 * 3. 对全局函数添加到全局函数列表
 * @param MethodInfo 方法定义信息
 * @param ClassName 所属类名（空字符串表示全局函数）
 */
void FIrAstVisitor::ProcessMethod(const FAstMethodInfo& MethodInfo, const FString& ClassName)
{
    /* 验证方法名 */
    if (MethodInfo.MethodName.IsEmpty())
    {
        return;
    }

    /* 规范化访问级别 */
    FAstMethodInfo ProcessedMethod = MethodInfo;
    if (ProcessedMethod.AccessLevel.IsEmpty())
    {
        ProcessedMethod.AccessLevel = ClassName.IsEmpty() ? TEXT("public") : TEXT("private");
    }

    /* 全局函数添加到全局函数列表 */
    if (ClassName.IsEmpty())
    {
        ProcessedFunctions.Add(ProcessedMethod);
    }
}

/**
 * 处理字段定义
 * 对字段信息进行验证和规范化处理：
 * 1. 验证字段名非空
 * 2. 验证字段类型非空
 * 3. 规范化访问级别（默认为 private）
 * @param FieldInfo 字段定义信息
 * @param ClassName 所属类名
 */
void FIrAstVisitor::ProcessField(const FAstFieldInfo& FieldInfo, const FString& ClassName)
{
    /* 验证字段名和类型 */
    if (FieldInfo.FieldName.IsEmpty() || FieldInfo.FieldType.IsEmpty())
    {
        return;
    }

    /* 规范化访问级别 */
    FAstFieldInfo ProcessedField = FieldInfo;
    if (ProcessedField.AccessLevel.IsEmpty())
    {
        ProcessedField.AccessLevel = TEXT("private");
    }

    /* 更新所属类中的字段信息 */
    for (FAstClassInfo& Class : ProcessedClasses)
    {
        if (Class.ClassName == ClassName)
        {
            /* 查找并更新对应字段 */
            for (FAstFieldInfo& Field : Class.Fields)
            {
                if (Field.FieldName == ProcessedField.FieldName)
                {
                    Field.AccessLevel = ProcessedField.AccessLevel;
                    break;
                }
            }
            break;
        }
    }
}
