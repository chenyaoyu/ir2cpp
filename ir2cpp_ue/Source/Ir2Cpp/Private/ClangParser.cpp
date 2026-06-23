#include "ClangParser.h"
#include "AstVisitor.h"
#include "StatementParser.h"

/**
 * 构造函数，初始化成员 
 */
FIrClangParser::FIrClangParser()
    : AstData(nullptr)
    , bInitialized(false)
{
}

/**
 * 析构函数，释放资源 
 */
FIrClangParser::~FIrClangParser()
{
    Shutdown();
}

/**
 * 初始化解析器（配置 Clang 参数）
 * 构建传递给 Clang/LibTooling 的命令行参数列表，
 * 包含头文件搜索路径（-I）和预处理器宏定义（-D）
 * @param Config 解析器配置
 * @return true 表示初始化成功
 */
bool FIrClangParser::Initialize(const FClangParserConfig& Config)
{
    if (bInitialized)
    {
        return true;
    }

    ParserConfig = Config;

    /* 构建 Clang 命令行参数列表 */
    ParserConfig.ClangArgs.Reset();

    /* 添加头文件搜索路径 */
    for (const FString& IncludePath : ParserConfig.IncludePaths)
    {
        ParserConfig.ClangArgs.Add(TEXT("-I") + IncludePath);
    }

    /* 添加预处理器宏定义 */
    for (const FString& Predef : ParserConfig.PreprocessorDefs)
    {
        ParserConfig.ClangArgs.Add(TEXT("-D") + Predef);
    }

    /* 添加 C++ 标准选项 */
    ParserConfig.ClangArgs.Add(TEXT("-std=c++17"));

    /* 添加 UE 特有宏定义 */
    ParserConfig.ClangArgs.Add(TEXT("-D__IR2CPP_PARSER__=1"));

    /* 创建 AST 数据对象 */
    AstData = new FAstData();
    if (!AstData)
    {
        Errors.Add(TEXT("Failed to allocate AST data"));
        return false;
    }

    bInitialized = true;
    return true;
}

/**
 * 关闭解析器，释放 AST 数据 
 */
void FIrClangParser::Shutdown()
{
    if (AstData)
    {
        delete AstData;
        AstData = nullptr;
    }
    bInitialized = false;
    Errors.Reset();
}

/**
 * 解析所有配置的源文件
 * 遍历 SourceFiles 列表，对每个源文件执行 Clang AST 解析。
 * 解析流程：
 * 1. 构建 Clang 编译实例（CompilerInstance）
 * 2. 设置编译选项（HeaderSearchOptions、PreprocessorOptions、LangOptions）
 * 3. 创建 AST 消费者（ASTConsumer）和递归访问器（RecursiveASTVisitor）
 * 4. 遍历 AST 节点，提取 CXXRecordDecl（类定义）、CXXMethodDecl（方法定义）、
 *    FieldDecl（字段定义）、FunctionDecl（全局函数）等信息
 * 5. 将提取结果填充到 FAstData 结构
 * @return true 表示所有文件解析成功
 */
bool FIrClangParser::ParseAll()
{
    if (!bInitialized)
    {
        Errors.Add(TEXT("Parser not initialized"));
        return false;
    }

    if (ParserConfig.SourceFiles.Num() == 0)
    {
        Errors.Add(TEXT("No source files to parse"));
        return false;
    }

    bool bAllSuccess = true;

    for (const FString& SourceFile : ParserConfig.SourceFiles)
    {
        if (ParserConfig.bVerboseLogging)
        {
            UE_LOG(LogTemp, Log, TEXT("Parsing source file: %s"), *SourceFile);
        }

        /* 检查源文件是否存在 */
        if (!FPaths::FileExists(SourceFile))
        {
            Errors.Add(FString::Printf(TEXT("Source file not found: %s"), *SourceFile));
            bAllSuccess = false;
            continue;
        }

        /*
         * Clang/LibTooling 解析框架
         *
         * 完整的 Clang 集成需要以下步骤：
         * 1. 创建 clang::tooling::CompilationDatabase（从 compile_commands.json 或固定参数）
         * 2. 创建 clang::tooling::ClangTool，传入编译数据库和源文件
         * 3. 创建自定义 ASTFrontendAction，在其中创建 ASTConsumer
         * 4. 在 ASTConsumer::HandleTranslationUnit 中使用 RecursiveASTVisitor 遍历 AST
         * 5. 从 CXXRecordDecl 提取类信息 → FAstClassInfo
         * 6. 从 CXXMethodDecl 提取方法信息 → FAstMethodInfo
         * 7. 从 FieldDecl 提取字段信息 → FAstFieldInfo
         * 8. 从 FunctionDecl 提取全局函数 → FAstMethodInfo
         * 9. 从 EnumDecl 提取枚举定义
         *
         * 由于 UE5 插件环境中无法直接链接 Clang/LibTooling 库，
         * 当前采用基于正则+词法分析的混合文本解析方案，
         * 后续可升级为 Clang 集成
         */

        /* 将源文件记录到 AST 数据中 */
        AstData->SourceFiles.Add(SourceFile);

        /* 执行文本解析，提取类/方法/字段/宏信息 */
        if (!ParseFile(SourceFile))
        {
            bAllSuccess = false;
        }

        /*
         * Clang AST 遍历回调框架
         *
         * 以下是 Clang RecursiveASTVisitor 的典型回调结构，
         * 后续集成 Clang/LibTooling 时将实现为真正的 AST 访问器：
         *
         * class AstVisitorCallback : public clang::RecursiveASTVisitor<AstVisitorCallback>
         * {
         * public:
         *     // 访问类/结构体声明
         *     bool VisitCXXRecordDecl(clang::CXXRecordDecl* Decl)
         *     {
         *         FAstClassInfo ClassInfo;
         *         ClassInfo.ClassName = Decl->getNameAsString().c_str();
         *         ClassInfo.bIsStruct = Decl->isStruct();
         *         ClassInfo.bIsAbstract = Decl->isAbstract();
         *         // 提取父类信息
         *         for (const auto& Base : Decl->bases())
         *         {
         *             ClassInfo.ParentClassName = Base.getType()->getAsCXXRecordDecl()->getNameAsString().c_str();
         *             break; // 仅取第一个父类
         *         }
         *         // 提取模板参数
         *         if (auto* Tmpl = Decl->getDescribedClassTemplate())
         *         {
         *             for (const auto* Param : Tmpl->getTemplateParameters()->asArray())
         *             {
         *                 ClassInfo.TemplateParams.Add(Param->getNameAsString().c_str());
         *             }
         *         }
         *         // 提取 UCLASS 标记（从注释或属性中解析）
         *         ParseUClassMarker(Decl, ClassInfo);
         *         AstData->Classes.Add(ClassInfo);
         *         return true;
         *     }
         *
         *     // 访问方法声明
         *     bool VisitCXXMethodDecl(clang::CXXMethodDecl* Decl)
         *     {
         *         FAstMethodInfo MethodInfo;
         *         MethodInfo.MethodName = Decl->getNameAsString().c_str();
         *         MethodInfo.ReturnType = Decl->getReturnType().getAsString().c_str();
         *         MethodInfo.bIsStatic = Decl->isStatic();
         *         MethodInfo.bIsVirtual = Decl->isVirtual();
         *         MethodInfo.bIsPureVirtual = Decl->isPureVirtual();
         *         MethodInfo.bIsConst = Decl->isConst();
         *         MethodInfo.bIsConstructor = isa<clang::CXXConstructorDecl>(Decl);
         *         MethodInfo.bIsDestructor = isa<clang::CXXDestructorDecl>(Decl);
         *         // 提取参数信息
         *         for (const auto* Param : Decl->parameters())
         *         {
         *             TPair<FString, FString> ParamInfo;
         *             ParamInfo.Key = Param->getType().getAsString().c_str();
         *             ParamInfo.Value = Param->getNameAsString().c_str();
         *             MethodInfo.Parameters.Add(ParamInfo);
         *         }
         *         // 提取 UFUNCTION 标记
         *         ParseUFunctionMarker(Decl, MethodInfo);
         *         // 提取方法体语句
         *         if (Decl->hasBody())
         *         {
         *             ParseStmt(Decl->getBody(), MethodInfo.Body);
         *         }
         *         return true;
         *     }
         *
         *     // 访问字段声明
         *     bool VisitFieldDecl(clang::FieldDecl* Decl)
         *     {
         *         FAstFieldInfo FieldInfo;
         *         FieldInfo.FieldName = Decl->getNameAsString().c_str();
         *         FieldInfo.FieldType = Decl->getType().getAsString().c_str();
         *         FieldInfo.bIsStatic = false; // FieldDecl 为实例字段
         *         // 提取 UPROPERTY 标记
         *         ParseUPropertyMarker(Decl, FieldInfo);
         *         return true;
         *     }
         *
         *     // 访问全局函数声明
         *     bool VisitFunctionDecl(clang::FunctionDecl* Decl)
         *     {
         *         if (Decl->isInCXXRecordDecl()) return true; // 跳过类方法
         *         FAstMethodInfo FuncInfo;
         *         FuncInfo.MethodName = Decl->getNameAsString().c_str();
         *         FuncInfo.ReturnType = Decl->getReturnType().getAsString().c_str();
         *         FuncInfo.bIsStatic = true;
         *         // 提取参数和方法体
         *         return true;
         *     }
         *
         *     // 访问枚举声明
         *     bool VisitEnumDecl(clang::EnumDecl* Decl)
         *     {
         *         FString EnumName = Decl->getNameAsString().c_str();
         *         AstData->Enums.Add(EnumName);
         *         return true;
         *     }
         * };
         */
    }

    return bAllSuccess;
}

/**
 * 获取解析后的 AST 数据
 * @return AST 数据的常引用
 */
const FAstData& FIrClangParser::GetAstData() const
{
    check(AstData != nullptr);
    return *AstData;
}

/**
 * 获取解析错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrClangParser::GetErrors() const
{
    return Errors;
}

/**
 * 判断字符是否为 C++ 标识符字符
 * @param Ch 待判断字符
 * @return true 表示为标识符字符（字母、数字、下划线）
 */
bool FIrClangParser::IsIdentifierChar(TCHAR Ch)
{
    return FChar::IsAlnum(Ch) || Ch == TEXT('_');
}

/**
 * 从源码指定位置提取标识符
 * @param Source 源码文本
 * @param InOutPos 输入起始位置，输出标识符结束位置
 * @return 提取到的标识符字符串
 */
FString FIrClangParser::ExtractIdentifier(const FString& Source, int32_t& InOutPos)
{
    FString Result;
    while (InOutPos < Source.Len() && IsIdentifierChar(Source[InOutPos]))
    {
        Result += Source[InOutPos];
        InOutPos++;
    }
    return Result;
}

/**
 * 跳过空白和注释，返回下一个有效位置
 * 跳过空格、制表符、换行符、单行注释（//）和多行注释（/* * /）
 * @param Source 源码文本
 * @param Pos 起始位置
 * @return 下一个有效字符的位置
 */
int32_t FIrClangParser::SkipWhitespaceAndComments(const FString& Source, int32_t Pos)
{
    while (Pos < Source.Len())
    {
        TCHAR Ch = Source[Pos];
        /* 跳过空白字符 */
        if (Ch == TEXT(' ') || Ch == TEXT('\t') || Ch == TEXT('\r') || Ch == TEXT('\n'))
        {
            Pos++;
            continue;
        }
        /* 跳过单行注释 */
        if (Pos + 1 < Source.Len() && Source[Pos] == TEXT('/') && Source[Pos + 1] == TEXT('/'))
        {
            Pos += 2;
            while (Pos < Source.Len() && Source[Pos] != TEXT('\n'))
            {
                Pos++;
            }
            continue;
        }
        /* 跳过多行注释 */
        if (Pos + 1 < Source.Len() && Source[Pos] == TEXT('/') && Source[Pos + 1] == TEXT('*'))
        {
            Pos += 2;
            while (Pos + 1 < Source.Len())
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
        break;
    }
    return Pos;
}

/**
 * 从宏标记文本中提取键值参数
 * 解析格式如 UCLASS(ClassGroup=Custom, meta=(...)) 的参数列表
 * @param MacroText 宏标记文本（括号内的部分）
 * @param OutParams 输出的键值参数映射
 */
void FIrClangParser::ParseMacroParams(const FString& MacroText, TMap<FString, FString>& OutParams)
{
    int32_t Pos = 0;
    while (Pos < MacroText.Len())
    {
        /* 跳过空白 */
        Pos = SkipWhitespaceAndComments(MacroText, Pos);
        if (Pos >= MacroText.Len())
        {
            break;
        }

        /* 提取参数名 */
        FString Key = ExtractIdentifier(MacroText, Pos);
        if (Key.IsEmpty())
        {
            Pos++;
            continue;
        }

        /* 跳过空白 */
        Pos = SkipWhitespaceAndComments(MacroText, Pos);

        /* 检查是否有等号 */
        if (Pos < MacroText.Len() && MacroText[Pos] == TEXT('='))
        {
            Pos++;
            Pos = SkipWhitespaceAndComments(MacroText, Pos);

            /* 提取参数值 */
            FString Value;
            int32_t ParenDepth = 0;
            while (Pos < MacroText.Len())
            {
                TCHAR Ch = MacroText[Pos];
                if (Ch == TEXT('('))
                {
                    ParenDepth++;
                    Value += Ch;
                    Pos++;
                }
                else if (Ch == TEXT(')'))
                {
                    if (ParenDepth > 0)
                    {
                        ParenDepth--;
                        Value += Ch;
                        Pos++;
                    }
                    else
                    {
                        break;
                    }
                }
                else if (Ch == TEXT(',') && ParenDepth == 0)
                {
                    break;
                }
                else
                {
                    Value += Ch;
                    Pos++;
                }
            }
            Value.TrimStartAndEndInline();
            OutParams.Add(Key, Value);
        }
        else
        {
            /* 无值的标志参数，存储为空字符串 */
            OutParams.Add(Key, TEXT(""));
        }

        /* 跳过逗号 */
        Pos = SkipWhitespaceAndComments(MacroText, Pos);
        if (Pos < MacroText.Len() && MacroText[Pos] == TEXT(','))
        {
            Pos++;
        }
    }
}

/**
 * 解析 UE 反射宏到类信息
 * 识别 UCLASS 宏标记并提取参数
 * @param Line 源码行文本
 * @param OutClass 输出的类信息
 */
void FIrClangParser::ParseUnrealMacros(const FString& Line, FAstClassInfo& OutClass)
{
    /* 匹配 UCLASS(...) 宏 */
    int32_t MacroPos = Line.Find(TEXT("UCLASS"));
    if (MacroPos != INDEX_NONE)
    {
        OutClass.bHasUClass = true;
        int32_t ParenStart = Line.Find(TEXT("("), ESearchCase::IgnoreCase, ESearchDir::FromStart, MacroPos + 6);
        if (ParenStart != INDEX_NONE)
        {
            int32_t ParenEnd = ParenStart + 1;
            int32_t Depth = 1;
            while (ParenEnd < Line.Len() && Depth > 0)
            {
                if (Line[ParenEnd] == TEXT('(')) Depth++;
                else if (Line[ParenEnd] == TEXT(')')) Depth--;
                ParenEnd++;
            }
            FString ParamsText = Line.Mid(ParenStart + 1, ParenEnd - ParenStart - 2);
            ParseMacroParams(ParamsText, OutClass.UClassParams);
        }
    }
}

/**
 * 解析 UE 反射宏到方法信息
 * 识别 UFUNCTION/UPARAM 宏标记并提取参数
 * @param Line 源码行文本
 * @param OutMethod 输出的方法信息
 */
void FIrClangParser::ParseUnrealMethodMacros(const FString& Line, FAstMethodInfo& OutMethod)
{
    /* 匹配 UFUNCTION(...) 宏 */
    int32_t MacroPos = Line.Find(TEXT("UFUNCTION"));
    if (MacroPos != INDEX_NONE)
    {
        OutMethod.bHasUFunction = true;
        int32_t ParenStart = Line.Find(TEXT("("), ESearchCase::IgnoreCase, ESearchDir::FromStart, MacroPos + 9);
        if (ParenStart != INDEX_NONE)
        {
            int32_t ParenEnd = ParenStart + 1;
            int32_t Depth = 1;
            while (ParenEnd < Line.Len() && Depth > 0)
            {
                if (Line[ParenEnd] == TEXT('(')) Depth++;
                else if (Line[ParenEnd] == TEXT(')')) Depth--;
                ParenEnd++;
            }
            FString ParamsText = Line.Mid(ParenStart + 1, ParenEnd - ParenStart - 2);
            ParseMacroParams(ParamsText, OutMethod.UFunctionParams);
        }
    }
}

/**
 * 解析 UE 反射宏到字段信息
 * 识别 UPROPERTY 宏标记并提取参数
 * @param Line 源码行文本
 * @param OutField 输出的字段信息
 */
void FIrClangParser::ParseUnrealFieldMacros(const FString& Line, FAstFieldInfo& OutField)
{
    /* 匹配 UPROPERTY(...) 宏 */
    int32_t MacroPos = Line.Find(TEXT("UPROPERTY"));
    if (MacroPos != INDEX_NONE)
    {
        OutField.bHasUProperty = true;
        int32_t ParenStart = Line.Find(TEXT("("), ESearchCase::IgnoreCase, ESearchDir::FromStart, MacroPos + 9);
        if (ParenStart != INDEX_NONE)
        {
            int32_t ParenEnd = ParenStart + 1;
            int32_t Depth = 1;
            while (ParenEnd < Line.Len() && Depth > 0)
            {
                if (Line[ParenEnd] == TEXT('(')) Depth++;
                else if (Line[ParenEnd] == TEXT(')')) Depth--;
                ParenEnd++;
            }
            FString ParamsText = Line.Mid(ParenStart + 1, ParenEnd - ParenStart - 2);
            ParseMacroParams(ParamsText, OutField.UPropertyParams);
        }
    }
}

/**
 * 解析类声明行
 * 识别 class/struct 定义，提取类名、基类、模板参数、抽象标记
 * 支持格式：
 *   class CLASS_API ClassName : public BaseClass
 *   struct ClassName : public BaseClass
 *   class CLASS_API ClassName final : public BaseClass
 * @param Line 源码行文本
 * @param OutClass 输出的类信息
 * @return true 表示成功解析类声明
 */
bool FIrClangParser::ParseClassDeclaration(const FString& Line, FAstClassInfo& OutClass)
{
    int32_t Pos = 0;
    int32_t LineLen = Line.Len();

    /* 查找 class 或 struct 关键字 */
    int32_t ClassKeywordPos = INDEX_NONE;
    bool bIsStruct = false;

    int32_t ClassPos = Line.Find(TEXT("class "));
    int32_t StructPos = Line.Find(TEXT("struct "));

    if (ClassPos != INDEX_NONE && (StructPos == INDEX_NONE || ClassPos < StructPos))
    {
        ClassKeywordPos = ClassPos;
        bIsStruct = false;
    }
    else if (StructPos != INDEX_NONE)
    {
        ClassKeywordPos = StructPos;
        bIsStruct = true;
    }

    if (ClassKeywordPos == INDEX_NONE)
    {
        return false;
    }

    OutClass.bIsStruct = bIsStruct;
    Pos = ClassKeywordPos + (bIsStruct ? 7 : 6);

    /* 跳过空白 */
    Pos = SkipWhitespaceAndComments(Line, Pos);

    /* 跳过导出宏（如 CLASS_API, IR2CPP_API 等） */
    while (Pos < LineLen && Line[Pos] == TEXT('_'))
    {
        /* 跳过以下划线开头的宏标识符 */
        while (Pos < LineLen && IsIdentifierChar(Line[Pos]))
        {
            Pos++;
        }
        Pos = SkipWhitespaceAndComments(Line, Pos);
    }

    /* 跳过可能的属性说明符如 final/abstract */
    while (Pos < LineLen)
    {
        FString Word = ExtractIdentifier(Line, Pos);
        if (Word == TEXT("final"))
        {
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (Word == TEXT("abstract"))
        {
            OutClass.bIsAbstract = true;
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (Word == TEXT("alignas"))
        {
            /* 跳过 alignas(...) */
            Pos = SkipWhitespaceAndComments(Line, Pos);
            if (Pos < LineLen && Line[Pos] == TEXT('('))
            {
                int32_t Depth = 1;
                Pos++;
                while (Pos < LineLen && Depth > 0)
                {
                    if (Line[Pos] == TEXT('(')) Depth++;
                    else if (Line[Pos] == TEXT(')')) Depth--;
                    Pos++;
                }
            }
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (!Word.IsEmpty())
        {
            /* 这应该是类名 */
            OutClass.ClassName = Word;
            break;
        }
        break;
    }

    if (OutClass.ClassName.IsEmpty())
    {
        return false;
    }

    /* 检查模板参数 */
    Pos = SkipWhitespaceAndComments(Line, Pos);
    if (Pos < LineLen && Line[Pos] == TEXT('<'))
    {
        int32_t Depth = 1;
        Pos++;
        while (Pos < LineLen && Depth > 0)
        {
            if (Line[Pos] == TEXT('<')) Depth++;
            else if (Line[Pos] == TEXT('>')) Depth--;
            else if (Depth == 1 && Line[Pos] == TEXT(','))
            {
                /* 模板参数分隔 */
            }
            Pos++;
        }
    }

    /* 检查继承关系 */
    Pos = SkipWhitespaceAndComments(Line, Pos);
    if (Pos < LineLen && Line[Pos] == TEXT(':'))
    {
        Pos++;
        Pos = SkipWhitespaceAndComments(Line, Pos);

        /* 解析基类列表 */
        while (Pos < LineLen)
        {
            /* 跳过访问修饰符 */
            FString AccessWord = ExtractIdentifier(Line, Pos);
            if (AccessWord == TEXT("public") || AccessWord == TEXT("protected") || AccessWord == TEXT("private") || AccessWord == TEXT("virtual"))
            {
                Pos = SkipWhitespaceAndComments(Line, Pos);
                continue;
            }

            if (!AccessWord.IsEmpty())
            {
                /* 这可能是基类名 */
                FString BaseName = AccessWord;

                /* 处理模板基类 */
                Pos = SkipWhitespaceAndComments(Line, Pos);
                if (Pos < LineLen && Line[Pos] == TEXT('<'))
                {
                    int32_t Depth = 1;
                    BaseName += TEXT("<");
                    Pos++;
                    while (Pos < LineLen && Depth > 0)
                    {
                        if (Line[Pos] == TEXT('<')) Depth++;
                        else if (Line[Pos] == TEXT('>')) Depth--;
                        BaseName += Line[Pos];
                        Pos++;
                    }
                }

                /* 取第一个基类作为父类 */
                if (OutClass.ParentClassName.IsEmpty())
                {
                    OutClass.ParentClassName = BaseName;
                }
            }

            /* 跳过逗号继续解析下一个基类 */
            Pos = SkipWhitespaceAndComments(Line, Pos);
            if (Pos < LineLen && Line[Pos] == TEXT(','))
            {
                Pos++;
                Pos = SkipWhitespaceAndComments(Line, Pos);
                continue;
            }
            break;
        }
    }

    return true;
}

/**
 * 解析方法声明行
 * 识别方法定义，提取返回类型、方法名、参数列表、修饰符
 * 支持格式：
 *   void FuncName();
 *   static int32_t FuncName(const FString& Param);
 *   virtual bool FuncName() const;
 *   virtual void FuncName() const override;
 *   FORCEINLINE void FuncName();
 * @param Line 源码行文本
 * @param OutMethod 输出的方法信息
 * @return true 表示成功解析方法声明
 */
bool FIrClangParser::ParseMethodDeclaration(const FString& Line, FAstMethodInfo& OutMethod)
{
    int32_t Pos = 0;
    int32_t LineLen = Line.Len();

    /* 跳过前导空白 */
    Pos = SkipWhitespaceAndComments(Line, Pos);

    /* 跳过常见的 UE 宏前缀 */
    TArray<FString> SkipPrefixes = {
        TEXT("FORCEINLINE"), TEXT("inline"), TEXT("UFUNCTION"),
        TEXT("BLUEPRINTIMPLEMENTABLEEVENT"), TEXT("BlueprintImplementableEvent"),
        TEXT("BlueprintNativeEvent"), TEXT("K2_CALLCONVENTION")
    };

    bool bFoundPrefix = true;
    while (bFoundPrefix)
    {
        bFoundPrefix = false;
        for (const FString& Prefix : SkipPrefixes)
        {
            if (Pos + Prefix.Len() <= LineLen && Line.Mid(Pos, Prefix.Len()) == Prefix)
            {
                Pos += Prefix.Len();
                /* 跳过宏的括号参数 */
                Pos = SkipWhitespaceAndComments(Line, Pos);
                if (Pos < LineLen && Line[Pos] == TEXT('('))
                {
                    int32_t Depth = 1;
                    Pos++;
                    while (Pos < LineLen && Depth > 0)
                    {
                        if (Line[Pos] == TEXT('(')) Depth++;
                        else if (Line[Pos] == TEXT(')')) Depth--;
                        Pos++;
                    }
                }
                Pos = SkipWhitespaceAndComments(Line, Pos);
                bFoundPrefix = true;
                break;
            }
        }
    }

    /* 解析修饰符 */
    while (Pos < LineLen)
    {
        FString Word = ExtractIdentifier(Line, Pos);
        if (Word == TEXT("static"))
        {
            OutMethod.bIsStatic = true;
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (Word == TEXT("virtual"))
        {
            OutMethod.bIsVirtual = true;
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (Word == TEXT("explicit") || Word == TEXT("friend") || Word == TEXT("constexpr"))
        {
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (!Word.IsEmpty())
        {
            /* 可能是返回类型的开始 */
            /* 回退 Pos 到该词开头，交给返回类型解析处理 */
            Pos -= Word.Len();
            break;
        }
        break;
    }

    /* 解析返回类型 */
    FString ReturnType;
    while (Pos < LineLen)
    {
        Pos = SkipWhitespaceAndComments(Line, Pos);
        if (Pos >= LineLen)
        {
            break;
        }

        /* 检查是否到达方法名（下一个标识符后面跟着 ( 或 :: ） */
        int32_t SavedPos = Pos;
        FString Word = ExtractIdentifier(Line, Pos);

        if (Word.IsEmpty())
        {
            /* 可能是特殊字符如 * 或 & */
            if (Line[SavedPos] == TEXT('*') || Line[SavedPos] == TEXT('&'))
            {
                ReturnType += Line[SavedPos];
                Pos = SavedPos + 1;
                continue;
            }
            break;
        }

        /* 检查下一个非空白字符是否为 ( 或 :: ，表示这是方法名 */
        int32_t AfterWordPos = Pos;
        AfterWordPos = SkipWhitespaceAndComments(Line, AfterWordPos);

        bool bIsMethodName = false;
        if (AfterWordPos < LineLen && Line[AfterWordPos] == TEXT('('))
        {
            bIsMethodName = true;
        }
        else if (AfterWordPos + 1 < LineLen && Line[AfterWordPos] == TEXT(':') && Line[AfterWordPos + 1] == TEXT(':'))
        {
            /* 类名限定符，如 ClassName::MethodName */
            ReturnType += Word + TEXT("::");
            Pos = AfterWordPos + 2;
            continue;
        }

        if (bIsMethodName)
        {
            /* Word 是方法名 */
            OutMethod.MethodName = Word;

            /* 检查是否为构造函数或析构函数 */
            if (Word.StartsWith(TEXT("~")) || Word == TEXT("dtor"))
            {
                OutMethod.bIsDestructor = true;
            }
            else if (CurrentClass && Word == CurrentClass->ClassName)
            {
                OutMethod.bIsConstructor = true;
            }

            /* 返回类型 */
            ReturnType.TrimStartAndEndInline();
            OutMethod.ReturnType = ReturnType;
            if (OutMethod.bIsConstructor || OutMethod.bIsDestructor)
            {
                OutMethod.ReturnType = TEXT("");
            }

            /* 解析参数列表 */
            Pos = AfterWordPos + 1; /* 跳过 ( */
            int32_t ParenDepth = 1;
            FString ParamText;
            while (Pos < LineLen && ParenDepth > 0)
            {
                if (Line[Pos] == TEXT('(')) ParenDepth++;
                else if (Line[Pos] == TEXT(')'))
                {
                    ParenDepth--;
                    if (ParenDepth == 0) break;
                }
                ParamText += Line[Pos];
                Pos++;
            }
            Pos++; /* 跳过 ) */

            /* 解析参数文本为参数列表 */
            if (!ParamText.IsEmpty())
            {
                TArray<FString> ParamParts;
                int32_t ParamPos = 0;
                int32_t AngleDepth = 0;
                FString CurrentParam;
                while (ParamPos < ParamText.Len())
                {
                    TCHAR Ch = ParamText[ParamPos];
                    if (Ch == TEXT('<')) AngleDepth++;
                    else if (Ch == TEXT('>')) AngleDepth--;
                    else if (Ch == TEXT(',') && AngleDepth == 0)
                    {
                        CurrentParam.TrimStartAndEndInline();
                        if (!CurrentParam.IsEmpty())
                        {
                            ParamParts.Add(CurrentParam);
                        }
                        CurrentParam.Empty();
                        ParamPos++;
                        continue;
                    }
                    CurrentParam += Ch;
                    ParamPos++;
                }
                CurrentParam.TrimStartAndEndInline();
                if (!CurrentParam.IsEmpty())
                {
                    ParamParts.Add(CurrentParam);
                }

                /* 将每个参数分解为类型和名称 */
                for (const FString& Param : ParamParts)
                {
                    FString TrimmedParam = Param;
                    TrimmedParam.TrimStartAndEndInline();

                    /* 跳过默认值 */
                    int32_t EqualPos = INDEX_NONE;
                    int32_t AngleDepth2 = 0;
                    for (int32_t i = 0; i < TrimmedParam.Len(); i++)
                    {
                        if (TrimmedParam[i] == TEXT('<')) AngleDepth2++;
                        else if (TrimmedParam[i] == TEXT('>')) AngleDepth2--;
                        else if (TrimmedParam[i] == TEXT('=') && AngleDepth2 == 0)
                        {
                            EqualPos = i;
                            break;
                        }
                    }
                    if (EqualPos != INDEX_NONE)
                    {
                        TrimmedParam = TrimmedParam.Left(EqualPos);
                        TrimmedParam.TrimStartAndEndInline();
                    }

                    /* 从右向左找到最后一个标识符作为参数名 */
                    int32_t LastSpacePos = INDEX_NONE;
                    int32_t LastStarPos = INDEX_NONE;
                    int32_t LastAmpPos = INDEX_NONE;
                    for (int32_t i = TrimmedParam.Len() - 1; i >= 0; i--)
                    {
                        if (TrimmedParam[i] == TEXT(' ') || TrimmedParam[i] == TEXT('\t'))
                        {
                            LastSpacePos = i;
                            break;
                        }
                        if (TrimmedParam[i] == TEXT('*')) LastStarPos = i;
                        if (TrimmedParam[i] == TEXT('&')) LastAmpPos = i;
                    }

                    FString ParamType;
                    FString ParamName;
                    if (LastSpacePos != INDEX_NONE && LastSpacePos > 0)
                    {
                        ParamType = TrimmedParam.Left(LastSpacePos);
                        ParamName = TrimmedParam.Right(TrimmedParam.Len() - LastSpacePos - 1);
                    }
                    else if (LastStarPos != INDEX_NONE)
                    {
                        ParamType = TrimmedParam.Left(LastStarPos + 1);
                        ParamName = TEXT("p") + FString::FromInt(OutMethod.Parameters.Num());
                    }
                    else if (LastAmpPos != INDEX_NONE)
                    {
                        ParamType = TrimmedParam.Left(LastAmpPos + 1);
                        ParamName = TEXT("r") + FString::FromInt(OutMethod.Parameters.Num());
                    }
                    else
                    {
                        ParamType = TrimmedParam;
                        ParamName = TEXT("arg") + FString::FromInt(OutMethod.Parameters.Num());
                    }

                    ParamType.TrimStartAndEndInline();
                    ParamName.TrimStartAndEndInline();

                    /* 去除类型中的 const/static 等前缀修饰符（保留在类型中） */
                    OutMethod.Parameters.Add(TPair<FString, FString>(ParamType, ParamName));
                }
            }

            /* 解析尾部修饰符 */
            Pos = SkipWhitespaceAndComments(Line, Pos);
            while (Pos < LineLen)
            {
                FString TrailingWord = ExtractIdentifier(Line, Pos);
                if (TrailingWord == TEXT("const"))
                {
                    OutMethod.bIsConst = true;
                    Pos = SkipWhitespaceAndComments(Line, Pos);
                    continue;
                }
                if (TrailingWord == TEXT("override"))
                {
                    Pos = SkipWhitespaceAndComments(Line, Pos);
                    continue;
                }
                if (TrailingWord == TEXT("final"))
                {
                    Pos = SkipWhitespaceAndComments(Line, Pos);
                    continue;
                }
                if (TrailingWord == TEXT("pure_virtual") || TrailingWord == TEXT("abstract"))
                {
                    OutMethod.bIsPureVirtual = true;
                    Pos = SkipWhitespaceAndComments(Line, Pos);
                    continue;
                }
                /* 检查纯虚函数标记 = 0 */
                if (Pos < LineLen && Line[Pos] == TEXT('='))
                {
                    Pos++;
                    Pos = SkipWhitespaceAndComments(Line, Pos);
                    if (Pos < LineLen && Line[Pos] == TEXT('0'))
                    {
                        OutMethod.bIsPureVirtual = true;
                        Pos++;
                    }
                    break;
                }
                if (TrailingWord.IsEmpty())
                {
                    break;
                }
            }

            /* 设置访问级别 */
            OutMethod.AccessLevel = CurrentAccessLevel;

            return true;
        }
        else
        {
            /* Word 是返回类型的一部分 */
            if (!ReturnType.IsEmpty())
            {
                ReturnType += TEXT(" ");
            }
            ReturnType += Word;
            Pos = SkipWhitespaceAndComments(Line, Pos);

            /* 处理模板返回类型 */
            if (Pos < LineLen && Line[Pos] == TEXT('<'))
            {
                ReturnType += TEXT("<");
                Pos++;
                int32_t Depth = 1;
                while (Pos < LineLen && Depth > 0)
                {
                    if (Line[Pos] == TEXT('<')) Depth++;
                    else if (Line[Pos] == TEXT('>')) Depth--;
                    ReturnType += Line[Pos];
                    Pos++;
                }
                Pos = SkipWhitespaceAndComments(Line, Pos);
            }

            /* 处理指针/引用修饰符 */
            while (Pos < LineLen && (Line[Pos] == TEXT('*') || Line[Pos] == TEXT('&')))
            {
                ReturnType += Line[Pos];
                Pos++;
                Pos = SkipWhitespaceAndComments(Line, Pos);
            }
        }
    }

    return false;
}

/**
 * 解析字段声明行
 * 识别字段定义，提取类型、名称、静态修饰符
 * 支持格式：
 *   int32_t FieldName;
 *   static FString FieldName;
 *   UPROPERTY() float FieldName;
 *   TArray<FString> FieldName;
 * @param Line 源码行文本
 * @param OutField 输出的字段信息
 * @return true 表示成功解析字段声明
 */
bool FIrClangParser::ParseFieldDeclaration(const FString& Line, FAstFieldInfo& OutField)
{
    int32_t Pos = 0;
    int32_t LineLen = Line.Len();

    /* 跳过前导空白 */
    Pos = SkipWhitespaceAndComments(Line, Pos);

    /* 跳过 UPROPERTY 宏 */
    if (Line.Find(TEXT("UPROPERTY")) != INDEX_NONE)
    {
        int32_t MacroStart = Line.Find(TEXT("UPROPERTY"));
        Pos = MacroStart + 9;
        Pos = SkipWhitespaceAndComments(Line, Pos);
        if (Pos < LineLen && Line[Pos] == TEXT('('))
        {
            int32_t Depth = 1;
            Pos++;
            while (Pos < LineLen && Depth > 0)
            {
                if (Line[Pos] == TEXT('(')) Depth++;
                else if (Line[Pos] == TEXT(')')) Depth--;
                Pos++;
            }
        }
        Pos = SkipWhitespaceAndComments(Line, Pos);
    }

    /* 解析修饰符 */
    FString FieldType;
    while (Pos < LineLen)
    {
        FString Word = ExtractIdentifier(Line, Pos);
        if (Word == TEXT("static"))
        {
            OutField.bIsStatic = true;
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (Word == TEXT("mutable") || Word == TEXT("const") || Word == TEXT("constexpr")
            || Word == TEXT("volatile") || Word == TEXT("register"))
        {
            Pos = SkipWhitespaceAndComments(Line, Pos);
            continue;
        }
        if (!Word.IsEmpty())
        {
            /* 回退，交给类型解析处理 */
            Pos -= Word.Len();
            break;
        }
        break;
    }

    /* 解析字段类型 */
    while (Pos < LineLen)
    {
        Pos = SkipWhitespaceAndComments(Line, Pos);
        if (Pos >= LineLen)
        {
            break;
        }

        int32_t SavedPos = Pos;
        FString Word = ExtractIdentifier(Line, Pos);

        if (Word.IsEmpty())
        {
            /* 可能是 * 或 & */
            if (Line[SavedPos] == TEXT('*') || Line[SavedPos] == TEXT('&'))
            {
                FieldType += Line[SavedPos];
                Pos = SavedPos + 1;
                continue;
            }
            break;
        }

        /* 检查下一个非空白字符是否为标识符（表示这是类型，下一个是字段名） */
        int32_t AfterWordPos = Pos;
        AfterWordPos = SkipWhitespaceAndComments(Line, AfterWordPos);

        /* 判断 Word 是否为字段名 */
        bool bIsFieldName = false;
        if (AfterWordPos < LineLen && (Line[AfterWordPos] == TEXT(';') || Line[AfterWordPos] == TEXT('=')
            || Line[AfterWordPos] == TEXT(':') || Line[AfterWordPos] == TEXT(',')))
        {
            bIsFieldName = true;
        }
        else if (AfterWordPos < LineLen && IsIdentifierChar(Line[AfterWordPos]))
        {
            /* 下一个标识符可能是字段名，当前是类型的一部分 */
            /* 但也可能是类型名后跟字段名 */
            /* 检查再下一个 token */
            int32_t TempPos = AfterWordPos;
            FString NextWord = ExtractIdentifier(Line, TempPos);
            TempPos = SkipWhitespaceAndComments(Line, TempPos);
            if (TempPos < LineLen && (Line[TempPos] == TEXT(';') || Line[TempPos] == TEXT('=')
                || Line[TempPos] == TEXT('[') || Line[TempPos] == TEXT(':')))
            {
                /* NextWord 是字段名，Word 是类型的最后一部分 */
                bIsFieldName = false;
            }
            else
            {
                /* Word 可能是类型的一部分（如 unsigned int） */
                bIsFieldName = false;
            }
        }
        else if (AfterWordPos >= LineLen)
        {
            /* 行尾，Word 是字段名 */
            bIsFieldName = true;
        }

        if (bIsFieldName)
        {
            OutField.FieldName = Word;
            OutField.FieldType = FieldType;
            OutField.FieldType.TrimStartAndEndInline();
            OutField.AccessLevel = CurrentAccessLevel;
            return true;
        }
        else
        {
            /* Word 是类型的一部分 */
            if (!FieldType.IsEmpty())
            {
                FieldType += TEXT(" ");
            }
            FieldType += Word;

            /* 处理模板类型 */
            Pos = SkipWhitespaceAndComments(Line, Pos);
            if (Pos < LineLen && Line[Pos] == TEXT('<'))
            {
                FieldType += TEXT("<");
                Pos++;
                int32_t Depth = 1;
                while (Pos < LineLen && Depth > 0)
                {
                    if (Line[Pos] == TEXT('<')) Depth++;
                    else if (Line[Pos] == TEXT('>')) Depth--;
                    FieldType += Line[Pos];
                    Pos++;
                }
            }

            Pos = SkipWhitespaceAndComments(Line, Pos);

            /* 处理指针/引用修饰符 */
            while (Pos < LineLen && (Line[Pos] == TEXT('*') || Line[Pos] == TEXT('&')))
            {
                FieldType += Line[Pos];
                Pos++;
                Pos = SkipWhitespaceAndComments(Line, Pos);
            }
        }
    }

    return false;
}

/**
 * 提取方法体文本
 * 从指定位置开始，基于大括号匹配提取完整的方法体
 * @param Source 源码文本
 * @param StartPos 方法体起始位置（左大括号位置）
 * @param OutBody 输出的方法体文本
 * @return true 表示成功提取方法体
 */
bool FIrClangParser::ParseMethodBody(const FString& Source, int32_t StartPos, FString& OutBody)
{
    if (StartPos >= Source.Len() || Source[StartPos] != TEXT('{'))
    {
        return false;
    }

    int32_t Pos = StartPos;
    int32_t Depth = 0;
    int32_t BodyStart = StartPos;

    while (Pos < Source.Len())
    {
        TCHAR Ch = Source[Pos];

        if (Ch == TEXT('{'))
        {
            Depth++;
        }
        else if (Ch == TEXT('}'))
        {
            Depth--;
            if (Depth == 0)
            {
                /* 提取方法体（不包含外层大括号） */
                OutBody = Source.Mid(BodyStart + 1, Pos - BodyStart - 1);
                return true;
            }
        }
        else if (Ch == TEXT('/'))
        {
            /* 跳过注释 */
            if (Pos + 1 < Source.Len())
            {
                if (Source[Pos + 1] == TEXT('/'))
                {
                    /* 单行注释 */
                    Pos += 2;
                    while (Pos < Source.Len() && Source[Pos] != TEXT('\n'))
                    {
                        Pos++;
                    }
                    continue;
                }
                else if (Source[Pos + 1] == TEXT('*'))
                {
                    /* 多行注释 */
                    Pos += 2;
                    while (Pos + 1 < Source.Len())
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
            }
        }
        else if (Ch == TEXT('"'))
        {
            /* 跳过字符串字面量 */
            Pos++;
            while (Pos < Source.Len())
            {
                if (Source[Pos] == TEXT('\\'))
                {
                    Pos += 2;
                    continue;
                }
                if (Source[Pos] == TEXT('"'))
                {
                    break;
                }
                Pos++;
            }
        }
        else if (Ch == TEXT('\''))
        {
            /* 跳过字符字面量 */
            Pos++;
            while (Pos < Source.Len())
            {
                if (Source[Pos] == TEXT('\\'))
                {
                    Pos += 2;
                    continue;
                }
                if (Source[Pos] == TEXT('\''))
                {
                    break;
                }
                Pos++;
            }
        }

        Pos++;
    }

    return false;
}

/**
 * 将语句文本转换为 AST 语句节点
 * 简化的语句分析，识别常见语句模式
 * @param StmtText 语句文本
 * @param OutStmt 输出的语句信息
 */
void FIrClangParser::TokenizeStatement(const FString& StmtText, FAstStatementInfo& OutStmt)
{
    FString TrimmedText = StmtText;
    TrimmedText.TrimStartAndEndInline();

    if (TrimmedText.IsEmpty())
    {
        OutStmt.StmtType = TEXT("Empty");
        return;
    }

    /* 识别 return 语句 */
    if (TrimmedText.StartsWith(TEXT("return")))
    {
        OutStmt.StmtType = TEXT("Return");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 if 语句 */
    if (TrimmedText.StartsWith(TEXT("if")))
    {
        OutStmt.StmtType = TEXT("If");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 else 语句 */
    if (TrimmedText.StartsWith(TEXT("else")))
    {
        OutStmt.StmtType = TEXT("Else");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 for 语句 */
    if (TrimmedText.StartsWith(TEXT("for")))
    {
        OutStmt.StmtType = TEXT("For");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 while 语句 */
    if (TrimmedText.StartsWith(TEXT("while")))
    {
        OutStmt.StmtType = TEXT("While");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 do 语句 */
    if (TrimmedText.StartsWith(TEXT("do")))
    {
        OutStmt.StmtType = TEXT("Do");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 switch 语句 */
    if (TrimmedText.StartsWith(TEXT("switch")))
    {
        OutStmt.StmtType = TEXT("Switch");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 break 语句 */
    if (TrimmedText.StartsWith(TEXT("break")))
    {
        OutStmt.StmtType = TEXT("Break");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 continue 语句 */
    if (TrimmedText.StartsWith(TEXT("continue")))
    {
        OutStmt.StmtType = TEXT("Continue");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 try 语句 */
    if (TrimmedText.StartsWith(TEXT("try")))
    {
        OutStmt.StmtType = TEXT("Try");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 catch 语句 */
    if (TrimmedText.StartsWith(TEXT("catch")))
    {
        OutStmt.StmtType = TEXT("Catch");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 throw 语句 */
    if (TrimmedText.StartsWith(TEXT("throw")))
    {
        OutStmt.StmtType = TEXT("Throw");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别 new 表达式 */
    if (TrimmedText.Contains(TEXT("new ")))
    {
        OutStmt.StmtType = TEXT("NewObj");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别方法调用表达式 */
    if (TrimmedText.Contains(TEXT("(")) && TrimmedText.Contains(TEXT(")")))
    {
        OutStmt.StmtType = TEXT("Call");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 识别赋值表达式 */
    if (TrimmedText.Contains(TEXT("=")) && !TrimmedText.Contains(TEXT("==")))
    {
        OutStmt.StmtType = TEXT("Assign");
        OutStmt.Text = TrimmedText;
        return;
    }

    /* 默认为表达式语句 */
    OutStmt.StmtType = TEXT("Expr");
    OutStmt.Text = TrimmedText;
}

/**
 * 解析单个源文件
 * 读取文件内容，逐行分析提取类/方法/字段/枚举/宏信息
 * 解析流程：
 * 1. 读取文件全部内容
 * 2. 逐行扫描，识别 UE 反射宏标记
 * 3. 识别 class/struct 定义
 * 4. 识别方法声明和方法体
 * 5. 识别字段声明
 * 6. 识别枚举定义
 * 7. 识别访问修饰符
 * @param FilePath 源文件路径
 * @return true 表示解析成功
 */
bool FIrClangParser::ParseFile(const FString& FilePath)
{
    /* 读取文件内容 */
    FString FileContent;
    if (!FFileHelper::LoadFileToString(FileContent, *FilePath))
    {
        Errors.Add(FString::Printf(TEXT("Failed to read source file: %s"), *FilePath));
        return false;
    }

    /* 重置当前解析状态 */
    CurrentClass = nullptr;
    CurrentAccessLevel = TEXT("private"); /* C++ 默认访问级别 */

    /* 按行解析 */
    TArray<FString> Lines;
    FileContent.ParseIntoArrayLines(Lines);

    /* 缓存前一行的宏标记信息 */
    bool bPendingUClass = false;
    FString PendingUClassLine;
    bool bPendingUFunction = false;
    FString PendingUFunctionLine;
    bool bPendingUProperty = false;
    FString PendingUPropertyLine;

    for (int32_t LineIdx = 0; LineIdx < Lines.Num(); LineIdx++)
    {
        FString Line = Lines[LineIdx];
        Line.TrimStartAndEndInline();

        /* 跳过空行 */
        if (Line.IsEmpty())
        {
            continue;
        }

        /* 跳过纯注释行 */
        if (Line.StartsWith(TEXT("//")) || Line.StartsWith(TEXT("/*")) || Line.StartsWith(TEXT("*")))
        {
            continue;
        }

        /* 跳过预处理指令（但保留宏标记） */
        if (Line.StartsWith(TEXT("#")))
        {
            continue;
        }

        /* 检测 UE 反射宏标记 */
        if (Line.Contains(TEXT("UCLASS")))
        {
            bPendingUClass = true;
            PendingUClassLine = Line;
            /* 如果同一行包含 class 定义，直接处理 */
            if (Line.Contains(TEXT("class ")) || Line.Contains(TEXT("struct ")))
            {
                /* 在同一行，先处理宏再处理类 */
            }
            else
            {
                continue;
            }
        }

        if (Line.Contains(TEXT("UFUNCTION")))
        {
            bPendingUFunction = true;
            PendingUFunctionLine = Line;
            if (!Line.Contains(TEXT("(")) || Line.EndsWith(TEXT(")")))
            {
                /* 宏独占一行 */
                continue;
            }
        }

        if (Line.Contains(TEXT("UPROPERTY")))
        {
            bPendingUProperty = true;
            PendingUPropertyLine = Line;
            if (!Line.Contains(TEXT("(")) || Line.EndsWith(TEXT(")")))
            {
                continue;
            }
        }

        /* 检测访问修饰符 */
        if (Line == TEXT("public:") || Line.StartsWith(TEXT("public:")))
        {
            CurrentAccessLevel = TEXT("public");
            continue;
        }
        if (Line == TEXT("protected:") || Line.StartsWith(TEXT("protected:")))
        {
            CurrentAccessLevel = TEXT("protected");
            continue;
        }
        if (Line == TEXT("private:") || Line.StartsWith(TEXT("private:")))
        {
            CurrentAccessLevel = TEXT("private");
            continue;
        }

        /* 检测类/结构体定义 */
        if (Line.Contains(TEXT("class ")) || Line.Contains(TEXT("struct ")))
        {
            /* 排除前向声明（以 ; 结尾且无继承） */
            bool bIsForwardDecl = Line.EndsWith(TEXT(";")) && !Line.Contains(TEXT(":"));
            /* 排除在注释中的 class/struct */
            if (!bIsForwardDecl)
            {
                FAstClassInfo NewClass;
                if (ParseClassDeclaration(Line, NewClass))
                {
                    /* 应用挂起的 UCLASS 宏 */
                    if (bPendingUClass)
                    {
                        ParseUnrealMacros(PendingUClassLine, NewClass);
                        bPendingUClass = false;
                    }

                    /* 添加到 AST 数据 */
                    AstData->Classes.Add(NewClass);
                    CurrentClass = &AstData->Classes.Last();

                    if (ParserConfig.bVerboseLogging)
                    {
                        UE_LOG(LogTemp, Log, TEXT("  Found class: %s (parent: %s)"),
                            *NewClass.ClassName, *NewClass.ParentClassName);
                    }
                    continue;
                }
            }
        }

        /* 检测枚举定义 */
        if (Line.Contains(TEXT("enum ")) && !Line.Contains(TEXT("enum class")))
        {
            /* 旧式枚举 */
            int32_t EnumPos = Line.Find(TEXT("enum "));
            int32_t NamePos = EnumPos + 5;
            while (NamePos < Line.Len() && Line[NamePos] == TEXT(' '))
            {
                NamePos++;
            }
            FString EnumName = ExtractIdentifier(Line, NamePos);
            if (!EnumName.IsEmpty())
            {
                AstData->Enums.Add(EnumName);
            }
        }
        if (Line.Contains(TEXT("enum class")))
        {
            int32_t EnumPos = Line.Find(TEXT("enum class"));
            int32_t NamePos = EnumPos + 10;
            while (NamePos < Line.Len() && Line[NamePos] == TEXT(' '))
            {
                NamePos++;
            }
            FString EnumName = ExtractIdentifier(Line, NamePos);
            if (!EnumName.IsEmpty())
            {
                AstData->Enums.Add(EnumName);
            }
        }

        /* 如果当前在类内部，检测方法和字段 */
        if (CurrentClass)
        {
            /* 检测方法声明（包含括号的行） */
            bool bLooksLikeMethod = Line.Contains(TEXT("(")) && Line.Contains(TEXT(")"))
                && !Line.Contains(TEXT("UCLASS")) && !Line.Contains(TEXT("UPROPERTY"))
                && !Line.StartsWith(TEXT("//"));

            if (bLooksLikeMethod)
            {
                FAstMethodInfo NewMethod;
                if (ParseMethodDeclaration(Line, NewMethod))
                {
                    /* 应用挂起的 UFUNCTION 宏 */
                    if (bPendingUFunction)
                    {
                        ParseUnrealMethodMacros(PendingUFunctionLine, NewMethod);
                        bPendingUFunction = false;
                    }

                    /* 检查是否有方法体（同一行或下一行有 {） */
                    int32_t BracePos = Line.Find(TEXT("{"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
                    if (BracePos != INDEX_NONE)
                    {
                        /* 方法体在同一行开始，需要从源码中提取 */
                        /* 计算源码中的偏移位置 */
                        int32_t SourceOffset = 0;
                        for (int32_t i = 0; i < LineIdx; i++)
                        {
                            SourceOffset += Lines[i].Len() + 1; /* +1 for newline */
                        }
                        SourceOffset += BracePos;

                        FString MethodBodyText;
                        if (ParseMethodBody(FileContent, SourceOffset, MethodBodyText))
                        {
                            /* 使用 StatementParser 解析方法体为结构化 AST 语句树 */
                            FIrStatementParser StmtParser;
                            StmtParser.SetCurrentClass(CurrentClass ? CurrentClass->ClassName : TEXT(""));
                            StmtParser.SetCurrentMethod(&NewMethod);

                            /* 收集已知字段信息 */
                            TMap<FString, FString> FieldTypes;
                            if (CurrentClass)
                            {
                                for (const FAstFieldInfo& F : CurrentClass->Fields)
                                {
                                    FieldTypes.Add(F.FieldName, F.FieldType);
                                }
                            }
                            StmtParser.SetKnownFields(FieldTypes);

                            /* 收集已知参数信息 */
                            TMap<FString, int32> ParamIndices;
                            for (int32_t pi = 0; pi < NewMethod.Parameters.Num(); ++pi)
                            {
                                ParamIndices.Add(NewMethod.Parameters[pi].Value, pi);
                            }
                            StmtParser.SetKnownParams(ParamIndices);

                            TArray<FAstStatementInfo> ParsedStmts;
                            if (StmtParser.ParseMethodBody(MethodBodyText, ParsedStmts))
                            {
                                NewMethod.Body = ParsedStmts;
                            }
                            else
                            {
                                /* StatementParser 解析失败时回退到逐行 TokenizeStatement */
                                for (const FString& Err : StmtParser.GetErrors())
                                {
                                    if (ParserConfig.bVerboseLogging)
                                    {
                                        UE_LOG(LogTemp, Warning, TEXT("  StatementParser warning: %s"), *Err);
                                    }
                                }
                                TArray<FString> StmtLines;
                                MethodBodyText.ParseIntoArrayLines(StmtLines);
                                for (const FString& StmtLine : StmtLines)
                                {
                                    FString TrimmedStmt = StmtLine;
                                    TrimmedStmt.TrimStartAndEndInline();
                                    if (!TrimmedStmt.IsEmpty())
                                    {
                                        FAstStatementInfo StmtInfo;
                                        TokenizeStatement(TrimmedStmt, StmtInfo);
                                        NewMethod.Body.Add(StmtInfo);
                                    }
                                }
                            }
                        }
                    }
                    else if (Line.EndsWith(TEXT(";")) || Line.Contains(TEXT("= 0")))
                    {
                        /* 纯声明或纯虚函数，无方法体 */
                    }
                    else
                    {
                        /* 方法体可能在后续行，查找左大括号 */
                        int32_t SearchLineIdx = LineIdx + 1;
                        while (SearchLineIdx < Lines.Num())
                        {
                            FString SearchLine = Lines[SearchLineIdx];
                            SearchLine.TrimStartAndEndInline();
                            int32_t FoundBrace = SearchLine.Find(TEXT("{"));
                            if (FoundBrace != INDEX_NONE)
                            {
                                /* 计算源码偏移 */
                                int32_t SourceOffset = 0;
                                for (int32_t i = 0; i < SearchLineIdx; i++)
                                {
                                    SourceOffset += Lines[i].Len() + 1;
                                }
                                SourceOffset += FoundBrace;

                                FString MethodBodyText;
                                if (ParseMethodBody(FileContent, SourceOffset, MethodBodyText))
                                {
                                    /* 使用 StatementParser 解析方法体为结构化 AST 语句树 */
                                    FIrStatementParser StmtParser;
                                    StmtParser.SetCurrentClass(CurrentClass ? CurrentClass->ClassName : TEXT(""));
                                    StmtParser.SetCurrentMethod(&NewMethod);

                                    /* 收集已知字段信息 */
                                    TMap<FString, FString> FieldTypes;
                                    if (CurrentClass)
                                    {
                                        for (const FAstFieldInfo& F : CurrentClass->Fields)
                                        {
                                            FieldTypes.Add(F.FieldName, F.FieldType);
                                        }
                                    }
                                    StmtParser.SetKnownFields(FieldTypes);

                                    /* 收集已知参数信息 */
                                    TMap<FString, int32> ParamIndices;
                                    for (int32_t pi = 0; pi < NewMethod.Parameters.Num(); ++pi)
                                    {
                                        ParamIndices.Add(NewMethod.Parameters[pi].Value, pi);
                                    }
                                    StmtParser.SetKnownParams(ParamIndices);

                                    TArray<FAstStatementInfo> ParsedStmts;
                                    if (StmtParser.ParseMethodBody(MethodBodyText, ParsedStmts))
                                    {
                                        NewMethod.Body = ParsedStmts;
                                    }
                                    else
                                    {
                                        /* StatementParser 解析失败时回退到逐行 TokenizeStatement */
                                        for (const FString& Err : StmtParser.GetErrors())
                                        {
                                            if (ParserConfig.bVerboseLogging)
                                            {
                                                UE_LOG(LogTemp, Warning, TEXT("  StatementParser warning: %s"), *Err);
                                            }
                                        }
                                        TArray<FString> StmtLines;
                                        MethodBodyText.ParseIntoArrayLines(StmtLines);
                                        for (const FString& StmtLine : StmtLines)
                                        {
                                            FString TrimmedStmt = StmtLine;
                                            TrimmedStmt.TrimStartAndEndInline();
                                            if (!TrimmedStmt.IsEmpty())
                                            {
                                                FAstStatementInfo StmtInfo;
                                                TokenizeStatement(TrimmedStmt, StmtInfo);
                                                NewMethod.Body.Add(StmtInfo);
                                            }
                                        }
                                    }
                                }
                                break;
                            }
                            /* 检查是否为纯声明（以 ; 结尾） */
                            if (SearchLine.EndsWith(TEXT(";")))
                            {
                                break;
                            }
                            SearchLineIdx++;
                        }
                    }

                    CurrentClass->Methods.Add(NewMethod);

                    if (ParserConfig.bVerboseLogging)
                    {
                        UE_LOG(LogTemp, Log, TEXT("  Found method: %s::%s"),
                            *CurrentClass->ClassName, *NewMethod.MethodName);
                    }
                    continue;
                }
            }

            /* 检测字段声明（以分号结尾，非方法声明） */
            if (Line.EndsWith(TEXT(";")) && !Line.Contains(TEXT("(")) && !Line.Contains(TEXT(")"))
                && !Line.Contains(TEXT("class ")) && !Line.Contains(TEXT("struct "))
                && !Line.Contains(TEXT("enum ")) && !Line.Contains(TEXT("typedef "))
                && !Line.Contains(TEXT("using ")) && !Line.Contains(TEXT("friend "))
                && !Line.StartsWith(TEXT("//")))
            {
                FAstFieldInfo NewField;
                if (ParseFieldDeclaration(Line, NewField))
                {
                    /* 应用挂起的 UPROPERTY 宏 */
                    if (bPendingUProperty)
                    {
                        ParseUnrealFieldMacros(PendingUPropertyLine, NewField);
                        bPendingUProperty = false;
                    }

                    CurrentClass->Fields.Add(NewField);

                    if (ParserConfig.bVerboseLogging)
                    {
                        UE_LOG(LogTemp, Log, TEXT("  Found field: %s::%s (%s)"),
                            *CurrentClass->ClassName, *NewField.FieldName, *NewField.FieldType);
                    }
                    continue;
                }
            }
        }
        else
        {
            /* 不在任何类内部，检测全局函数 */
            if (Line.Contains(TEXT("(")) && Line.Contains(TEXT(")"))
                && !Line.Contains(TEXT("class ")) && !Line.Contains(TEXT("struct "))
                && !Line.StartsWith(TEXT("//")) && !Line.StartsWith(TEXT("#")))
            {
                FAstMethodInfo GlobalFunc;
                if (ParseMethodDeclaration(Line, GlobalFunc))
                {
                    /* 应用挂起的 UFUNCTION 宏 */
                    if (bPendingUFunction)
                    {
                        ParseUnrealMethodMacros(PendingUFunctionLine, GlobalFunc);
                        bPendingUFunction = false;
                    }

                    GlobalFunc.AccessLevel = TEXT("public");
                    AstData->GlobalFunctions.Add(GlobalFunc);

                    if (ParserConfig.bVerboseLogging)
                    {
                        UE_LOG(LogTemp, Log, TEXT("  Found global function: %s"), *GlobalFunc.MethodName);
                    }
                    continue;
                }
            }
        }

        /* 清除挂起的宏标记（如果未匹配到声明） */
        if (!bPendingUClass && !bPendingUFunction && !bPendingUProperty)
        {
            /* 没有挂起的宏，无需处理 */
        }
    }

    return true;
}
