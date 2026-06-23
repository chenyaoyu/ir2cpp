#pragma once

#include "CoreMinimal.h"

/**
 * Clang AST 解析器配置 
 */
struct FClangParserConfig
{
    /** 要解析的源文件路径列表 */
    TArray<FString> SourceFiles;
    /** 头文件搜索路径列表 */
    TArray<FString> IncludePaths;
    /** 预处理器宏定义列表 */
    TArray<FString> PreprocessorDefs;
    /** Clang 参数列表（传递给 clang tooling） */
    TArray<FString> ClangArgs;
    /** 是否启用详细日志 */
    bool bVerboseLogging = false;
};

/**
 * Clang/LibTooling AST 解析器
 * 将 C++ 源码解析为 AST，提取类型/方法/字段定义 
 */
class IR2CPP_API FIrClangParser
{
public:
    FIrClangParser();
    ~FIrClangParser();

    /** 初始化解析器（配置 Clang 参数） */
    bool Initialize(const FClangParserConfig& Config);
    /** 关闭解析器 */
    void Shutdown();

    /** 解析所有配置的源文件 */
    bool ParseAll();

    /** 获取解析后的 AST 数据 */
    const struct FAstData& GetAstData() const;

    /** 获取解析错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 解析器配置 */
    FClangParserConfig ParserConfig;
    /** AST 数据 */
    FAstData* AstData;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 是否已初始化 */
    bool bInitialized = false;

    /** 解析单个源文件，提取类/方法/字段/宏信息 */
    bool ParseFile(const FString& FilePath);
    /** 解析类声明行，提取类名、基类、访问修饰符 */
    bool ParseClassDeclaration(const FString& Line, FAstClassInfo& OutClass);
    /** 解析方法声明行，提取返回类型、方法名、参数列表、修饰符 */
    bool ParseMethodDeclaration(const FString& Line, FAstMethodInfo& OutMethod);
    /** 解析字段声明行，提取类型、名称、修饰符 */
    bool ParseFieldDeclaration(const FString& Line, FAstFieldInfo& OutField);
    /** 提取方法体文本（基于大括号匹配） */
    bool ParseMethodBody(const FString& Source, int32_t StartPos, FString& OutBody);
    /** 解析 UE 反射宏（UCLASS/UFUNCTION/UPROPERTY/UPARAM） */
    void ParseUnrealMacros(const FString& Line, FAstClassInfo& OutClass);
    /** 解析 UE 反射宏到方法信息 */
    void ParseUnrealMethodMacros(const FString& Line, FAstMethodInfo& OutMethod);
    /** 解析 UE 反射宏到字段信息 */
    void ParseUnrealFieldMacros(const FString& Line, FAstFieldInfo& OutField);
    /** 将语句文本转换为 AST 语句节点 */
    void TokenizeStatement(const FString& StmtText, FAstStatementInfo& OutStmt);
    /** 从宏标记文本中提取键值参数（如 UCLASS(ClassGroup=Custom)） */
    void ParseMacroParams(const FString& MacroText, TMap<FString, FString>& OutParams);
    /** 跳过空白和注释，返回下一个有效位置 */
    int32_t SkipWhitespaceAndComments(const FString& Source, int32_t Pos);
    /** 判断字符是否为 C++ 标识符字符 */
    static bool IsIdentifierChar(TCHAR Ch);
    /** 提取标识符（从指定位置开始） */
    FString ExtractIdentifier(const FString& Source, int32_t& InOutPos);
    /** 当前正在解析的类的访问级别 */
    FString CurrentAccessLevel;
    /** 当前正在解析的类指针（用于将方法/字段关联到类） */
    FAstClassInfo* CurrentClass = nullptr;
};
