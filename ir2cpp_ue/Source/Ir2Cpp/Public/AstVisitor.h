#pragma once

#include "CoreMinimal.h"

/**
 * AST 类定义信息 
 */
struct FAstClassInfo
{
    /** 类名 */
    FString ClassName;
    /** 命名空间 */
    FString Namespace;
    /** 父类名 */
    FString ParentClassName;
    /** 是否为结构体 */
    bool bIsStruct = false;
    /** 是否为抽象类 */
    bool bIsAbstract = false;
    /** 是否有 UCLASS 标记 */
    bool bHasUClass = false;
    /** UCLASS 标记参数 */
    TMap<FString, FString> UClassParams;
    /** 字段列表 */
    TArray<struct FAstFieldInfo> Fields;
    /** 方法列表 */
    TArray<struct FAstMethodInfo> Methods;
    /** 模板参数列表 */
    TArray<FString> TemplateParams;
};

/**
 * AST 方法信息 
 */
struct FAstMethodInfo
{
    /** 方法名 */
    FString MethodName;
    /** 返回类型 */
    FString ReturnType;
    /** 参数列表（类型 名字） */
    TArray<TPair<FString, FString>> Parameters;
    /** 是否为静态方法 */
    bool bIsStatic = false;
    /** 是否为虚方法 */
    bool bIsVirtual = false;
    /** 是否为纯虚方法 */
    bool bIsPureVirtual = false;
    /** 是否为常量方法 */
    bool bIsConst = false;
    /** 是否有 UFUNCTION 标记 */
    bool bHasUFunction = false;
    /** UFUNCTION 标记参数 */
    TMap<FString, FString> UFunctionParams;
    /** 是否为构造函数 */
    bool bIsConstructor = false;
    /** 是否为析构函数 */
    bool bIsDestructor = false;
    /** 访问级别（public/protected/private） */
    FString AccessLevel;
    /** 方法体语句列表（简化表示） */
    TArray<struct FAstStatementInfo> Body;
};

/**
 * AST 字段信息 
 */
struct FAstFieldInfo
{
    /** 字段名 */
    FString FieldName;
    /** 字段类型 */
    FString FieldType;
    /** 是否为静态字段 */
    bool bIsStatic = false;
    /** 是否有 UPROPERTY 标记 */
    bool bHasUProperty = false;
    /** UPROPERTY 标记参数 */
    TMap<FString, FString> UPropertyParams;
    /** 访问级别 */
    FString AccessLevel;
    /** 偏移量（待计算） */
    int32_t Offset = -1;
};

/**
 * AST 语句信息（简化表示） 
 */
struct FAstStatementInfo
{
    /** 语句类型（Return/If/For/While/Expr/Block 等） */
    FString StmtType;
    /** 语句文本 */
    FString Text;
    /** 子语句列表 */
    TArray<FAstStatementInfo> Children;
};

/**
 * AST 数据，包含所有解析结果 
 */
struct FAstData
{
    /** 所有类定义 */
    TArray<FAstClassInfo> Classes;
    /** 所有全局函数定义 */
    TArray<FAstMethodInfo> GlobalFunctions;
    /** 所有枚举定义 */
    TArray<FString> Enums;
    /** 源文件列表 */
    TArray<FString> SourceFiles;
};

/**
 * AST 访问器
 * 遍历 Clang AST 提取类定义、方法定义、字段定义 
 */
class IR2CPP_API FIrAstVisitor
{
public:
    FIrAstVisitor();
    ~FIrAstVisitor();

    /** 访问 AST 数据，提取类型/方法/字段信息 */
    bool Visit(const FAstData& InAstData);

    /** 获取提取的类信息列表 */
    const TArray<FAstClassInfo>& GetClasses() const;

    /** 获取提取的全局函数列表 */
    const TArray<FAstMethodInfo>& GetGlobalFunctions() const;

private:
    /** 处理类定义 */
    void ProcessClass(const FAstClassInfo& ClassInfo);
    /** 处理方法定义 */
    void ProcessMethod(const FAstMethodInfo& MethodInfo, const FString& ClassName);
    /** 处理字段定义 */
    void ProcessField(const FAstFieldInfo& FieldInfo, const FString& ClassName);

    /** 提取的类信息 */
    TArray<FAstClassInfo> ProcessedClasses;
    /** 提取的全局函数 */
    TArray<FAstMethodInfo> ProcessedFunctions;
};
