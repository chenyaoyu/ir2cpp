#pragma once

#include "CoreMinimal.h"
#include "AstVisitor.h"

/**
 * 词法单元类型枚举 
 * 标识 C++ 源码中不同种类的词法单元 
 */
enum class EStmtTokenType : uint8
{
    /** 标识符（变量名、函数名、类型名等） */
    Identifier,
    /** 整数字面量（十进制/十六进制/八进制/二进制） */
    IntLiteral,
    /** 浮点数字面量 */
    FloatLiteral,
    /** 字符串字面量 */
    StringLiteral,
    /** 字符字面量 */
    CharLiteral,
    /** 运算符（+、-、*、/、==、!= 等） */
    Operator,
    /** 标点符号（括号、分号、逗号等） */
    Punctuation,
    /** 文本结束 */
    EndOfInput
};

/**
 * 词法单元结构体 
 * 保存词法单元的类型、文本值和源码位置 
 */
struct FStmtToken
{
    /** 词法单元类型 */
    EStmtTokenType Type = EStmtTokenType::EndOfInput;
    /** 词法单元文本 */
    FString Text;
    /** 源码起始位置 */
    int32 Position = 0;

    /** 默认构造函数 */
    FStmtToken() = default;

    /**
     * 带参构造函数 
     * @param InType 词法单元类型 
     * @param InText 词法单元文本 
     * @param InPos 源码位置 
     */
    FStmtToken(EStmtTokenType InType, const FString& InText, int32 InPos)
        : Type(InType), Text(InText), Position(InPos) {}
};

/**
 * C++ 语句解析器 
 * 将 C++ 方法体文本解析为结构化 AST 语句树（FAstStatementInfo），
 * 生成 IrGenerator 可识别的 StmtType 值，如 BinaryOp、LdLoc、Call、Assign 等。
 * 支持完整的运算符优先级、控制流语句、UE 特有模式（TArray、TSharedPtr、SpawnActor 等） 
 */
class IR2CPP_API FIrStatementParser
{
public:
    /** 构造函数 */
    FIrStatementParser();

    /** 析构函数 */
    ~FIrStatementParser();

    /**
     * 解析方法体文本为语句列表 
     * @param BodyText 方法体源码文本（不含外层大括号）
     * @param OutStatements 输出的语句列表 
     * @return true 表示解析成功 
     */
    bool ParseMethodBody(const FString& BodyText, TArray<FAstStatementInfo>& OutStatements);

    /**
     * 解析单个表达式文本 
     * @param ExprText 表达式源码文本 
     * @param OutExpr 输出的表达式 AST 节点 
     * @return true 表示解析成功 
     */
    bool ParseExpression(const FString& ExprText, FAstStatementInfo& OutExpr);

    /**
     * 获取解析错误信息 
     * @return 错误信息列表的常引用 
     */
    const TArray<FString>& GetErrors() const;

    /**
     * 设置当前类名（用于识别 this、成员访问等）
     * @param ClassName 类名 
     */
    void SetCurrentClass(const FString& ClassName);

    /**
     * 设置当前方法信息（用于识别参数引用等）
     * @param MethodInfo 方法信息指针 
     */
    void SetCurrentMethod(const FAstMethodInfo* MethodInfo);

    /**
     * 设置已知类型名集合（用于区分类型名和标识符）
     * @param TypeNames 类型名集合 
     */
    void SetKnownTypes(const TSet<FString>& TypeNames);

    /**
     * 设置已知字段及其类型（用于识别字段访问）
     * @param FieldTypes 字段名到类型的映射 
     */
    void SetKnownFields(const TMap<FString, FString>& FieldTypes);

    /**
     * 设置已知局部变量及其索引（用于生成 LdLoc/StLoc）
     * @param LocalIndices 局部变量名到索引的映射 
     */
    void SetKnownLocals(const TMap<FString, int32>& LocalIndices);

    /**
     * 设置已知参数及其索引（用于生成 LdArg/StArg）
     * @param ParamIndices 参数名到索引的映射 
     */
    void SetKnownParams(const TMap<FString, int32>& ParamIndices);

private:
    /**
     * 词法分析：将源码文本拆分为词法单元列表 
     * @param Source 源码文本 
     * @return 词法单元数组 
     */
    TArray<FStmtToken> Tokenize(const FString& Source);

    /**
     * 词法分析：扫描一个词法单元 
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数）
     * @return 扫描到的词法单元 
     */
    FStmtToken ScanToken(const FString& Source, int32& Pos);

    /**
     * 词法分析：扫描字符串字面量 
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数，指向开引号之后）
     * @return 字符串字面量词法单元 
     */
    FStmtToken ScanStringLiteral(const FString& Source, int32& Pos);

    /**
     * 词法分析：扫描字符字面量 
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数，指向开头单引号之后）
     * @return 字符字面量词法单元 
     */
    FStmtToken ScanCharLiteral(const FString& Source, int32& Pos);

    /**
     * 词法分析：扫描数字字面量（整数或浮点数）
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数）
     * @return 数字字面量词法单元 
     */
    FStmtToken ScanNumber(const FString& Source, int32& Pos);

    /**
     * 词法分析：扫描标识符或关键字 
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数）
     * @return 标识符词法单元 
     */
    FStmtToken ScanIdentifier(const FString& Source, int32& Pos);

    /**
     * 词法分析：扫描预处理指令（跳过整行）
     * @param Source 源码文本 
     * @param Pos 当前位置（输入输出参数）
     */
    void SkipPreprocessorDirective(const FString& Source, int32& Pos);

    /**
     * 判断字符是否为 C++ 标识符起始字符 
     * @param Ch 待判断字符 
     * @return true 表示为标识符起始字符 
     */
    static bool IsIdentifierStartChar(TCHAR Ch);

    /**
     * 判断字符是否为 C++ 标识符字符 
     * @param Ch 待判断字符 
     * @return true 表示为标识符字符 
     */
    static bool IsIdentifierChar(TCHAR Ch);

    /**
     * 判断字符是否为十六进制数字 
     * @param Ch 待判断字符 
     * @return true 表示为十六进制数字 
     */
    static bool IsHexDigit(TCHAR Ch);

    // ===== 表达式解析（运算符优先级递归下降） =====

    /**
     * 解析逗号表达式 
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseCommaExpression();

    /**
     * 解析赋值表达式 
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseAssignmentExpression();

    /**
     * 解析三元条件表达式（?:）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseTernaryExpression();

    /**
     * 解析逻辑或表达式（||）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseLogicalOrExpression();

    /**
     * 解析逻辑与表达式（&&）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseLogicalAndExpression();

    /**
     * 解析按位或表达式（|）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseBitwiseOrExpression();

    /**
     * 解析按位异或表达式（^）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseBitwiseXorExpression();

    /**
     * 解析按位与表达式（&）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseBitwiseAndExpression();

    /**
     * 解析相等比较表达式（==、!=）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseEqualityExpression();

    /**
     * 解析关系比较表达式（<、>、<=、>=）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseRelationalExpression();

    /**
     * 解析移位表达式（<<、>>）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseShiftExpression();

    /**
     * 解析加法表达式（+、-）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseAdditiveExpression();

    /**
     * 解析乘法表达式（*、/、%）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseMultiplicativeExpression();

    /**
     * 解析一元表达式（!、-、~、*、&、++、--、cast、sizeof、new）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParseUnaryExpression();

    /**
     * 解析后缀表达式（成员访问、数组下标、函数调用、后缀++/--）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParsePostfixExpression();

    /**
     * 解析基本表达式（字面量、标识符、括号表达式）
     * @return 表达式 AST 节点 
     */
    FAstStatementInfo ParsePrimaryExpression();

    // ===== 语句解析 =====

    /**
     * 解析语句列表（直到遇到右大括号或文本结束）
     * @return 语句列表 
     */
    TArray<FAstStatementInfo> ParseStatementList();

    /**
     * 解析单条语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseStatement();

    /**
     * 解析表达式语句（expr;）
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseExpressionStatement();

    /**
     * 解析声明语句（Type name = expr;）
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseDeclarationStatement();

    /**
     * 解析 if/else 语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseIfStatement();

    /**
     * 解析 for 循环语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseForStatement();

    /**
     * 解析 while 循环语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseWhileStatement();

    /**
     * 解析 do-while 循环语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseDoWhileStatement();

    /**
     * 解析 switch 语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseSwitchStatement();

    /**
     * 解析 try-catch 语句 
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseTryStatement();

    /**
     * 解析复合语句（代码块 { ... }）
     * @return 语句 AST 节点 
     */
    FAstStatementInfo ParseCompoundStatement();

    // ===== 辅助方法 =====

    /**
     * 解析函数调用参数列表 
     * @param OutArgs 输出参数表达式列表 
     */
    void ParseArgumentList(TArray<FAstStatementInfo>& OutArgs);

    /**
     * 解析类型名（支持模板、命名空间限定、指针/引用修饰符）
     * @return 类型名字符串 
     */
    FString ParseTypeName();

    /**
     * 解析带模板参数的标识符（如 TArray<int32>、TMap<FString, int32>）
     * @return 完整标识符（含模板参数）
     */
    FString ParseTemplateIdentifier();

    /**
     * 尝试将标识符解析为已知变量/参数/字段的引用 
     * @param Identifier 标识符名称 
     * @param OutStmt 输出 AST 节点 
     * @return true 表示成功解析为已知引用 
     */
    bool TryResolveIdentifier(const FString& Identifier, FAstStatementInfo& OutStmt);

    /**
     * 识别 UE 特有模式并生成对应 AST 节点 
     * @param Expr 已解析的基础表达式 
     * @param MethodName 方法名 
     * @return 如果匹配 UE 模式则返回转换后的表达式，否则返回原表达式 
     */
    FAstStatementInfo TryParseUnrealPattern(const FAstStatementInfo& Expr, const FString& MethodName);

    /**
     * 判断当前词法单元是否为类型名 
     * @return true 表示当前词法单元为类型名 
     */
    bool IsTypeName() const;

    /**
     * 判断当前词法单元是否为类型修饰符（const、static、mutable 等）
     * @return true 表示当前词法单元为类型修饰符 
     */
    bool IsTypeModifier() const;

    /**
     * 判断当前位置是否为声明语句的起始 
     * @return true 表示当前位置是声明语句的起始 
     */
    bool IsDeclarationStart();

    // ===== 词法单元访问辅助 =====

    /**
     * 获取当前词法单元 
     * @return 当前词法单元的常引用 
     */
    const FStmtToken& CurrentToken() const;

    /**
     * 前进到下一个词法单元 
     */
    void AdvanceToken();

    /**
     * 查看下一个词法单元（不前进位置）
     * @return 下一个词法单元的常引用 
     */
    const FStmtToken& PeekToken() const;

    /**
     * 判断当前词法单元是否为指定类型和文本 
     * @param Type 期望的词法单元类型 
     * @param Text 期望的词法单元文本 
     * @return true 表示匹配 
     */
    bool MatchToken(EStmtTokenType Type, const FString& Text) const;

    /**
     * 如果当前词法单元匹配则前进，否则记录错误 
     * @param Type 期望的词法单元类型 
     * @param Text 期望的词法单元文本 
     * @return true 表示匹配成功并已前进 
     */
    bool ExpectToken(EStmtTokenType Type, const FString& Text);

    /**
     * 判断是否到达文本结束 
     * @return true 表示已到达文本结束 
     */
    bool IsAtEnd() const;

    /**
     * 记录解析错误 
     * @param Message 错误信息 
     */
    void AddError(const FString& Message);

    // ===== 成员变量 =====

    /** 词法单元列表 */
    TArray<FStmtToken> Tokens;
    /** 当前词法单元索引 */
    int32 TokenIndex = 0;
    /** 解析错误列表 */
    TArray<FString> Errors;
    /** 当前类名 */
    FString CurrentClassName;
    /** 当前方法信息指针 */
    const FAstMethodInfo* CurrentMethodInfo = nullptr;
    /** 已知类型名集合 */
    TSet<FString> KnownTypes;
    /** 已知字段名到类型的映射 */
    TMap<FString, FString> KnownFields;
    /** 已知局部变量名到索引的映射 */
    TMap<FString, int32> KnownLocals;
    /** 已知参数名到索引的映射 */
    TMap<FString, int32> KnownParams;
    /** 局部变量计数器（用于自动分配新局部变量索引） */
    int32 LocalCounter = 0;
    /** C++ 内建类型名集合（用于声明语句识别） */
    static TSet<FString>& GetBuiltinTypes();
    /** C++ 类型修饰符集合 */
    static TSet<FString>& GetTypeModifiers();
    /** C++ 声明修饰符集合 */
    static TSet<FString>& GetDeclModifiers();
};
