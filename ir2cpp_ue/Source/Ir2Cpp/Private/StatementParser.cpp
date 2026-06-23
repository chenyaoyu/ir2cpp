#include "StatementParser.h"

/**
 * 获取内建类型名集合（延迟初始化单例）
 * 包含 C++ 基本类型和 UE 常用类型别名 
 */
TSet<FString>& FIrStatementParser::GetBuiltinTypes()
{
    static TSet<FString> Instance;
    if (Instance.Num() == 0)
    {
        Instance.Add(TEXT("void"));
        Instance.Add(TEXT("bool"));
        Instance.Add(TEXT("char"));
        Instance.Add(TEXT("short"));
        Instance.Add(TEXT("int"));
        Instance.Add(TEXT("long"));
        Instance.Add(TEXT("float"));
        Instance.Add(TEXT("double"));
        Instance.Add(TEXT("unsigned"));
        Instance.Add(TEXT("signed"));
        Instance.Add(TEXT("int8_t"));
        Instance.Add(TEXT("int16_t"));
        Instance.Add(TEXT("int32_t"));
        Instance.Add(TEXT("int64_t"));
        Instance.Add(TEXT("uint8_t"));
        Instance.Add(TEXT("uint16_t"));
        Instance.Add(TEXT("uint32_t"));
        Instance.Add(TEXT("uint64_t"));
        Instance.Add(TEXT("size_t"));
        Instance.Add(TEXT("ptrdiff_t"));
        Instance.Add(TEXT("intptr_t"));
        Instance.Add(TEXT("uintptr_t"));
        Instance.Add(TEXT("int8"));
        Instance.Add(TEXT("int16"));
        Instance.Add(TEXT("int32"));
        Instance.Add(TEXT("int64"));
        Instance.Add(TEXT("uint8"));
        Instance.Add(TEXT("uint16"));
        Instance.Add(TEXT("uint32"));
        Instance.Add(TEXT("uint64"));
        Instance.Add(TEXT("FString"));
        Instance.Add(TEXT("FName"));
        Instance.Add(TEXT("FText"));
        Instance.Add(TEXT("FVector"));
        Instance.Add(TEXT("FRotator"));
        Instance.Add(TEXT("FTransform"));
        Instance.Add(TEXT("FColor"));
        Instance.Add(TEXT("FLinearColor"));
        Instance.Add(TEXT("FVector2D"));
        Instance.Add(TEXT("FVector4"));
        Instance.Add(TEXT("FQuat"));
        Instance.Add(TEXT("FMatrix"));
        Instance.Add(TEXT("FBox"));
        Instance.Add(TEXT("FRange"));
        Instance.Add(TEXT("FGuid"));
        Instance.Add(TEXT("FDateTime"));
        Instance.Add(TEXT("FTimespan"));
        Instance.Add(TEXT("FDelegate"));
        Instance.Add(TEXT("FWeakObjectPtr"));
        Instance.Add(TEXT("TArray"));
        Instance.Add(TEXT("TMap"));
        Instance.Add(TEXT("TSet"));
        Instance.Add(TEXT("TSharedPtr"));
        Instance.Add(TEXT("TUniquePtr"));
        Instance.Add(TEXT("TWeakPtr"));
        Instance.Add(TEXT("TFunction"));
        Instance.Add(TEXT("TSubclassOf"));
        Instance.Add(TEXT("TSoftObjectPtr"));
        Instance.Add(TEXT("TSoftClassPtr"));
        Instance.Add(TEXT("TLazyObjectPtr"));
        Instance.Add(TEXT("TScriptInterface"));
        Instance.Add(TEXT("AActor"));
        Instance.Add(TEXT("UObject"));
        Instance.Add(TEXT("UActorComponent"));
        Instance.Add(TEXT("USceneComponent"));
        Instance.Add(TEXT("UWorld"));
        Instance.Add(TEXT("UGameInstance"));
        Instance.Add(TEXT("auto"));
        Instance.Add(TEXT("wchar_t"));
        Instance.Add(TEXT("char16_t"));
        Instance.Add(TEXT("char32_t"));
        Instance.Add(TEXT("std::string"));
        Instance.Add(TEXT("std::wstring"));
    }
    return Instance;
}

/**
 * 获取类型修饰符集合（延迟初始化单例）
 * 包含 const、static、mutable 等 
 */
TSet<FString>& FIrStatementParser::GetTypeModifiers()
{
    static TSet<FString> Instance;
    if (Instance.Num() == 0)
    {
        Instance.Add(TEXT("const"));
        Instance.Add(TEXT("static"));
        Instance.Add(TEXT("mutable"));
        Instance.Add(TEXT("volatile"));
        Instance.Add(TEXT("constexpr"));
        Instance.Add(TEXT("register"));
        Instance.Add(TEXT("extern"));
        Instance.Add(TEXT("inline"));
        Instance.Add(TEXT("virtual"));
        Instance.Add(TEXT("explicit"));
        Instance.Add(TEXT("friend"));
    }
    return Instance;
}

/**
 * 获取声明修饰符集合（延迟初始化单例）
 * 包含可能出现在声明语句开头的修饰符 
 */
TSet<FString>& FIrStatementParser::GetDeclModifiers()
{
    static TSet<FString> Instance;
    if (Instance.Num() == 0)
    {
        Instance.Add(TEXT("const"));
        Instance.Add(TEXT("static"));
        Instance.Add(TEXT("mutable"));
        Instance.Add(TEXT("volatile"));
        Instance.Add(TEXT("constexpr"));
        Instance.Add(TEXT("register"));
        Instance.Add(TEXT("extern"));
        Instance.Add(TEXT("FORCEINLINE"));
        Instance.Add(TEXT("inline"));
    }
    return Instance;
}

/**
 * 构造函数，初始化成员 
 */
FIrStatementParser::FIrStatementParser()
    : TokenIndex(0)
    , CurrentMethodInfo(nullptr)
    , LocalCounter(0)
{
}

/**
 * 析构函数 
 */
FIrStatementParser::~FIrStatementParser()
{
}

/**
 * 解析方法体文本为语句列表 
 * 先进行词法分析，然后逐条解析语句 
 * @param BodyText 方法体源码文本（不含外层大括号）
 * @param OutStatements 输出的语句列表 
 * @return true 表示解析成功 
 */
bool FIrStatementParser::ParseMethodBody(const FString& BodyText, TArray<FAstStatementInfo>& OutStatements)
{
    Errors.Reset();
    TokenIndex = 0;

    /* 词法分析 */
    Tokens = Tokenize(BodyText);
    if (Tokens.Num() == 0)
    {
        return true;
    }

    /* 逐条解析语句 */
    OutStatements = ParseStatementList();

    return Errors.Num() == 0;
}

/**
 * 解析单个表达式文本 
 * @param ExprText 表达式源码文本 
 * @param OutExpr 输出的表达式 AST 节点 
 * @return true 表示解析成功 
 */
bool FIrStatementParser::ParseExpression(const FString& ExprText, FAstStatementInfo& OutExpr)
{
    Errors.Reset();
    TokenIndex = 0;

    /* 词法分析 */
    Tokens = Tokenize(ExprText);
    if (Tokens.Num() == 0)
    {
        OutExpr.StmtType = TEXT("Empty");
        return true;
    }

    /* 解析赋值表达式（最高优先级） */
    OutExpr = ParseAssignmentExpression();

    return Errors.Num() == 0;
}

/**
 * 获取解析错误信息 
 * @return 错误信息列表的常引用 
 */
const TArray<FString>& FIrStatementParser::GetErrors() const
{
    return Errors;
}

/**
 * 设置当前类名 
 * @param ClassName 类名 
 */
void FIrStatementParser::SetCurrentClass(const FString& ClassName)
{
    CurrentClassName = ClassName;
}

/**
 * 设置当前方法信息 
 * @param MethodInfo 方法信息指针 
 */
void FIrStatementParser::SetCurrentMethod(const FAstMethodInfo* MethodInfo)
{
    CurrentMethodInfo = MethodInfo;
}

/**
 * 设置已知类型名集合 
 * @param TypeNames 类型名集合 
 */
void FIrStatementParser::SetKnownTypes(const TSet<FString>& TypeNames)
{
    KnownTypes = TypeNames;
}

/**
 * 设置已知字段及其类型 
 * @param FieldTypes 字段名到类型的映射 
 */
void FIrStatementParser::SetKnownFields(const TMap<FString, FString>& FieldTypes)
{
    KnownFields = FieldTypes;
}

/**
 * 设置已知局部变量及其索引 
 * @param LocalIndices 局部变量名到索引的映射 
 */
void FIrStatementParser::SetKnownLocals(const TMap<FString, int32>& LocalIndices)
{
    KnownLocals = LocalIndices;
    /* 更新局部变量计数器 */
    int32 MaxIdx = 0;
    for (const auto& Pair : LocalIndices)
    {
        if (Pair.Value > MaxIdx)
        {
            MaxIdx = Pair.Value;
        }
    }
    LocalCounter = MaxIdx + 1;
}

/**
 * 设置已知参数及其索引 
 * @param ParamIndices 参数名到索引的映射 
 */
void FIrStatementParser::SetKnownParams(const TMap<FString, int32>& ParamIndices)
{
    KnownParams = ParamIndices;
}

// ===== 词法分析实现 =====

/**
 * 将源码文本拆分为词法单元列表 
 * 逐个扫描词法单元，跳过空白和注释 
 * @param Source 源码文本 
 * @return 词法单元数组 
 */
TArray<FStmtToken> FIrStatementParser::Tokenize(const FString& Source)
{
    TArray<FStmtToken> Result;
    int32 Pos = 0;
    int32 Len = Source.Len();

    while (Pos < Len)
    {
        TCHAR Ch = Source[Pos];

        /* 跳过空白字符 */
        if (Ch == TEXT(' ') || Ch == TEXT('\t') || Ch == TEXT('\r') || Ch == TEXT('\n'))
        {
            Pos++;
            continue;
        }

        /* 跳过单行注释 */
        if (Pos + 1 < Len && Source[Pos] == TEXT('/') && Source[Pos + 1] == TEXT('/'))
        {
            Pos += 2;
            while (Pos < Len && Source[Pos] != TEXT('\n'))
            {
                Pos++;
            }
            continue;
        }

        /* 跳过多行注释 */
        if (Pos + 1 < Len && Source[Pos] == TEXT('/') && Source[Pos + 1] == TEXT('*'))
        {
            Pos += 2;
            while (Pos + 1 < Len)
            {
                if (Source[Pos] == TEXT('*') && Source[Pos + 1] == TEXT('/'))
                {
                    Pos += 2;
                    break;
                }
                Pos++;
            }
            continue;
        }

        /* 跳过预处理指令 */
        if (Ch == TEXT('#'))
        {
            SkipPreprocessorDirective(Source, Pos);
            continue;
        }

        /* 扫描词法单元 */
        FStmtToken Token = ScanToken(Source, Pos);
        if (Token.Type != EStmtTokenType::EndOfInput)
        {
            Result.Add(Token);
        }
    }

    /* 添加结束标记 */
    Result.Add(FStmtToken(EStmtTokenType::EndOfInput, TEXT(""), Source.Len()));
    return Result;
}

/**
 * 扫描一个词法单元 
 * 根据首字符判断词法单元类型并扫描完整内容 
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数）
 * @return 扫描到的词法单元 
 */
FStmtToken FIrStatementParser::ScanToken(const FString& Source, int32& Pos)
{
    int32 StartPos = Pos;
    TCHAR Ch = Source[Pos];

    /* 字符串字面量 */
    if (Ch == TEXT('"'))
    {
        Pos++; /* 跳过开引号 */
        return ScanStringLiteral(Source, Pos);
    }

    /* UE 宏字符串 TEXT("...") 中的字符串 */
    /* 注意：TEXT 宏在标识符阶段处理，此处只处理引号部分 */

    /* 字符字面量 */
    if (Ch == TEXT('\''))
    {
        Pos++; /* 跳过开头单引号 */
        return ScanCharLiteral(Source, Pos);
    }

    /* 数字字面量 */
    if (FChar::IsDigit(Ch) || (Ch == TEXT('.') && Pos + 1 < Source.Len() && FChar::IsDigit(Source[Pos + 1])))
    {
        return ScanNumber(Source, Pos);
    }

    /* 标识符或关键字 */
    if (IsIdentifierStartChar(Ch))
    {
        return ScanIdentifier(Source, Pos);
    }

    /* 运算符和标点符号 */
    /* 多字符运算符优先匹配 */
    if (Pos + 2 < Source.Len())
    {
        FString ThreeChar = Source.Mid(Pos, 3);
        if (ThreeChar == TEXT("<<=") || ThreeChar == TEXT(">>=") || ThreeChar == TEXT("..."))
        {
            FStmtToken Token(EStmtTokenType::Operator, ThreeChar, StartPos);
            Pos += 3;
            return Token;
        }
    }

    if (Pos + 1 < Source.Len())
    {
        FString TwoChar = Source.Mid(Pos, 2);
        if (TwoChar == TEXT("==") || TwoChar == TEXT("!=") || TwoChar == TEXT("<=")
            || TwoChar == TEXT(">=") || TwoChar == TEXT("&&") || TwoChar == TEXT("||")
            || TwoChar == TEXT("<<") || TwoChar == TEXT(">>") || TwoChar == TEXT("++")
            || TwoChar == TEXT("--") || TwoChar == TEXT("->") || TwoChar == TEXT("::")
            || TwoChar == TEXT("+=") || TwoChar == TEXT("-=") || TwoChar == TEXT("*=")
            || TwoChar == TEXT("/=") || TwoChar == TEXT("%=") || TwoChar == TEXT("&=")
            || TwoChar == TEXT("|=") || TwoChar == TEXT("^="))
        {
            /* 区分 :: 为标点符号，其他为运算符 */
            if (TwoChar == TEXT("::"))
            {
                FStmtToken Token(EStmtTokenType::Punctuation, TwoChar, StartPos);
                Pos += 2;
                return Token;
            }
            FStmtToken Token(EStmtTokenType::Operator, TwoChar, StartPos);
            Pos += 2;
            return Token;
        }
    }

    /* 单字符运算符 */
    if (Ch == TEXT('+') || Ch == TEXT('-') || Ch == TEXT('*') || Ch == TEXT('/')
        || Ch == TEXT('%') || Ch == TEXT('&') || Ch == TEXT('|') || Ch == TEXT('^')
        || Ch == TEXT('~') || Ch == TEXT('!') || Ch == TEXT('<') || Ch == TEXT('>')
        || Ch == TEXT('=') || Ch == TEXT('?'))
    {
        FStmtToken Token(EStmtTokenType::Operator, FString(1, Ch), StartPos);
        Pos++;
        return Token;
    }

    /* 单字符标点符号 */
    if (Ch == TEXT('(') || Ch == TEXT(')') || Ch == TEXT('{') || Ch == TEXT('}')
        || Ch == TEXT('[') || Ch == TEXT(']') || Ch == TEXT(';') || Ch == TEXT(',')
        || Ch == TEXT('.') || Ch == TEXT(':'))
    {
        FStmtToken Token(EStmtTokenType::Punctuation, FString(1, Ch), StartPos);
        Pos++;
        return Token;
    }

    /* 未知字符，跳过 */
    Pos++;
    return FStmtToken(EStmtTokenType::EndOfInput, TEXT(""), StartPos);
}

/**
 * 扫描字符串字面量 
 * 处理转义字符，直到遇到闭引号 
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数，指向开引号之后）
 * @return 字符串字面量词法单元 
 */
FStmtToken FIrStatementParser::ScanStringLiteral(const FString& Source, int32& Pos)
{
    FString Value;
    int32 StartPos = Pos - 1; /* 包含开引号的位置 */

    while (Pos < Source.Len())
    {
        TCHAR Ch = Source[Pos];
        if (Ch == TEXT('\\'))
        {
            /* 转义字符 */
            Pos++;
            if (Pos < Source.Len())
            {
                TCHAR Escaped = Source[Pos];
                switch (Escaped)
                {
                case TEXT('n'): Value += TEXT('\n'); break;
                case TEXT('t'): Value += TEXT('\t'); break;
                case TEXT('r'): Value += TEXT('\r'); break;
                case TEXT('\\'): Value += TEXT('\\'); break;
                case TEXT('"'): Value += TEXT('"'); break;
                case TEXT('\''): Value += TEXT('\''); break;
                case TEXT('0'): Value += TEXT('\0'); break;
                default: Value += Escaped; break;
                }
                Pos++;
            }
        }
        else if (Ch == TEXT('"'))
        {
            Pos++; /* 跳过闭引号 */
            break;
        }
        else
        {
            Value += Ch;
            Pos++;
        }
    }

    /* 字符串字面量包含引号标记 */
    return FStmtToken(EStmtTokenType::StringLiteral, TEXT("\"") + Value + TEXT("\""), StartPos);
}

/**
 * 扫描字符字面量 
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数，指向开头单引号之后）
 * @return 字符字面量词法单元 
 */
FStmtToken FIrStatementParser::ScanCharLiteral(const FString& Source, int32& Pos)
{
    FString Value;
    int32 StartPos = Pos - 1;

    while (Pos < Source.Len())
    {
        TCHAR Ch = Source[Pos];
        if (Ch == TEXT('\\'))
        {
            Pos++;
            if (Pos < Source.Len())
            {
                Value += Source[Pos];
                Pos++;
            }
        }
        else if (Ch == TEXT('\''))
        {
            Pos++; /* 跳过闭单引号 */
            break;
        }
        else
        {
            Value += Ch;
            Pos++;
        }
    }

    return FStmtToken(EStmtTokenType::IntLiteral, Value, StartPos);
}

/**
 * 扫描数字字面量 
 * 支持十进制、十六进制（0x）、二进制（0b）、八进制（0）以及浮点数 
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数）
 * @return 数字字面量词法单元 
 */
FStmtToken FIrStatementParser::ScanNumber(const FString& Source, int32& Pos)
{
    FString Value;
    int32 StartPos = Pos;
    bool bIsFloat = false;

    /* 十六进制 0x... 或二进制 0b... */
    if (Source[Pos] == TEXT('0') && Pos + 1 < Source.Len())
    {
        TCHAR Next = Source[Pos + 1];
        if (Next == TEXT('x') || Next == TEXT('X'))
        {
            /* 十六进制 */
            Value += Source[Pos]; /* 0 */
            Value += Source[Pos + 1]; /* x */
            Pos += 2;
            while (Pos < Source.Len() && (FChar::IsDigit(Source[Pos]) || IsHexDigit(Source[Pos])))
            {
                Value += Source[Pos];
                Pos++;
            }
            /* 后缀 U/UL/ULL 等 */
            while (Pos < Source.Len() && (Source[Pos] == TEXT('U') || Source[Pos] == TEXT('u')
                || Source[Pos] == TEXT('L') || Source[Pos] == TEXT('l')))
            {
                Value += Source[Pos];
                Pos++;
            }
            return FStmtToken(EStmtTokenType::IntLiteral, Value, StartPos);
        }
        else if (Next == TEXT('b') || Next == TEXT('B'))
        {
            /* 二进制 */
            Value += Source[Pos]; /* 0 */
            Value += Source[Pos + 1]; /* b */
            Pos += 2;
            while (Pos < Source.Len() && (Source[Pos] == TEXT('0') || Source[Pos] == TEXT('1')))
            {
                Value += Source[Pos];
                Pos++;
            }
            while (Pos < Source.Len() && (Source[Pos] == TEXT('U') || Source[Pos] == TEXT('u')
                || Source[Pos] == TEXT('L') || Source[Pos] == TEXT('l')))
            {
                Value += Source[Pos];
                Pos++;
            }
            return FStmtToken(EStmtTokenType::IntLiteral, Value, StartPos);
        }
    }

    /* 十进制整数或浮点数 */
    while (Pos < Source.Len() && FChar::IsDigit(Source[Pos]))
    {
        Value += Source[Pos];
        Pos++;
    }

    /* 浮点数：小数点 */
    if (Pos < Source.Len() && Source[Pos] == TEXT('.'))
    {
        bIsFloat = true;
        Value += TEXT('.');
        Pos++;
        while (Pos < Source.Len() && FChar::IsDigit(Source[Pos]))
        {
            Value += Source[Pos];
            Pos++;
        }
    }

    /* 浮点数：指数部分 */
    if (Pos < Source.Len() && (Source[Pos] == TEXT('e') || Source[Pos] == TEXT('E')))
    {
        bIsFloat = true;
        Value += Source[Pos];
        Pos++;
        if (Pos < Source.Len() && (Source[Pos] == TEXT('+') || Source[Pos] == TEXT('-')))
        {
            Value += Source[Pos];
            Pos++;
        }
        while (Pos < Source.Len() && FChar::IsDigit(Source[Pos]))
        {
            Value += Source[Pos];
            Pos++;
        }
    }

    /* 浮点数后缀 f/F */
    if (Pos < Source.Len() && (Source[Pos] == TEXT('f') || Source[Pos] == TEXT('F')))
    {
        bIsFloat = true;
        Value += Source[Pos];
        Pos++;
    }
    /* 双精度后缀 d/D */
    else if (Pos < Source.Len() && (Source[Pos] == TEXT('d') || Source[Pos] == TEXT('D')))
    {
        bIsFloat = true;
        Value += Source[Pos];
        Pos++;
    }

    /* 整数后缀 U/L/UL/ULL 等 */
    if (!bIsFloat)
    {
        while (Pos < Source.Len() && (Source[Pos] == TEXT('U') || Source[Pos] == TEXT('u')
            || Source[Pos] == TEXT('L') || Source[Pos] == TEXT('l')))
        {
            Value += Source[Pos];
            Pos++;
        }
    }

    return FStmtToken(bIsFloat ? EStmtTokenType::FloatLiteral : EStmtTokenType::IntLiteral, Value, StartPos);
}

/**
 * 扫描标识符或关键字 
 * 识别 UE 宏前缀（TEXT、UPROPERTY 等）和关键字 
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数）
 * @return 标识符词法单元 
 */
FStmtToken FIrStatementParser::ScanIdentifier(const FString& Source, int32& Pos)
{
    FString Value;
    int32 StartPos = Pos;

    while (Pos < Source.Len() && IsIdentifierChar(Source[Pos]))
    {
        Value += Source[Pos];
        Pos++;
    }

    /* 处理 UE 宏字符串 TEXT("...") */
    if (Value == TEXT("TEXT") && Pos < Source.Len() && Source[Pos] == TEXT('('))
    {
        Pos++; /* 跳过 ( */
        /* 跳过空白 */
        while (Pos < Source.Len() && (Source[Pos] == TEXT(' ') || Source[Pos] == TEXT('\t')))
        {
            Pos++;
        }
        if (Pos < Source.Len() && Source[Pos] == TEXT('"'))
        {
            Pos++; /* 跳过开引号 */
            FString StrValue;
            while (Pos < Source.Len())
            {
                if (Source[Pos] == TEXT('\\'))
                {
                    Pos++;
                    if (Pos < Source.Len())
                    {
                        StrValue += Source[Pos];
                        Pos++;
                    }
                }
                else if (Source[Pos] == TEXT('"'))
                {
                    Pos++; /* 跳过闭引号 */
                    break;
                }
                else
                {
                    StrValue += Source[Pos];
                    Pos++;
                }
            }
            /* 跳过 ) */
            while (Pos < Source.Len() && (Source[Pos] == TEXT(' ') || Source[Pos] == TEXT('\t')))
            {
                Pos++;
            }
            if (Pos < Source.Len() && Source[Pos] == TEXT(')'))
            {
                Pos++;
            }
            return FStmtToken(EStmtTokenType::StringLiteral, TEXT("\"") + StrValue + TEXT("\""), StartPos);
        }
    }

    /* 处理 UPROPERTY/UFUNCTION/UCLASS 宏（跳过括号内容） */
    if ((Value == TEXT("UPROPERTY") || Value == TEXT("UFUNCTION") || Value == TEXT("UCLASS")
        || Value == TEXT("UPARAM") || Value == TEXT("UMETA"))
        && Pos < Source.Len() && Source[Pos] == TEXT('('))
    {
        int32 Depth = 1;
        Pos++; /* 跳过 ( */
        while (Pos < Source.Len() && Depth > 0)
        {
            if (Source[Pos] == TEXT('(')) Depth++;
            else if (Source[Pos] == TEXT(')')) Depth--;
            Pos++;
        }
        /* 宏标记作为标识符返回，后续语句解析时跳过 */
        return FStmtToken(EStmtTokenType::Identifier, Value, StartPos);
    }

    return FStmtToken(EStmtTokenType::Identifier, Value, StartPos);
}

/**
 * 跳过预处理指令（从 # 到行尾）
 * @param Source 源码文本 
 * @param Pos 当前位置（输入输出参数）
 */
void FIrStatementParser::SkipPreprocessorDirective(const FString& Source, int32& Pos)
{
    Pos++; /* 跳过 # */
    while (Pos < Source.Len() && Source[Pos] != TEXT('\n'))
    {
        /* 处理行续接符 */
        if (Source[Pos] == TEXT('\\') && Pos + 1 < Source.Len() && Source[Pos + 1] == TEXT('\n'))
        {
            Pos += 2;
            continue;
        }
        Pos++;
    }
}

/**
 * 判断字符是否为 C++ 标识符起始字符 
 * @param Ch 待判断字符 
 * @return true 表示为标识符起始字符（字母或下划线）
 */
bool FIrStatementParser::IsIdentifierStartChar(TCHAR Ch)
{
    return FChar::IsAlpha(Ch) || Ch == TEXT('_');
}

/**
 * 判断字符是否为 C++ 标识符字符 
 * @param Ch 待判断字符 
 * @return true 表示为标识符字符（字母、数字或下划线）
 */
bool FIrStatementParser::IsIdentifierChar(TCHAR Ch)
{
    return FChar::IsAlnum(Ch) || Ch == TEXT('_');
}

/**
 * 判断字符是否为十六进制数字 
 * @param Ch 待判断字符 
 * @return true 表示为十六进制数字 
 */
bool FIrStatementParser::IsHexDigit(TCHAR Ch)
{
    return (Ch >= TEXT('a') && Ch <= TEXT('f')) || (Ch >= TEXT('A') && Ch <= TEXT('F'));
}

// ===== 词法单元访问辅助 =====

/**
 * 获取当前词法单元 
 * @return 当前词法单元的常引用 
 */
const FStmtToken& FIrStatementParser::CurrentToken() const
{
    if (TokenIndex >= 0 && TokenIndex < Tokens.Num())
    {
        return Tokens[TokenIndex];
    }
    static FStmtToken EndToken(EStmtTokenType::EndOfInput, TEXT(""), 0);
    return EndToken;
}

/**
 * 前进到下一个词法单元 
 */
void FIrStatementParser::AdvanceToken()
{
    if (TokenIndex < Tokens.Num() - 1)
    {
        TokenIndex++;
    }
}

/**
 * 查看下一个词法单元（不前进位置）
 * @return 下一个词法单元的常引用 
 */
const FStmtToken& FIrStatementParser::PeekToken() const
{
    if (TokenIndex + 1 < Tokens.Num())
    {
        return Tokens[TokenIndex + 1];
    }
    static FStmtToken EndToken(EStmtTokenType::EndOfInput, TEXT(""), 0);
    return EndToken;
}

/**
 * 判断当前词法单元是否为指定类型和文本 
 * @param Type 期望的词法单元类型 
 * @param Text 期望的词法单元文本 
 * @return true 表示匹配 
 */
bool FIrStatementParser::MatchToken(EStmtTokenType Type, const FString& Text) const
{
    const FStmtToken& Token = CurrentToken();
    return Token.Type == Type && Token.Text == Text;
}

/**
 * 如果当前词法单元匹配则前进，否则记录错误 
 * @param Type 期望的词法单元类型 
 * @param Text 期望的词法单元文本 
 * @return true 表示匹配成功并已前进 
 */
bool FIrStatementParser::ExpectToken(EStmtTokenType Type, const FString& Text)
{
    if (MatchToken(Type, Text))
    {
        AdvanceToken();
        return true;
    }
    AddError(FString::Printf(TEXT("Expected '%s' but got '%s'"), *Text, *CurrentToken().Text));
    return false;
}

/**
 * 判断是否到达文本结束 
 * @return true 表示已到达文本结束 
 */
bool FIrStatementParser::IsAtEnd() const
{
    return CurrentToken().Type == EStmtTokenType::EndOfInput;
}

/**
 * 记录解析错误 
 * @param Message 错误信息 
 */
void FIrStatementParser::AddError(const FString& Message)
{
    Errors.Add(Message);
}

// ===== 表达式解析实现 =====

/**
 * 解析逗号表达式 
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseCommaExpression()
{
    FAstStatementInfo Result = ParseAssignmentExpression();

    while (!IsAtEnd() && MatchToken(EStmtTokenType::Punctuation, TEXT(",")))
    {
        AdvanceToken(); /* 跳过 , */
        FAstStatementInfo Right = ParseAssignmentExpression();

        FAstStatementInfo CommaExpr;
        CommaExpr.StmtType = TEXT("BinaryOp");
        CommaExpr.Text = TEXT(",");
        CommaExpr.Children.Add(Result);
        CommaExpr.Children.Add(Right);
        Result = CommaExpr;
    }

    return Result;
}

/**
 * 解析赋值表达式 
 * 支持 =、+=、-=、*=、/=、%=、&=、|=、^=、<<=、>>=
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseAssignmentExpression()
{
    FAstStatementInfo Left = ParseTernaryExpression();

    /* 检查赋值运算符 */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator)
    {
        FString Op = CurrentToken().Text;
        if (Op == TEXT("=") || Op == TEXT("+=") || Op == TEXT("-=")
            || Op == TEXT("*=") || Op == TEXT("/=") || Op == TEXT("%=")
            || Op == TEXT("&=") || Op == TEXT("|=") || Op == TEXT("^=")
            || Op == TEXT("<<=") || Op == TEXT(">>="))
        {
            AdvanceToken(); /* 跳过赋值运算符 */
            FAstStatementInfo Right = ParseAssignmentExpression();

            if (Op == TEXT("="))
            {
                FAstStatementInfo AssignExpr;
                AssignExpr.StmtType = TEXT("Assign");
                AssignExpr.Text = TEXT("=");
                AssignExpr.Children.Add(Left);
                AssignExpr.Children.Add(Right);
                return AssignExpr;
            }
            else
            {
                /* 复合赋值运算符：拆解为二元运算 + 赋值 */
                FString BaseOp = Op.Left(Op.Len() - 1); /* 去掉末尾的 = */

                FAstStatementInfo BinaryExpr;
                BinaryExpr.StmtType = TEXT("BinaryOp");
                BinaryExpr.Text = BaseOp;
                BinaryExpr.Children.Add(Left);
                BinaryExpr.Children.Add(Right);

                FAstStatementInfo AssignExpr;
                AssignExpr.StmtType = TEXT("Assign");
                AssignExpr.Text = TEXT("=");
                AssignExpr.Children.Add(Left);
                AssignExpr.Children.Add(BinaryExpr);
                return AssignExpr;
            }
        }
    }

    return Left;
}

/**
 * 解析三元条件表达式（?:）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseTernaryExpression()
{
    FAstStatementInfo Result = ParseLogicalOrExpression();

    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("?")))
    {
        AdvanceToken(); /* 跳过 ? */
        FAstStatementInfo TrueExpr = ParseAssignmentExpression();
        ExpectToken(EStmtTokenType::Punctuation, TEXT(":"));
        FAstStatementInfo FalseExpr = ParseAssignmentExpression();

        /* 三元表达式用 If 语句表示，条件在 Children[0]，真值在 Children[1]，假值在 Children[2] */
        FAstStatementInfo TernaryExpr;
        TernaryExpr.StmtType = TEXT("Ternary");
        TernaryExpr.Text = TEXT("?:");
        TernaryExpr.Children.Add(Result);
        TernaryExpr.Children.Add(TrueExpr);
        TernaryExpr.Children.Add(FalseExpr);
        return TernaryExpr;
    }

    return Result;
}

/**
 * 解析逻辑或表达式（||）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseLogicalOrExpression()
{
    FAstStatementInfo Result = ParseLogicalAndExpression();

    while (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("||")))
    {
        AdvanceToken(); /* 跳过 || */
        FAstStatementInfo Right = ParseLogicalAndExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = TEXT("||");
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析逻辑与表达式（&&）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseLogicalAndExpression()
{
    FAstStatementInfo Result = ParseBitwiseOrExpression();

    while (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("&&")))
    {
        AdvanceToken(); /* 跳过 && */
        FAstStatementInfo Right = ParseBitwiseOrExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = TEXT("&&");
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析按位或表达式（|）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseBitwiseOrExpression()
{
    FAstStatementInfo Result = ParseBitwiseXorExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && CurrentToken().Text == TEXT("|"))
    {
        AdvanceToken(); /* 跳过 | */
        FAstStatementInfo Right = ParseBitwiseXorExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = TEXT("|");
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析按位异或表达式（^）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseBitwiseXorExpression()
{
    FAstStatementInfo Result = ParseBitwiseAndExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && CurrentToken().Text == TEXT("^"))
    {
        AdvanceToken(); /* 跳过 ^ */
        FAstStatementInfo Right = ParseBitwiseAndExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = TEXT("^");
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析按位与表达式（&）
 * 注意区分按位与和取地址运算符 
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseBitwiseAndExpression()
{
    FAstStatementInfo Result = ParseEqualityExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && CurrentToken().Text == TEXT("&"))
    {
        /* 区分按位与 & 和取地址 &：
         * 如果 & 前面是一个完整表达式（如标识符、字面量、) 等），则为按位与 
         * 如果 & 出现在类型名前面，则为取地址（在 ParseUnaryExpression 中处理） */
        AdvanceToken(); /* 跳过 & */
        FAstStatementInfo Right = ParseEqualityExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = TEXT("&");
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析相等比较表达式（==、!=）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseEqualityExpression()
{
    FAstStatementInfo Result = ParseRelationalExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("==") || CurrentToken().Text == TEXT("!=")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Right = ParseRelationalExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = Op;
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析关系比较表达式（<、>、<=、>=）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseRelationalExpression()
{
    FAstStatementInfo Result = ParseShiftExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("<") || CurrentToken().Text == TEXT(">")
            || CurrentToken().Text == TEXT("<=") || CurrentToken().Text == TEXT(">=")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Right = ParseShiftExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = Op;
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析移位表达式（<<、>>）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseShiftExpression()
{
    FAstStatementInfo Result = ParseAdditiveExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("<<") || CurrentToken().Text == TEXT(">>")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Right = ParseAdditiveExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = Op;
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析加法表达式（+、-）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseAdditiveExpression()
{
    FAstStatementInfo Result = ParseMultiplicativeExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("+") || CurrentToken().Text == TEXT("-")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Right = ParseMultiplicativeExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = Op;
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析乘法表达式（*、/、%）
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseMultiplicativeExpression()
{
    FAstStatementInfo Result = ParseUnaryExpression();

    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("*") || CurrentToken().Text == TEXT("/")
            || CurrentToken().Text == TEXT("%")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Right = ParseUnaryExpression();

        FAstStatementInfo BinExpr;
        BinExpr.StmtType = TEXT("BinaryOp");
        BinExpr.Text = Op;
        BinExpr.Children.Add(Result);
        BinExpr.Children.Add(Right);
        Result = BinExpr;
    }

    return Result;
}

/**
 * 解析一元表达式 
 * 支持 !、-、~、*（解引用）、&（取地址）、++、--、类型转换、sizeof、new
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseUnaryExpression()
{
    /* 前缀 ++ 和 -- */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Operator
        && (CurrentToken().Text == TEXT("++") || CurrentToken().Text == TEXT("--")))
    {
        FString Op = CurrentToken().Text;
        AdvanceToken();
        FAstStatementInfo Operand = ParseUnaryExpression();

        FAstStatementInfo UnaryExpr;
        UnaryExpr.StmtType = TEXT("UnaryOp");
        UnaryExpr.Text = TEXT("pre") + Op;
        UnaryExpr.Children.Add(Operand);
        return UnaryExpr;
    }

    /* 逻辑非 ! */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("!")))
    {
        AdvanceToken();
        FAstStatementInfo Operand = ParseUnaryExpression();

        FAstStatementInfo UnaryExpr;
        UnaryExpr.StmtType = TEXT("UnaryOp");
        UnaryExpr.Text = TEXT("!");
        UnaryExpr.Children.Add(Operand);
        return UnaryExpr;
    }

    /* 按位取反 ~ */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("~")))
    {
        AdvanceToken();
        FAstStatementInfo Operand = ParseUnaryExpression();

        FAstStatementInfo UnaryExpr;
        UnaryExpr.StmtType = TEXT("UnaryOp");
        UnaryExpr.Text = TEXT("~");
        UnaryExpr.Children.Add(Operand);
        return UnaryExpr;
    }

    /* 负号 - */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("-")))
    {
        /* 区分负号和减法：如果 - 后面紧跟数字或标识符或(，则为负号 */
        const FStmtToken& Next = PeekToken();
        if (Next.Type == EStmtTokenType::IntLiteral || Next.Type == EStmtTokenType::FloatLiteral
            || Next.Type == EStmtTokenType::Identifier || Next.Type == EStmtTokenType::Punctuation && Next.Text == TEXT("("))
        {
            AdvanceToken(); /* 跳过 - */
            FAstStatementInfo Operand = ParseUnaryExpression();

            FAstStatementInfo UnaryExpr;
            UnaryExpr.StmtType = TEXT("UnaryOp");
            UnaryExpr.Text = TEXT("-");
            UnaryExpr.Children.Add(Operand);
            return UnaryExpr;
        }
    }

    /* 解引用 * */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("*")))
    {
        /* 区分解引用和乘法：乘法在 ParseMultiplicativeExpression 中处理 */
        /* 这里只处理 * 后面跟标识符或 ( 的情况 */
        const FStmtToken& Next = PeekToken();
        if (Next.Type == EStmtTokenType::Identifier || Next.Text == TEXT("(")
            || Next.Text == TEXT("*") || Next.Text == TEXT("&"))
        {
            AdvanceToken(); /* 跳过 * */
            FAstStatementInfo Operand = ParseUnaryExpression();

            FAstStatementInfo UnaryExpr;
            UnaryExpr.StmtType = TEXT("UnaryOp");
            UnaryExpr.Text = TEXT("*");
            UnaryExpr.Children.Add(Operand);
            return UnaryExpr;
        }
    }

    /* 取地址 & */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("&")))
    {
        const FStmtToken& Next = PeekToken();
        if (Next.Type == EStmtTokenType::Identifier || Next.Text == TEXT("(")
            || Next.Text == TEXT("*"))
        {
            AdvanceToken(); /* 跳过 & */
            FAstStatementInfo Operand = ParseUnaryExpression();

            FAstStatementInfo UnaryExpr;
            UnaryExpr.StmtType = TEXT("UnaryOp");
            UnaryExpr.Text = TEXT("&");
            UnaryExpr.Children.Add(Operand);
            return UnaryExpr;
        }
    }

    /* sizeof 表达式 */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("sizeof"))
    {
        AdvanceToken(); /* 跳过 sizeof */

        if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
        {
            AdvanceToken(); /* 跳过 ( */
            FString TypeName = ParseTypeName();
            ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

            FAstStatementInfo SizeofExpr;
            SizeofExpr.StmtType = TEXT("Sizeof");
            SizeofExpr.Text = TypeName;
            return SizeofExpr;
        }
        else
        {
            /* sizeof 不带括号的情况：sizeof expr */
            FAstStatementInfo Operand = ParseUnaryExpression();
            FAstStatementInfo SizeofExpr;
            SizeofExpr.StmtType = TEXT("Sizeof");
            SizeofExpr.Text = Operand.Text;
            return SizeofExpr;
        }
    }

    /* new 表达式 */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("new"))
    {
        AdvanceToken(); /* 跳过 new */

        /* 检查是否为数组 new：new Type[size] */
        FString TypeName = ParseTypeName();

        FAstStatementInfo NewExpr;
        if (MatchToken(EStmtTokenType::Punctuation, TEXT("[")))
        {
            /* new Type[size]：创建数组 */
            AdvanceToken(); /* 跳过 [ */
            FAstStatementInfo SizeExpr = ParseAssignmentExpression();
            ExpectToken(EStmtTokenType::Punctuation, TEXT("]"));

            NewExpr.StmtType = TEXT("NewArr");
            NewExpr.Text = TypeName;
            NewExpr.Children.Add(SizeExpr);
        }
        else if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
        {
            /* new Type(args)：创建对象 */
            AdvanceToken(); /* 跳过 ( */
            TArray<FAstStatementInfo> Args;
            ParseArgumentList(Args);
            ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

            NewExpr.StmtType = TEXT("NewObj");
            NewExpr.Text = TypeName;
            for (FAstStatementInfo& Arg : Args)
            {
                Arg.StmtType = TEXT("Arg");
                NewExpr.Children.Add(MoveTemp(Arg));
            }
        }
        else
        {
            /* new Type：默认构造 */
            NewExpr.StmtType = TEXT("NewObj");
            NewExpr.Text = TypeName;
        }

        return NewExpr;
    }

    /* 类型转换 (Type)expr */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
    {
        /* 尝试判断是否为类型转换 */
        int32 SavedIndex = TokenIndex;
        AdvanceToken(); /* 跳过 ( */

        /* 检查括号内是否为类型名 */
        if (IsTypeName() || IsTypeModifier())
        {
            FString CastType = ParseTypeName();
            if (MatchToken(EStmtTokenType::Punctuation, TEXT(")")))
            {
                AdvanceToken(); /* 跳过 ) */
                FAstStatementInfo Operand = ParseUnaryExpression();

                FAstStatementInfo CastExpr;
                CastExpr.StmtType = TEXT("Cast");
                CastExpr.Text = CastType;
                CastExpr.Children.Add(Operand);
                return CastExpr;
            }
        }

        /* 不是类型转换，回退并按括号表达式处理 */
        TokenIndex = SavedIndex;
    }

    /* 后缀表达式 */
    return ParsePostfixExpression();
}

/**
 * 解析后缀表达式 
 * 处理成员访问（.、->）、数组下标（[]）、函数调用（()）、后缀++/--
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParsePostfixExpression()
{
    FAstStatementInfo Result = ParsePrimaryExpression();

    while (!IsAtEnd())
    {
        /* 成员访问 obj.field */
        if (MatchToken(EStmtTokenType::Punctuation, TEXT(".")))
        {
            AdvanceToken(); /* 跳过 . */
            if (IsAtEnd() || CurrentToken().Type != EStmtTokenType::Identifier)
            {
                AddError(TEXT("Expected field name after '.'"));
                break;
            }
            FString FieldName = CurrentToken().Text;
            AdvanceToken();

            /* 检查是否为方法调用 obj.method(args) */
            if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
            {
                AdvanceToken(); /* 跳过 ( */
                TArray<FAstStatementInfo> Args;
                ParseArgumentList(Args);
                ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

                /* 尝试匹配 UE 特有模式 */
                FAstStatementInfo CallExpr;
                CallExpr.StmtType = TEXT("Call");
                CallExpr.Text = FieldName;
                /* 第一个子节点为对象引用 */
                FAstStatementInfo ObjArg;
                ObjArg.StmtType = TEXT("Arg");
                ObjArg.Children.Add(Result);
                CallExpr.Children.Add(ObjArg);
                for (FAstStatementInfo& Arg : Args)
                {
                    Arg.StmtType = TEXT("Arg");
                    CallExpr.Children.Add(MoveTemp(Arg));
                }

                Result = TryParseUnrealPattern(CallExpr, FieldName);
            }
            else
            {
                /* 字段访问 */
                /* 检查是否为 UE 特有模式 */
                bool bIsStatic = (Result.StmtType == TEXT("LdSFld") || Result.StmtType == TEXT("StSFld"));

                FAstStatementInfo FieldExpr;
                if (bIsStatic)
                {
                    FieldExpr.StmtType = TEXT("LdSFld");
                }
                else
                {
                    FieldExpr.StmtType = TEXT("LdFld");
                }
                FieldExpr.Text = FieldName;
                FieldExpr.Children.Add(Result);
                Result = FieldExpr;
            }
        }
        /* 指针成员访问 ptr->field */
        else if (MatchToken(EStmtTokenType::Operator, TEXT("->")))
        {
            AdvanceToken(); /* 跳过 -> */
            if (IsAtEnd() || CurrentToken().Type != EStmtTokenType::Identifier)
            {
                AddError(TEXT("Expected field name after '->'"));
                break;
            }
            FString FieldName = CurrentToken().Text;
            AdvanceToken();

            /* 检查是否为方法调用 ptr->method(args) */
            if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
            {
                AdvanceToken(); /* 跳过 ( */
                TArray<FAstStatementInfo> Args;
                ParseArgumentList(Args);
                ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

                FAstStatementInfo CallExpr;
                CallExpr.StmtType = TEXT("Call");
                CallExpr.Text = FieldName;
                FAstStatementInfo ObjArg;
                ObjArg.StmtType = TEXT("Arg");
                ObjArg.Children.Add(Result);
                CallExpr.Children.Add(ObjArg);
                for (FAstStatementInfo& Arg : Args)
                {
                    Arg.StmtType = TEXT("Arg");
                    CallExpr.Children.Add(MoveTemp(Arg));
                }

                Result = TryParseUnrealPattern(CallExpr, FieldName);
            }
            else
            {
                FAstStatementInfo FieldExpr;
                FieldExpr.StmtType = TEXT("LdFld");
                FieldExpr.Text = FieldName;
                FieldExpr.Children.Add(Result);
                Result = FieldExpr;
            }
        }
        /* 数组下标 arr[idx] */
        else if (MatchToken(EStmtTokenType::Punctuation, TEXT("[")))
        {
            AdvanceToken(); /* 跳过 [ */
            FAstStatementInfo IndexExpr = ParseAssignmentExpression();
            ExpectToken(EStmtTokenType::Punctuation, TEXT("]"));

            FAstStatementInfo ElemExpr;
            ElemExpr.StmtType = TEXT("LdElem");
            ElemExpr.Text = TEXT("");
            ElemExpr.Children.Add(Result);
            ElemExpr.Children.Add(IndexExpr);
            Result = ElemExpr;
        }
        /* 函数调用 func(args) */
        else if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
        {
            AdvanceToken(); /* 跳过 ( */
            TArray<FAstStatementInfo> Args;
            ParseArgumentList(Args);
            ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

            FString MethodName;
            if (Result.StmtType == TEXT("LdLoc") || Result.StmtType == TEXT("LdArg")
                || Result.StmtType == TEXT("LdThis") || Result.StmtType == TEXT("LdFld")
                || Result.StmtType == TEXT("LdSFld"))
            {
                MethodName = Result.Text;
            }
            else
            {
                MethodName = TEXT("anonymous");
            }

            FAstStatementInfo CallExpr;
            CallExpr.StmtType = TEXT("Call");
            CallExpr.Text = MethodName;
            for (FAstStatementInfo& Arg : Args)
            {
                Arg.StmtType = TEXT("Arg");
                CallExpr.Children.Add(MoveTemp(Arg));
            }

            Result = TryParseUnrealPattern(CallExpr, MethodName);
        }
        /* 后缀 ++ 和 -- */
        else if (CurrentToken().Type == EStmtTokenType::Operator
            && (CurrentToken().Text == TEXT("++") || CurrentToken().Text == TEXT("--")))
        {
            FString Op = CurrentToken().Text;
            AdvanceToken();

            FAstStatementInfo UnaryExpr;
            UnaryExpr.StmtType = TEXT("UnaryOp");
            UnaryExpr.Text = TEXT("post") + Op;
            UnaryExpr.Children.Add(Result);
            Result = UnaryExpr;
        }
        else
        {
            break;
        }
    }

    return Result;
}

/**
 * 解析基本表达式 
 * 处理字面量、标识符、this、括号表达式 
 * @return 表达式 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParsePrimaryExpression()
{
    if (IsAtEnd())
    {
        FAstStatementInfo EmptyExpr;
        EmptyExpr.StmtType = TEXT("Empty");
        return EmptyExpr;
    }

    const FStmtToken& Token = CurrentToken();

    /* 整数字面量 */
    if (Token.Type == EStmtTokenType::IntLiteral)
    {
        AdvanceToken();
        FAstStatementInfo LitExpr;
        LitExpr.StmtType = TEXT("IntLiteral");
        LitExpr.Text = Token.Text;
        return LitExpr;
    }

    /* 浮点数字面量 */
    if (Token.Type == EStmtTokenType::FloatLiteral)
    {
        AdvanceToken();
        FAstStatementInfo LitExpr;
        /* 区分 float 和 double 后缀 */
        FString Value = Token.Text;
        if (Value.EndsWith(TEXT("f")) || Value.EndsWith(TEXT("F")))
        {
            LitExpr.StmtType = TEXT("FloatLiteral");
        }
        else if (Value.EndsWith(TEXT("d")) || Value.EndsWith(TEXT("D")))
        {
            LitExpr.StmtType = TEXT("DoubleLiteral");
        }
        else
        {
            /* 无后缀浮点数默认为 double */
            LitExpr.StmtType = TEXT("DoubleLiteral");
        }
        LitExpr.Text = Value;
        return LitExpr;
    }

    /* 字符串字面量 */
    if (Token.Type == EStmtTokenType::StringLiteral)
    {
        AdvanceToken();
        FAstStatementInfo LitExpr;
        LitExpr.StmtType = TEXT("StringLiteral");
        LitExpr.Text = Token.Text;
        return LitExpr;
    }

    /* 标识符 */
    if (Token.Type == EStmtTokenType::Identifier)
    {
        /* this 关键字 */
        if (Token.Text == TEXT("this"))
        {
            AdvanceToken();
            FAstStatementInfo ThisExpr;
            ThisExpr.StmtType = TEXT("LdThis");
            ThisExpr.Text = TEXT("this");
            return ThisExpr;
        }

        /* 布尔字面量 */
        if (Token.Text == TEXT("true") || Token.Text == TEXT("false"))
        {
            AdvanceToken();
            FAstStatementInfo LitExpr;
            LitExpr.StmtType = TEXT("BoolLiteral");
            LitExpr.Text = Token.Text;
            return LitExpr;
        }

        /* null/nullptr 关键字 */
        if (Token.Text == TEXT("nullptr") || Token.Text == TEXT("NULL"))
        {
            AdvanceToken();
            FAstStatementInfo LitExpr;
            LitExpr.StmtType = TEXT("NullLiteral");
            LitExpr.Text = Token.Text;
            return LitExpr;
        }

        /* UE 宏标记（跳过） */
        if (Token.Text == TEXT("UPROPERTY") || Token.Text == TEXT("UFUNCTION")
            || Token.Text == TEXT("UCLASS") || Token.Text == TEXT("UPARAM")
            || Token.Text == TEXT("UMETA"))
        {
            AdvanceToken();
            /* 递归解析下一个表达式 */
            return ParsePrimaryExpression();
        }

        /* 尝试解析为已知变量/参数/字段引用 */
        FAstStatementInfo ResolvedExpr;
        if (TryResolveIdentifier(Token.Text, ResolvedExpr))
        {
            AdvanceToken();
            return ResolvedExpr;
        }

        /* 未知标识符，作为局部变量引用处理，并自动注册 */
        AdvanceToken();
        FString IdentName = Token.Text;

        /* 检查是否为命名空间/类限定符（如 UClass::、UEngine::） */
        if (MatchToken(EStmtTokenType::Punctuation, TEXT("::")))
        {
            /* 命名空间/类限定符路径 */
            FString QualifiedName = IdentName + TEXT("::");
            AdvanceToken(); /* 跳过 :: */

            /* 读取后续限定路径 */
            while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier)
            {
                QualifiedName += CurrentToken().Text;
                AdvanceToken();

                /* 模板参数 */
                if (MatchToken(EStmtTokenType::Operator, TEXT("<")))
                {
                    QualifiedName += ParseTemplateIdentifier();
                }

                if (MatchToken(EStmtTokenType::Punctuation, TEXT("::")))
                {
                    QualifiedName += TEXT("::");
                    AdvanceToken();
                }
                else
                {
                    break;
                }
            }

            /* 限定名后的函数调用 */
            if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
            {
                AdvanceToken(); /* 跳过 ( */
                TArray<FAstStatementInfo> Args;
                ParseArgumentList(Args);
                ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

                FAstStatementInfo CallExpr;
                CallExpr.StmtType = TEXT("Call");
                CallExpr.Text = QualifiedName;
                for (FAstStatementInfo& Arg : Args)
                {
                    Arg.StmtType = TEXT("Arg");
                    CallExpr.Children.Add(MoveTemp(Arg));
                }
                return CallExpr;
            }

            /* 限定名后的字段访问（静态字段） */
            FAstStatementInfo FieldExpr;
            FieldExpr.StmtType = TEXT("LdSFld");
            FieldExpr.Text = QualifiedName;
            return FieldExpr;
        }

        /* 普通标识符，注册为新的局部变量 */
        int32 LocalIdx = LocalCounter++;
        KnownLocals.Add(IdentName, LocalIdx);

        FAstStatementInfo LocExpr;
        LocExpr.StmtType = TEXT("LdLoc");
        LocExpr.Text = FString::FromInt(LocalIdx);
        return LocExpr;
    }

    /* 括号表达式 */
    if (Token.Type == EStmtTokenType::Punctuation && Token.Text == TEXT("("))
    {
        AdvanceToken(); /* 跳过 ( */
        FAstStatementInfo Expr = ParseAssignmentExpression();
        ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));
        return Expr;
    }

    /* 大括号初始化列表 { ... } */
    if (Token.Type == EStmtTokenType::Punctuation && Token.Text == TEXT("{"))
    {
        AdvanceToken(); /* 跳过 { */
        FAstStatementInfo InitList;
        InitList.StmtType = TEXT("InitList");
        InitList.Text = TEXT("");

        while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}")))
        {
            FAstStatementInfo Item = ParseAssignmentExpression();
            InitList.Children.Add(Item);

            if (MatchToken(EStmtTokenType::Punctuation, TEXT(",")))
            {
                AdvanceToken();
            }
        }
        ExpectToken(EStmtTokenType::Punctuation, TEXT("}"));
        return InitList;
    }

    /* 无法识别的词法单元 */
    AddError(FString::Printf(TEXT("Unexpected token: '%s'"), *Token.Text));
    AdvanceToken();

    FAstStatementInfo ErrorExpr;
    ErrorExpr.StmtType = TEXT("Empty");
    return ErrorExpr;
}

// ===== 语句解析实现 =====

/**
 * 解析语句列表 
 * 持续解析语句直到遇到右大括号或文本结束 
 * @return 语句列表 
 */
TArray<FAstStatementInfo> FIrStatementParser::ParseStatementList()
{
    TArray<FAstStatementInfo> Statements;

    while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}")))
    {
        FAstStatementInfo Stmt = ParseStatement();
        if (Stmt.StmtType != TEXT("Empty"))
        {
            Statements.Add(Stmt);
        }
    }

    return Statements;
}

/**
 * 解析单条语句 
 * 根据当前词法单元分发到具体语句解析函数 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseStatement()
{
    if (IsAtEnd())
    {
        FAstStatementInfo EmptyStmt;
        EmptyStmt.StmtType = TEXT("Empty");
        return EmptyStmt;
    }

    const FStmtToken& Token = CurrentToken();

    /* 复合语句 { ... } */
    if (Token.Type == EStmtTokenType::Punctuation && Token.Text == TEXT("{"))
    {
        return ParseCompoundStatement();
    }

    /* if 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("if"))
    {
        return ParseIfStatement();
    }

    /* for 循环 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("for"))
    {
        return ParseForStatement();
    }

    /* while 循环 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("while"))
    {
        return ParseWhileStatement();
    }

    /* do-while 循环 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("do"))
    {
        return ParseDoWhileStatement();
    }

    /* switch 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("switch"))
    {
        return ParseSwitchStatement();
    }

    /* try-catch 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("try"))
    {
        return ParseTryStatement();
    }

    /* return 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("return"))
    {
        AdvanceToken(); /* 跳过 return */
        FAstStatementInfo ReturnStmt;
        ReturnStmt.StmtType = TEXT("Return");
        ReturnStmt.Text = TEXT("return");

        /* 检查是否有返回值（不是紧跟分号） */
        if (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
        {
            FAstStatementInfo ReturnValue = ParseAssignmentExpression();
            ReturnStmt.Children.Add(ReturnValue);
        }

        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));
        return ReturnStmt;
    }

    /* break 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("break"))
    {
        AdvanceToken();
        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));

        FAstStatementInfo BreakStmt;
        BreakStmt.StmtType = TEXT("Break");
        BreakStmt.Text = TEXT("break");
        return BreakStmt;
    }

    /* continue 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("continue"))
    {
        AdvanceToken();
        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));

        FAstStatementInfo ContinueStmt;
        ContinueStmt.StmtType = TEXT("Continue");
        ContinueStmt.Text = TEXT("continue");
        return ContinueStmt;
    }

    /* throw 语句 */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("throw"))
    {
        AdvanceToken();
        FAstStatementInfo ThrowStmt;
        ThrowStmt.StmtType = TEXT("Throw");
        ThrowStmt.Text = TEXT("throw");

        if (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
        {
            FAstStatementInfo ThrowValue = ParseAssignmentExpression();
            ThrowStmt.Children.Add(ThrowValue);
        }

        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));
        return ThrowStmt;
    }

    /* goto 语句（简化处理） */
    if (Token.Type == EStmtTokenType::Identifier && Token.Text == TEXT("goto"))
    {
        AdvanceToken();
        if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier)
        {
            AdvanceToken();
        }
        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));

        FAstStatementInfo GotoStmt;
        GotoStmt.StmtType = TEXT("Nop");
        GotoStmt.Text = TEXT("goto");
        return GotoStmt;
    }

    /* UE 宏标记（跳过） */
    if (Token.Type == EStmtTokenType::Identifier
        && (Token.Text == TEXT("UPROPERTY") || Token.Text == TEXT("UFUNCTION")
            || Token.Text == TEXT("UCLASS") || Token.Text == TEXT("UPARAM")
            || Token.Text == TEXT("UMETA") || Token.Text == TEXT("GENERATED_BODY")
            || Token.Text == TEXT("GENERATED_UCLASS_BODY")
            || Token.Text == TEXT("GENERATED_USTRUCT_BODY")))
    {
        AdvanceToken();
        /* 跳过可能的分号 */
        if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
        {
            AdvanceToken();
        }
        FAstStatementInfo NopStmt;
        NopStmt.StmtType = TEXT("Nop");
        return NopStmt;
    }

    /* 标签语句（标识符后跟 :） */
    if (Token.Type == EStmtTokenType::Identifier
        && PeekToken().Type == EStmtTokenType::Punctuation && PeekToken().Text == TEXT(":")
        && !MatchToken(EStmtTokenType::Punctuation, TEXT("::")))
    {
        FString LabelName = Token.Text;
        AdvanceToken(); /* 跳过标识符 */
        AdvanceToken(); /* 跳过 : */

        FAstStatementInfo LabelStmt;
        LabelStmt.StmtType = TEXT("Nop");
        LabelStmt.Text = LabelName;
        return LabelStmt;
    }

    /* 声明语句或表达式语句 */
    if (IsDeclarationStart())
    {
        return ParseDeclarationStatement();
    }

    /* 默认为表达式语句 */
    return ParseExpressionStatement();
}

/**
 * 解析表达式语句（expr;）
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseExpressionStatement()
{
    FAstStatementInfo Expr = ParseAssignmentExpression();

    /* 跳过分号 */
    if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
    {
        AdvanceToken();
    }

    /* 如果表达式本身已经是语句类型（如 Assign、Decl），直接返回 */
    if (Expr.StmtType == TEXT("Assign") || Expr.StmtType == TEXT("Decl")
        || Expr.StmtType == TEXT("Return") || Expr.StmtType == TEXT("Throw"))
    {
        return Expr;
    }

    /* 表达式语句 */
    FAstStatementInfo ExprStmt;
    ExprStmt.StmtType = TEXT("Expr");
    ExprStmt.Text = Expr.Text;
    ExprStmt.Children = MoveTemp(Expr.Children);
    /* 如果子表达式有 StmtType，保留在 Children 中 */
    if (Expr.StmtType != TEXT("Expr"))
    {
        ExprStmt.Children.Reset();
        ExprStmt.Children.Add(Expr);
    }
    return ExprStmt;
}

/**
 * 解析声明语句（Type name = expr;）
 * 支持多变量声明（int a, b, c;）和初始化表达式 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseDeclarationStatement()
{
    /* 跳过声明修饰符 */
    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && GetDeclModifiers().Contains(CurrentToken().Text))
    {
        AdvanceToken();
    }

    /* 解析类型名 */
    FString TypeName = ParseTypeName();

    /* 解析变量名和可选初始化 */
    if (IsAtEnd() || CurrentToken().Type != EStmtTokenType::Identifier)
    {
        /* 类型名后面没有标识符，可能是纯类型声明或错误 */
        /* 跳过分号 */
        if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
        {
            AdvanceToken();
        }
        FAstStatementInfo NopStmt;
        NopStmt.StmtType = TEXT("Nop");
        return NopStmt;
    }

    /* 如果只有一个声明，直接返回 Decl */
    FString VarName = CurrentToken().Text;
    AdvanceToken();

    /* 注册局部变量 */
    int32 LocalIdx = LocalCounter++;
    KnownLocals.Add(VarName, LocalIdx);

    FAstStatementInfo DeclStmt;
    DeclStmt.StmtType = TEXT("Decl");
    DeclStmt.Text = VarName;

    /* 类型信息子节点 */
    FAstStatementInfo TypeNode;
    TypeNode.StmtType = TEXT("Type");
    TypeNode.Text = TypeName;
    DeclStmt.Children.Add(TypeNode);

    /* 检查初始化表达式 */
    if (MatchToken(EStmtTokenType::Operator, TEXT("=")))
    {
        AdvanceToken(); /* 跳过 = */
        FAstStatementInfo InitExpr = ParseAssignmentExpression();
        DeclStmt.Children.Add(InitExpr);
    }
    else if (MatchToken(EStmtTokenType::Punctuation, TEXT("(")))
    {
        /* 构造函数初始化 Type name(args) */
        AdvanceToken(); /* 跳过 ( */
        FAstStatementInfo CallExpr;
        CallExpr.StmtType = TEXT("Call");
        CallExpr.Text = TypeName;
        TArray<FAstStatementInfo> Args;
        ParseArgumentList(Args);
        for (FAstStatementInfo& Arg : Args)
        {
            Arg.StmtType = TEXT("Arg");
            CallExpr.Children.Add(MoveTemp(Arg));
        }
        ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));
        DeclStmt.Children.Add(CallExpr);
    }
    else if (MatchToken(EStmtTokenType::Punctuation, TEXT("{")))
    {
        /* 大括号初始化 Type name{args} */
        AdvanceToken(); /* 跳过 { */
        FAstStatementInfo InitList;
        InitList.StmtType = TEXT("InitList");
        InitList.Text = TEXT("");
        while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}")))
        {
            FAstStatementInfo Item = ParseAssignmentExpression();
            InitList.Children.Add(Item);
            if (MatchToken(EStmtTokenType::Punctuation, TEXT(",")))
            {
                AdvanceToken();
            }
        }
        ExpectToken(EStmtTokenType::Punctuation, TEXT("}"));
        DeclStmt.Children.Add(InitList);
    }

    /* 跳过分号 */
    if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
    {
        AdvanceToken();
    }

    return DeclStmt;
}

/**
 * 解析 if/else 语句 
 * Children[0] = 条件表达式，Children[1] = then 分支，Children[2] = else 分支（可选）
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseIfStatement()
{
    AdvanceToken(); /* 跳过 if */
    ExpectToken(EStmtTokenType::Punctuation, TEXT("("));
    FAstStatementInfo Condition = ParseAssignmentExpression();
    ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

    FAstStatementInfo ThenBranch = ParseStatement();

    FAstStatementInfo IfStmt;
    IfStmt.StmtType = TEXT("If");
    IfStmt.Text = TEXT("if");
    IfStmt.Children.Add(Condition);
    IfStmt.Children.Add(ThenBranch);

    /* 检查 else 分支 */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("else"))
    {
        AdvanceToken(); /* 跳过 else */
        FAstStatementInfo ElseBranch = ParseStatement();
        IfStmt.Children.Add(ElseBranch);
    }

    return IfStmt;
}

/**
 * 解析 for 循环语句 
 * Children[0] = 初始化，Children[1] = 条件，Children[2] = 循环体，Children[3] = 更新 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseForStatement()
{
    AdvanceToken(); /* 跳过 for */
    ExpectToken(EStmtTokenType::Punctuation, TEXT("("));

    FAstStatementInfo ForStmt;
    ForStmt.StmtType = TEXT("For");
    ForStmt.Text = TEXT("for");

    /* 初始化部分 */
    if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
    {
        AdvanceToken();
        FAstStatementInfo EmptyInit;
        EmptyInit.StmtType = TEXT("Nop");
        ForStmt.Children.Add(EmptyInit);
    }
    else if (IsDeclarationStart())
    {
        FAstStatementInfo Init = ParseDeclarationStatement();
        ForStmt.Children.Add(Init);
        /* 声明语句已消费分号 */
    }
    else
    {
        FAstStatementInfo Init = ParseExpressionStatement();
        ForStmt.Children.Add(Init);
    }

    /* 条件部分 */
    if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
    {
        FAstStatementInfo EmptyCond;
        EmptyCond.StmtType = TEXT("BoolLiteral");
        EmptyCond.Text = TEXT("true");
        ForStmt.Children.Add(EmptyCond);
        AdvanceToken(); /* 跳过 ; */
    }
    else
    {
        FAstStatementInfo Cond = ParseAssignmentExpression();
        ForStmt.Children.Add(Cond);
        ExpectToken(EStmtTokenType::Punctuation, TEXT(";"));
    }

    /* 更新部分 */
    if (MatchToken(EStmtTokenType::Punctuation, TEXT(")")))
    {
        FAstStatementInfo EmptyUpdate;
        EmptyUpdate.StmtType = TEXT("Nop");
        ForStmt.Children.Add(EmptyUpdate);
        AdvanceToken(); /* 跳过 ) */
    }
    else
    {
        FAstStatementInfo Update = ParseAssignmentExpression();
        ForStmt.Children.Add(Update);
        ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));
    }

    /* 循环体 */
    FAstStatementInfo Body = ParseStatement();

    /* 重新排列子节点：init, cond, body, update */
    FAstStatementInfo Result;
    Result.StmtType = TEXT("For");
    Result.Text = TEXT("for");
    Result.Children.Add(ForStmt.Children[0]); /* init */
    Result.Children.Add(ForStmt.Children[1]); /* cond */
    Result.Children.Add(Body);                /* body */
    if (ForStmt.Children.Num() > 2)
    {
        Result.Children.Add(ForStmt.Children[2]); /* update */
    }
    else
    {
        FAstStatementInfo NopUpdate;
        NopUpdate.StmtType = TEXT("Nop");
        Result.Children.Add(NopUpdate);
    }

    return Result;
}

/**
 * 解析 while 循环语句 
 * Children[0] = 条件表达式，Children[1] = 循环体 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseWhileStatement()
{
    AdvanceToken(); /* 跳过 while */
    ExpectToken(EStmtTokenType::Punctuation, TEXT("("));
    FAstStatementInfo Condition = ParseAssignmentExpression();
    ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

    FAstStatementInfo Body = ParseStatement();

    FAstStatementInfo WhileStmt;
    WhileStmt.StmtType = TEXT("While");
    WhileStmt.Text = TEXT("while");
    WhileStmt.Children.Add(Condition);
    WhileStmt.Children.Add(Body);
    return WhileStmt;
}

/**
 * 解析 do-while 循环语句 
 * Children[0] = 循环体，Children[1] = 条件表达式 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseDoWhileStatement()
{
    AdvanceToken(); /* 跳过 do */
    FAstStatementInfo Body = ParseStatement();

    /* 期望 while */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("while"))
    {
        AdvanceToken();
    }
    else
    {
        AddError(TEXT("Expected 'while' after 'do' body"));
    }

    ExpectToken(EStmtTokenType::Punctuation, TEXT("("));
    FAstStatementInfo Condition = ParseAssignmentExpression();
    ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

    if (MatchToken(EStmtTokenType::Punctuation, TEXT(";")))
    {
        AdvanceToken();
    }

    FAstStatementInfo DoWhileStmt;
    DoWhileStmt.StmtType = TEXT("DoWhile");
    DoWhileStmt.Text = TEXT("do-while");
    DoWhileStmt.Children.Add(Body);
    DoWhileStmt.Children.Add(Condition);
    return DoWhileStmt;
}

/**
 * 解析 switch 语句 
 * Children[0] = 条件表达式，Children[1..N] = case 分支 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseSwitchStatement()
{
    AdvanceToken(); /* 跳过 switch */
    ExpectToken(EStmtTokenType::Punctuation, TEXT("("));
    FAstStatementInfo Condition = ParseAssignmentExpression();
    ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

    FAstStatementInfo SwitchStmt;
    SwitchStmt.StmtType = TEXT("Switch");
    SwitchStmt.Text = TEXT("switch");
    SwitchStmt.Children.Add(Condition);

    ExpectToken(EStmtTokenType::Punctuation, TEXT("{"));

    /* 解析 case 分支 */
    while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}")))
    {
        if (CurrentToken().Type == EStmtTokenType::Identifier
            && CurrentToken().Text == TEXT("case"))
        {
            AdvanceToken(); /* 跳过 case */
            FAstStatementInfo CaseStmt;
            CaseStmt.StmtType = TEXT("Case");
            CaseStmt.Text = TEXT("case");

            /* 解析 case 值 */
            FAstStatementInfo CaseValue = ParseAssignmentExpression();
            CaseStmt.Children.Add(CaseValue);

            ExpectToken(EStmtTokenType::Punctuation, TEXT(":"));

            /* 解析 case 体（直到下一个 case/default/}） */
            TArray<FAstStatementInfo> CaseBody;
            while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}"))
                && !(CurrentToken().Type == EStmtTokenType::Identifier
                    && (CurrentToken().Text == TEXT("case") || CurrentToken().Text == TEXT("default"))))
            {
                CaseBody.Add(ParseStatement());
            }

            FAstStatementInfo CaseBlock;
            CaseBlock.StmtType = TEXT("Block");
            CaseBlock.Text = TEXT("");
            CaseBlock.Children = MoveTemp(CaseBody);
            CaseStmt.Children.Add(CaseBlock);

            SwitchStmt.Children.Add(CaseStmt);
        }
        else if (CurrentToken().Type == EStmtTokenType::Identifier
            && CurrentToken().Text == TEXT("default"))
        {
            AdvanceToken(); /* 跳过 default */
            ExpectToken(EStmtTokenType::Punctuation, TEXT(":"));

            FAstStatementInfo DefaultStmt;
            DefaultStmt.StmtType = TEXT("Default");
            DefaultStmt.Text = TEXT("default");

            /* 解析 default 体 */
            TArray<FAstStatementInfo> DefaultBody;
            while (!IsAtEnd() && !MatchToken(EStmtTokenType::Punctuation, TEXT("}"))
                && !(CurrentToken().Type == EStmtTokenType::Identifier
                    && (CurrentToken().Text == TEXT("case") || CurrentToken().Text == TEXT("default"))))
            {
                DefaultBody.Add(ParseStatement());
            }

            FAstStatementInfo DefaultBlock;
            DefaultBlock.StmtType = TEXT("Block");
            DefaultBlock.Text = TEXT("");
            DefaultBlock.Children = MoveTemp(DefaultBody);
            DefaultStmt.Children.Add(DefaultBlock);

            SwitchStmt.Children.Add(DefaultStmt);
        }
        else
        {
            /* 跳过无法识别的词法单元 */
            AdvanceToken();
        }
    }

    ExpectToken(EStmtTokenType::Punctuation, TEXT("}"));
    return SwitchStmt;
}

/**
 * 解析 try-catch 语句 
 * Children[0] = try 块体，Children[1..N] = catch/finally 子句 
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseTryStatement()
{
    AdvanceToken(); /* 跳过 try */

    FAstStatementInfo TryStmt;
    TryStmt.StmtType = TEXT("Try");
    TryStmt.Text = TEXT("try");

    /* try 块体 */
    FAstStatementInfo TryBody = ParseCompoundStatement();
    TryStmt.Children.Add(TryBody);

    /* catch 子句 */
    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("catch"))
    {
        AdvanceToken(); /* 跳过 catch */
        ExpectToken(EStmtTokenType::Punctuation, TEXT("("));

        FAstStatementInfo CatchStmt;
        CatchStmt.StmtType = TEXT("Catch");

        /* 解析 catch 类型 */
        FString CatchType = ParseTypeName();
        CatchStmt.Text = CatchType;

        /* 解析 catch 变量名 */
        if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier)
        {
            AdvanceToken(); /* 跳过变量名 */
        }

        ExpectToken(EStmtTokenType::Punctuation, TEXT(")"));

        /* catch 块体 */
        FAstStatementInfo CatchBody = ParseCompoundStatement();
        CatchStmt.Children.Add(CatchBody);

        TryStmt.Children.Add(CatchStmt);
    }

    /* finally 子句（UE 扩展，C++ 不原生支持） */
    if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && CurrentToken().Text == TEXT("__finally"))
    {
        AdvanceToken(); /* 跳过 __finally */

        FAstStatementInfo FinallyStmt;
        FinallyStmt.StmtType = TEXT("Finally");
        FinallyStmt.Text = TEXT("");

        FAstStatementInfo FinallyBody = ParseCompoundStatement();
        FinallyStmt.Children.Add(FinallyBody);

        TryStmt.Children.Add(FinallyStmt);
    }

    return TryStmt;
}

/**
 * 解析复合语句（代码块 { ... }）
 * @return 语句 AST 节点 
 */
FAstStatementInfo FIrStatementParser::ParseCompoundStatement()
{
    ExpectToken(EStmtTokenType::Punctuation, TEXT("{"));

    FAstStatementInfo BlockStmt;
    BlockStmt.StmtType = TEXT("Block");
    BlockStmt.Text = TEXT("");
    BlockStmt.Children = ParseStatementList();

    ExpectToken(EStmtTokenType::Punctuation, TEXT("}"));
    return BlockStmt;
}

// ===== 辅助方法实现 =====

/**
 * 解析函数调用参数列表 
 * @param OutArgs 输出参数表达式列表 
 */
void FIrStatementParser::ParseArgumentList(TArray<FAstStatementInfo>& OutArgs)
{
    if (IsAtEnd() || MatchToken(EStmtTokenType::Punctuation, TEXT(")")))
    {
        return;
    }

    OutArgs.Add(ParseAssignmentExpression());

    while (!IsAtEnd() && MatchToken(EStmtTokenType::Punctuation, TEXT(",")))
    {
        AdvanceToken(); /* 跳过 , */
        OutArgs.Add(ParseAssignmentExpression());
    }
}

/**
 * 解析类型名 
 * 支持命名空间限定（A::B）、模板参数（TArray<int>）、指针/引用修饰符（*、&）
 * @return 类型名字符串 
 */
FString FIrStatementParser::ParseTypeName()
{
    FString TypeName;

    /* 跳过类型修饰符 */
    while (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier
        && GetTypeModifiers().Contains(CurrentToken().Text))
    {
        if (!TypeName.IsEmpty()) TypeName += TEXT(" ");
        TypeName += CurrentToken().Text;
        AdvanceToken();
    }

    /* 解析基本类型名 */
    if (IsAtEnd() || CurrentToken().Type != EStmtTokenType::Identifier)
    {
        return TypeName;
    }

    if (!TypeName.IsEmpty()) TypeName += TEXT(" ");
    TypeName += CurrentToken().Text;
    AdvanceToken();

    /* 处理命名空间/类限定符 */
    while (!IsAtEnd() && MatchToken(EStmtTokenType::Punctuation, TEXT("::")))
    {
        TypeName += TEXT("::");
        AdvanceToken();
        if (!IsAtEnd() && CurrentToken().Type == EStmtTokenType::Identifier)
        {
            TypeName += CurrentToken().Text;
            AdvanceToken();
        }
    }

    /* 处理模板参数 */
    if (!IsAtEnd() && MatchToken(EStmtTokenType::Operator, TEXT("<")))
    {
        TypeName += ParseTemplateIdentifier();
    }

    /* 处理指针/引用修饰符 */
    while (!IsAtEnd())
    {
        if (MatchToken(EStmtTokenType::Operator, TEXT("*")))
        {
            TypeName += TEXT("*");
            AdvanceToken();
        }
        else if (MatchToken(EStmtTokenType::Operator, TEXT("&")))
        {
            TypeName += TEXT("&");
            AdvanceToken();
            /* 右值引用 && */
            if (MatchToken(EStmtTokenType::Operator, TEXT("&")))
            {
                TypeName += TEXT("&");
                AdvanceToken();
            }
        }
        else if (CurrentToken().Type == EStmtTokenType::Identifier
            && CurrentToken().Text == TEXT("const"))
        {
            TypeName += TEXT(" const");
            AdvanceToken();
        }
        else
        {
            break;
        }
    }

    return TypeName;
}

/**
 * 解析带模板参数的标识符 
 * 处理 <...> 中的模板参数，包括嵌套模板 
 * @return 完整标识符（含模板参数）
 */
FString FIrStatementParser::ParseTemplateIdentifier()
{
    FString Result = TEXT("<");
    AdvanceToken(); /* 跳过 < */

    int32 Depth = 1;
    while (!IsAtEnd() && Depth > 0)
    {
        if (MatchToken(EStmtTokenType::Operator, TEXT("<")) || MatchToken(EStmtTokenType::Operator, TEXT("<<")))
        {
            Depth++;
            Result += CurrentToken().Text;
            AdvanceToken();
        }
        else if (MatchToken(EStmtTokenType::Operator, TEXT(">")) || MatchToken(EStmtTokenType::Operator, TEXT(">>")))
        {
            Depth--;
            if (Depth > 0)
            {
                Result += CurrentToken().Text;
            }
            else
            {
                Result += TEXT(">");
            }
            AdvanceToken();
        }
        else if (MatchToken(EStmtTokenType::Punctuation, TEXT(",")))
        {
            Result += TEXT(", ");
            AdvanceToken();
            /* 跳过空白 */
        }
        else
        {
            /* 模板参数内容 */
            if (CurrentToken().Type == EStmtTokenType::Identifier)
            {
                /* 可能是类型名，递归解析 */
                FString ParamType = ParseTypeName();
                Result += ParamType;
            }
            else
            {
                Result += CurrentToken().Text;
                AdvanceToken();
            }
        }
    }

    return Result;
}

/**
 * 尝试将标识符解析为已知变量/参数/字段的引用 
 * @param Identifier 标识符名称 
 * @param OutStmt 输出 AST 节点 
 * @return true 表示成功解析为已知引用 
 */
bool FIrStatementParser::TryResolveIdentifier(const FString& Identifier, FAstStatementInfo& OutStmt)
{
    /* 检查是否为局部变量 */
    const int32* LocalIdx = KnownLocals.Find(Identifier);
    if (LocalIdx != nullptr)
    {
        OutStmt.StmtType = TEXT("LdLoc");
        OutStmt.Text = FString::FromInt(*LocalIdx);
        return true;
    }

    /* 检查是否为参数 */
    const int32* ParamIdx = KnownParams.Find(Identifier);
    if (ParamIdx != nullptr)
    {
        OutStmt.StmtType = TEXT("LdArg");
        OutStmt.Text = FString::FromInt(*ParamIdx);
        return true;
    }

    /* 检查是否为实例字段 */
    const FString* FieldType = KnownFields.Find(Identifier);
    if (FieldType != nullptr)
    {
        /* 实例字段需要 this 引用 */
        FAstStatementInfo ThisExpr;
        ThisExpr.StmtType = TEXT("LdThis");
        ThisExpr.Text = TEXT("this");

        OutStmt.StmtType = TEXT("LdFld");
        OutStmt.Text = Identifier;
        OutStmt.Children.Add(ThisExpr);
        return true;
    }

    /* 检查是否为当前类的静态字段（通过类名限定） */
    if (!CurrentClassName.IsEmpty())
    {
        FString StaticFieldName = CurrentClassName + TEXT("::") + Identifier;
        const FString* StaticFieldType = KnownFields.Find(StaticFieldName);
        if (StaticFieldType != nullptr)
        {
            OutStmt.StmtType = TEXT("LdSFld");
            OutStmt.Text = StaticFieldName;
            return true;
        }
    }

    return false;
}

/**
 * 识别 UE 特有模式并生成对应 AST 节点 
 * @param Expr 已解析的基础表达式 
 * @param MethodName 方法名 
 * @return 如果匹配 UE 模式则返回转换后的表达式，否则返回原表达式 
 */
FAstStatementInfo FIrStatementParser::TryParseUnrealPattern(const FAstStatementInfo& Expr, const FString& MethodName)
{
    /* TArray::Add */
    if (MethodName == TEXT("Add"))
    {
        /* 检查调用对象是否为 TArray 类型 */
        if (Expr.Children.Num() >= 2)
        {
            FAstStatementInfo Result;
            Result.StmtType = TEXT("UeTArrayAdd");
            Result.Text = TEXT("Add");
            /* Children[0] = 对象引用，Children[1] = 参数 */
            Result.Children.Add(Expr.Children[0]);
            if (Expr.Children.Num() >= 2)
            {
                Result.Children.Add(Expr.Children[1]);
            }
            return Result;
        }
    }

    /* TArray::Remove */
    if (MethodName == TEXT("Remove"))
    {
        if (Expr.Children.Num() >= 2)
        {
            FAstStatementInfo Result;
            Result.StmtType = TEXT("UeTArrayRemove");
            Result.Text = TEXT("Remove");
            Result.Children.Add(Expr.Children[0]);
            if (Expr.Children.Num() >= 2)
            {
                Result.Children.Add(Expr.Children[1]);
            }
            return Result;
        }
    }

    /* TArray::Num */
    if (MethodName == TEXT("Num"))
    {
        if (Expr.Children.Num() >= 1)
        {
            FAstStatementInfo Result;
            Result.StmtType = TEXT("UeTArrayNum");
            Result.Text = TEXT("Num");
            Result.Children.Add(Expr.Children[0]);
            return Result;
        }
    }

    /* TSharedPtr::Get / TUniquePtr::Get */
    if (MethodName == TEXT("Get"))
    {
        if (Expr.Children.Num() >= 1)
        {
            FAstStatementInfo Result;
            Result.StmtType = TEXT("UeSharedPtrGet");
            Result.Text = TEXT("Get");
            Result.Children.Add(Expr.Children[0]);
            return Result;
        }
    }

    /* SpawnActor / SpawnActorDeferred */
    if (MethodName == TEXT("SpawnActor") || MethodName == TEXT("SpawnActorDeferred"))
    {
        FAstStatementInfo Result;
        Result.StmtType = TEXT("Call");
        Result.Text = TEXT("UeSpawn_") + MethodName;
        Result.Children = Expr.Children;
        return Result;
    }

    /* BindDelegate / BindUFunction / BindUObject */
    if (MethodName == TEXT("BindDelegate") || MethodName == TEXT("BindUFunction")
        || MethodName == TEXT("BindUObject") || MethodName == TEXT("BindDynamic")
        || MethodName == TEXT("AddDynamic") || MethodName == TEXT("AddUnique"))
    {
        FAstStatementInfo Result;
        Result.StmtType = TEXT("UeBindDelegate");
        Result.Text = MethodName;
        Result.Children = Expr.Children;
        return Result;
    }

    /* GetWorld / GetGameInstance 等 UE 常用方法 */
    if (MethodName == TEXT("GetWorld") || MethodName == TEXT("GetGameInstance")
        || MethodName == TEXT("GetGameState") || MethodName == TEXT("GetPlayerController")
        || MethodName == TEXT("GetPawn") || MethodName == TEXT("GetCharacter"))
    {
        /* 保持为普通 Call，不转换 */
    }

    return Expr;
}

/**
 * 判断当前词法单元是否为类型名 
 * @return true 表示当前词法单元为类型名 
 */
bool FIrStatementParser::IsTypeName() const
{
    if (CurrentToken().Type != EStmtTokenType::Identifier)
    {
        return false;
    }

    const FString& Text = CurrentToken().Text;

    /* 检查内建类型 */
    if (GetBuiltinTypes().Contains(Text))
    {
        return true;
    }

    /* 检查已知类型 */
    if (KnownTypes.Contains(Text))
    {
        return true;
    }

    /* 以大写字母 A/U/F/S/E/I/T 开头的常见 UE 类型 */
    if (Text.Len() > 1)
    {
        TCHAR FirstChar = Text[0];
        if (FirstChar == TEXT('A') || FirstChar == TEXT('U') || FirstChar == TEXT('F')
            || FirstChar == TEXT('S') || FirstChar == TEXT('E') || FirstChar == TEXT('I')
            || FirstChar == TEXT('T'))
        {
            /* 检查第二个字符是否也是大写（UE 命名约定） */
            TCHAR SecondChar = Text[1];
            if (FChar::IsUpper(SecondChar))
            {
                return true;
            }
        }
    }

    return false;
}

/**
 * 判断当前词法单元是否为类型修饰符 
 * @return true 表示当前词法单元为类型修饰符 
 */
bool FIrStatementParser::IsTypeModifier() const
{
    if (CurrentToken().Type != EStmtTokenType::Identifier)
    {
        return false;
    }
    return GetTypeModifiers().Contains(CurrentToken().Text);
}

/**
 * 判断当前位置是否为声明语句的起始 
 * 通过检查词法单元序列是否匹配 "类型名 标识符" 模式来判断 
 * @return true 表示当前位置是声明语句的起始 
 */
bool FIrStatementParser::IsDeclarationStart()
{
    int32 SavedIndex = TokenIndex;

    /* 跳过声明修饰符 */
    while (TokenIndex < Tokens.Num() - 1
        && Tokens[TokenIndex].Type == EStmtTokenType::Identifier
        && GetDeclModifiers().Contains(Tokens[TokenIndex].Text))
    {
        TokenIndex++;
    }

    /* 检查是否为类型名 */
    bool bResult = false;
    if (TokenIndex < Tokens.Num() - 1
        && Tokens[TokenIndex].Type == EStmtTokenType::Identifier)
    {
        const FString& Text = Tokens[TokenIndex].Text;

        /* 内建类型或已知类型 */
        if (GetBuiltinTypes().Contains(Text) || KnownTypes.Contains(Text))
        {
            /* 检查类型名后面是否跟着标识符（变量名）或 * 或 & 或 :: */
            int32 AfterTypeIndex = TokenIndex + 1;

            /* 跳过模板参数 */
            if (AfterTypeIndex < Tokens.Num() - 1
                && Tokens[AfterTypeIndex].Type == EStmtTokenType::Operator
                && Tokens[AfterTypeIndex].Text == TEXT("<"))
            {
                int32 Depth = 1;
                AfterTypeIndex++;
                while (AfterTypeIndex < Tokens.Num() - 1 && Depth > 0)
                {
                    if (Tokens[AfterTypeIndex].Text == TEXT("<")) Depth++;
                    else if (Tokens[AfterTypeIndex].Text == TEXT(">")) Depth--;
                    AfterTypeIndex++;
                }
            }

            /* 跳过 :: 限定符 */
            while (AfterTypeIndex < Tokens.Num() - 1
                && Tokens[AfterTypeIndex].Type == EStmtTokenType::Punctuation
                && Tokens[AfterTypeIndex].Text == TEXT("::"))
            {
                AfterTypeIndex += 2; /* 跳过 :: 和限定名 */
                /* 跳过模板参数 */
                if (AfterTypeIndex < Tokens.Num() - 1
                    && Tokens[AfterTypeIndex].Type == EStmtTokenType::Operator
                    && Tokens[AfterTypeIndex].Text == TEXT("<"))
                {
                    int32 Depth = 1;
                    AfterTypeIndex++;
                    while (AfterTypeIndex < Tokens.Num() - 1 && Depth > 0)
                    {
                        if (Tokens[AfterTypeIndex].Text == TEXT("<")) Depth++;
                        else if (Tokens[AfterTypeIndex].Text == TEXT(">")) Depth--;
                        AfterTypeIndex++;
                    }
                }
            }

            /* 跳过指针/引用修饰符 */
            while (AfterTypeIndex < Tokens.Num() - 1
                && (Tokens[AfterTypeIndex].Text == TEXT("*")
                    || Tokens[AfterTypeIndex].Text == TEXT("&")))
            {
                AfterTypeIndex++;
            }

            /* 检查后面是否为标识符（变量名） */
            if (AfterTypeIndex < Tokens.Num() - 1
                && Tokens[AfterTypeIndex].Type == EStmtTokenType::Identifier)
            {
                /* 排除一些关键字 */
                const FString& NextText = Tokens[AfterTypeIndex].Text;
                if (NextText != TEXT("const") && NextText != TEXT("volatile")
                    && NextText != TEXT("static") && NextText != TEXT("mutable")
                    && NextText != TEXT("constexpr"))
                {
                    bResult = true;
                }
            }
        }

        /* UE 命名约定：A/U/F/S/E/I/T 开头 + 大写字母 */
        if (!bResult && Text.Len() > 1)
        {
            TCHAR FirstChar = Text[0];
            TCHAR SecondChar = Text[1];
            if ((FirstChar == TEXT('A') || FirstChar == TEXT('U') || FirstChar == TEXT('F')
                || FirstChar == TEXT('S') || FirstChar == TEXT('E') || FirstChar == TEXT('I')
                || FirstChar == TEXT('T'))
                && FChar::IsUpper(SecondChar))
            {
                /* 检查后面是否为标识符 */
                int32 AfterTypeIndex = TokenIndex + 1;
                /* 跳过模板参数 */
                if (AfterTypeIndex < Tokens.Num() - 1
                    && Tokens[AfterTypeIndex].Type == EStmtTokenType::Operator
                    && Tokens[AfterTypeIndex].Text == TEXT("<"))
                {
                    int32 Depth = 1;
                    AfterTypeIndex++;
                    while (AfterTypeIndex < Tokens.Num() - 1 && Depth > 0)
                    {
                        if (Tokens[AfterTypeIndex].Text == TEXT("<")) Depth++;
                        else if (Tokens[AfterTypeIndex].Text == TEXT(">")) Depth--;
                        AfterTypeIndex++;
                    }
                }
                /* 跳过指针/引用 */
                while (AfterTypeIndex < Tokens.Num() - 1
                    && (Tokens[AfterTypeIndex].Text == TEXT("*")
                        || Tokens[AfterTypeIndex].Text == TEXT("&")))
                {
                    AfterTypeIndex++;
                }
                if (AfterTypeIndex < Tokens.Num() - 1
                    && Tokens[AfterTypeIndex].Type == EStmtTokenType::Identifier)
                {
                    const FString& NextText = Tokens[AfterTypeIndex].Text;
                    if (NextText != TEXT("const") && NextText != TEXT("volatile")
                        && NextText != TEXT("static") && NextText != TEXT("mutable"))
                    {
                        bResult = true;
                    }
                }
            }
        }
    }

    TokenIndex = SavedIndex;
    return bResult;
}
