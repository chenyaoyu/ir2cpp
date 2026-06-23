#include "IrGenerator.h"
#include "AstVisitor.h"
#include "IrNameKey.h"

/**
 * 构造函数 
 */
FIrGenerator::FIrGenerator()
{
}

/**
 * 析构函数 
 */
FIrGenerator::~FIrGenerator()
{
}

/**
 * 设置全局类型定义表
 * @param InTypeDefs 类型定义数组引用
 * @param InStringTable 全局字符串表引用，用于解析 NameStringRef
 */
void FIrGenerator::SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs, const TArray<FString>& InStringTable)
{
    TypeDefs = &InTypeDefs;
    StringTable = &InStringTable;
    BuildTypeNameCache();
}

/**
 * 设置全局方法定义表
 * @param InMethodDefs 方法定义数组引用
 * @param InStringTable 全局字符串表引用，用于解析 NameStringRef
 */
void FIrGenerator::SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs, const TArray<FString>& InStringTable)
{
    MethodDefs = &InMethodDefs;
    StringTable = &InStringTable;
    BuildMethodNameCache();
}

/**
 * 设置全局字段定义表
 * @param InFieldDefs 字段定义数组引用
 * @param InStringTable 全局字符串表引用，用于解析 NameStringRef
 */
void FIrGenerator::SetFieldDefs(const TArray<FIrpFieldDefinition>& InFieldDefs, const TArray<FString>& InStringTable)
{
    FieldDefs = &InFieldDefs;
    StringTable = &InStringTable;
    BuildFieldNameCache();
}

/**
 * 为指定方法生成栈式 IR
 * 创建 FIrpMethod，初始化 FIrGenerationContext，
 * 遍历方法体语句，逐条翻译为 IR 指令
 * @param MethodInfo 方法的 AST 信息
 * @param ClassName 所属类名
 * @param OutMethod 输出的 IR 方法
 * @return true 表示生成成功
 */
bool FIrGenerator::GenerateMethod(const FAstMethodInfo& MethodInfo,
                                   const FString& ClassName,
                                   FIrpMethod& OutMethod)
{
    Errors.Reset();

    /* 初始化 IR 方法结构 */
    FMemory::Memzero(&OutMethod, sizeof(FIrpMethod));
    OutMethod.MethodDefIndex = INDEX_NONE;
    OutMethod.LocalCount = 0;
    OutMethod.ParamCount = MethodInfo.Parameters.Num();
    OutMethod.RegCount = 0;
    OutMethod.Instructions.Reset();
    OutMethod.ExHandlers.Reset();
    OutMethod.LocalTypes.Reset();
    OutMethod.ParamTypes.Reset();
    OutMethod.ReturnType = ResolveStackType(MethodInfo.ReturnType);

    /* 初始化生成上下文 */
    FIrGenerationContext Ctx;
    Ctx.StackDepth = 0;
    Ctx.MaxStackDepth = 0;
    Ctx.StackTypes.Reset();
    Ctx.LocalCount = 0;
    Ctx.ParamCount = MethodInfo.Parameters.Num();
    Ctx.RegCount = 0;
    Ctx.StringConstants.Reset();
    Ctx.TypeReferences.Reset();
    Ctx.MethodReferences.Reset();
    Ctx.FieldReferences.Reset();

    /* 设置参数类型数组 */
    for (int32_t i = 0; i < MethodInfo.Parameters.Num(); ++i)
    {
        EIrpStackType ParamType = ResolveStackType(MethodInfo.Parameters[i].Key);
        OutMethod.ParamTypes.Add(ParamType);
    }

    /* 非静态方法，第 0 个参数为 this 指针 */
    if (!MethodInfo.bIsStatic)
    {
        OutMethod.ParamCount = MethodInfo.Parameters.Num() + 1;
        OutMethod.ParamTypes.Insert(EIrpStackType::Obj, 0);
    }

    /* 抽象方法无方法体，直接返回 */
    if (MethodInfo.bIsPureVirtual || MethodInfo.Body.Num() == 0)
    {
        OutMethod.LocalCount = Ctx.LocalCount;
        OutMethod.RegCount = Ctx.RegCount;
        return true;
    }

    /* 遍历方法体语句，逐条翻译为 IR 指令 */
    for (const FAstStatementInfo& Stmt : MethodInfo.Body)
    {
        GenerateStatement(Stmt, Ctx, OutMethod);
    }

    /* 方法末尾自动补返回指令 */
    if (OutMethod.Instructions.Num() > 0)
    {
        const FIrpInstruction& LastInst = OutMethod.Instructions.Last();
        /* 如果最后一条指令不是返回或跳转，则补一条 Ret */
        if (LastInst.Opcode != EIrpOpcode::IrpRet
            && LastInst.Opcode != EIrpOpcode::IrpBr
            && LastInst.Opcode != EIrpOpcode::IrpThrow
            && LastInst.Opcode != EIrpOpcode::IrpLeave)
        {
            Emit(EIrpOpcode::IrpRet, Ctx, OutMethod);
        }
    }
    else
    {
        /* 空方法体，生成一条 Ret */
        Emit(EIrpOpcode::IrpRet, Ctx, OutMethod);
    }

    /* 写回上下文统计信息 */
    OutMethod.LocalCount = Ctx.LocalCount;
    OutMethod.RegCount = Ctx.RegCount;

    /* 设置局部变量类型数组：保留 Decl 语句期间记录的真实类型
     * 注意：GenerateStatement 的 Decl 分支已经将真实类型 Add 到 OutMethod.LocalTypes 中，
     * 这里只补充未记录类型的局部变量（默认为 I4），不重置已有类型 */
    for (int32_t i = OutMethod.LocalTypes.Num(); i < Ctx.LocalCount; ++i)
    {
        OutMethod.LocalTypes.Add(EIrpStackType::I4);
    }

    return Errors.Num() == 0;
}

/**
 * 为指定类型生成所有方法的栈式 IR
 * 遍历类中的所有方法，逐一调用 GenerateMethod
 * @param ClassInfo 类的 AST 信息
 * @param OutMethods 输出的 IR 方法列表
 * @return true 表示所有方法均生成成功
 */
bool FIrGenerator::GenerateTypeMethods(const FAstClassInfo& ClassInfo,
                                        TArray<FIrpMethod>& OutMethods)
{
    Errors.Reset();
    OutMethods.Reset();

    bool bAllSuccess = true;

    for (const FAstMethodInfo& MethodInfo : ClassInfo.Methods)
    {
        FIrpMethod Method;
        if (!GenerateMethod(MethodInfo, ClassInfo.ClassName, Method))
        {
            bAllSuccess = false;
            Errors.Add(FString::Printf(TEXT("Failed to generate IR for method: %s::%s"),
                *ClassInfo.ClassName, *MethodInfo.MethodName));
        }
        OutMethods.Add(Method);
    }

    return bAllSuccess;
}

/**
 * 获取生成错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrGenerator::GetErrors() const
{
    return Errors;
}

/**
 * 生成表达式 IR（递归下降）
 * 根据语句类型分发到具体生成函数
 * @param Expr 表达式的 AST 语句信息
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateExpression(const FAstStatementInfo& Expr,
                                       FIrGenerationContext& Ctx,
                                       FIrpMethod& OutMethod)
{
    if (Expr.StmtType == TEXT("IntLiteral"))
    {
        /* 整数字面量 */
        int32_t Value = FCString::Atoi(*Expr.Text);
        EmitLdcI4(Value, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("FloatLiteral"))
    {
        /* 浮点字面量 */
        float Value = FCString::Atof(*Expr.Text);
        EmitLdcR4(Value, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("DoubleLiteral"))
    {
        /* 双精度浮点字面量 */
        double Value = FCString::Atod(*Expr.Text);
        EmitLdcR8(Value, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("StringLiteral"))
    {
        /* 字符串字面量，载入字符串常量索引 */
        int32_t StrIndex = Ctx.StringConstants.Num();
        Ctx.StringConstants.Add(Expr.Text);
        Emit(EIrpOpcode::IrpLdStr, Ctx, OutMethod, StrIndex);
        PushStackType(EIrpStackType::Obj, Ctx);
    }
    else if (Expr.StmtType == TEXT("NullLiteral"))
    {
        /* null 字面量 */
        Emit(EIrpOpcode::IrpLdNull, Ctx, OutMethod);
        PushStackType(EIrpStackType::Obj, Ctx);
    }
    else if (Expr.StmtType == TEXT("BoolLiteral"))
    {
        /* 布尔字面量 */
        int32_t Value = (Expr.Text == TEXT("true")) ? 1 : 0;
        EmitLdcI4(Value, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("LdLoc"))
    {
        /* 载入局部变量 */
        int32_t LocalIndex = FCString::Atoi(*Expr.Text);
        Emit(EIrpOpcode::IrpLdLoc, Ctx, OutMethod, LocalIndex);
        if (LocalIndex < OutMethod.LocalTypes.Num())
        {
            PushStackType(OutMethod.LocalTypes[LocalIndex], Ctx);
        }
        else
        {
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("LdArg"))
    {
        /* 载入参数 */
        int32_t ArgIndex = FCString::Atoi(*Expr.Text);
        Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, ArgIndex);
        if (ArgIndex < OutMethod.ParamTypes.Num())
        {
            PushStackType(OutMethod.ParamTypes[ArgIndex], Ctx);
        }
        else
        {
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("LdThis"))
    {
        /* 载入 this 指针 */
        Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, 0);
        PushStackType(EIrpStackType::Obj, Ctx);
    }
    else if (Expr.StmtType == TEXT("Call"))
    {
        /* 方法调用 */
        bool bIsVirtual = Expr.Text.Contains(TEXT("virtual"));
        GenerateCall(Expr, bIsVirtual, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("NewObj"))
    {
        /* 创建新对象 */
        GenerateNewObject(Expr, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("LdFld") || Expr.StmtType == TEXT("LdSFld"))
    {
        /* 载入字段 */
        GenerateFieldAccess(Expr, false, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("StFld") || Expr.StmtType == TEXT("StSFld"))
    {
        /* 存储字段 */
        GenerateFieldAccess(Expr, true, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("BinaryOp"))
    {
        /* 二元运算 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            EIrpStackType LeftType = PeekStackType(Ctx);

            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            EIrpStackType RightType = PopStackType(Ctx);
            LeftType = PopStackType(Ctx);

            /* 提取运算符 */
            FString Op = Expr.Text;
            if (Op == TEXT("+") || Op == TEXT("-") || Op == TEXT("*") || Op == TEXT("/")
                || Op == TEXT("%") || Op == TEXT("&") || Op == TEXT("|") || Op == TEXT("^")
                || Op == TEXT("<<") || Op == TEXT(">>"))
            {
                GenerateArithmetic(Op, LeftType, RightType, Ctx, OutMethod);
            }
            else if (Op == TEXT("==") || Op == TEXT("!=") || Op == TEXT(">") || Op == TEXT("<")
                     || Op == TEXT(">=") || Op == TEXT("<="))
            {
                GenerateComparison(Op, LeftType, RightType, Ctx, OutMethod);
            }
        }
    }
    else if (Expr.StmtType == TEXT("UnaryOp"))
    {
        /* 一元运算 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            EIrpStackType OperandType = PeekStackType(Ctx);

            const FString& Op = Expr.Text;
            if (Op == TEXT("-"))
            {
                PopStackType(Ctx);
                Emit(EIrpOpcode::IrpNeg, Ctx, OutMethod);
                PushStackType(OperandType, Ctx);
            }
            else if (Op == TEXT("!"))
            {
                PopStackType(Ctx);
                EmitLdcI4(0, Ctx, OutMethod);
                Emit(EIrpOpcode::IrpEq, Ctx, OutMethod);
                PushStackType(EIrpStackType::I4, Ctx);
            }
            else if (Op == TEXT("~"))
            {
                PopStackType(Ctx);
                Emit(EIrpOpcode::IrpNot, Ctx, OutMethod);
                PushStackType(OperandType, Ctx);
            }
        }
    }
    else if (Expr.StmtType == TEXT("Cast"))
    {
        /* 类型转换 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            EIrpStackType FromType = PopStackType(Ctx);
            EIrpStackType ToType = ResolveStackType(Expr.Text);
            GenerateConversion(FromType, ToType, Ctx, OutMethod);
        }
    }
    else if (Expr.StmtType == TEXT("Ternary"))
    {
        /* 三元条件表达式（?:）
         * IR 布局：
         *   <条件表达式>
         *   BrFalse falseLabel
         *   <true 表达式>
         *   Br endLabel
         *   falseLabel:
         *   <false 表达式>
         *   endLabel:
         */
        if (Expr.Children.Num() >= 3)
        {
            /* 条件表达式 */
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);

            int32_t FalseLabel = 0;
            int32_t EndLabel = 0;
            int32_t BrFalseIdx = OutMethod.Instructions.Num();
            Emit(EIrpOpcode::IrpBrFalse, Ctx, OutMethod, FalseLabel);

            /* true 分支 */
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            EIrpStackType ResultType = PeekStackType(Ctx);
            PopStackType(Ctx);

            int32_t BrEndIdx = OutMethod.Instructions.Num();
            Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, EndLabel);

            /* false 分支 */
            FalseLabel = OutMethod.Instructions.Num();
            OutMethod.Instructions[BrFalseIdx].Operands[0] = FalseLabel;
            GenerateExpression(Expr.Children[2], Ctx, OutMethod);
            PopStackType(Ctx);

            /* end 标签 */
            EndLabel = OutMethod.Instructions.Num();
            OutMethod.Instructions[BrEndIdx].Operands[0] = EndLabel;

            PushStackType(ResultType, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("CompoundAssign"))
    {
        /* 复合赋值运算（+=、-=、*=、/=、%=、&=、|=、^=、<<=、>>=）
         * 语义等价于：target = target op value
         * 生成 IR：先载入目标值，再载入操作数，执行运算，存储结果
         */
        if (Expr.Children.Num() >= 2)
        {
            const FAstStatementInfo& Target = Expr.Children[0];
            const FAstStatementInfo& Value = Expr.Children[1];

            /* 提取运算符（去掉末尾的 =） */
            FString Op = Expr.Text;
            if (Op.Len() > 1 && Op.EndsWith(TEXT("=")))
            {
                Op = Op.LeftChop(1);
            }

            /* 先生成目标值的载入（用于计算） */
            GenerateExpression(Target, Ctx, OutMethod);
            EIrpStackType LeftType = PeekStackType(Ctx);

            /* 生成操作数 */
            GenerateExpression(Value, Ctx, OutMethod);
            EIrpStackType RightType = PopStackType(Ctx);
            LeftType = PopStackType(Ctx);

            /* 执行运算 */
            if (Op == TEXT("+") || Op == TEXT("-") || Op == TEXT("*") || Op == TEXT("/")
                || Op == TEXT("%") || Op == TEXT("&") || Op == TEXT("|") || Op == TEXT("^")
                || Op == TEXT("<<") || Op == TEXT(">>"))
            {
                GenerateArithmetic(Op, LeftType, RightType, Ctx, OutMethod);
            }

            /* 存储结果回到目标 */
            PopStackType(Ctx);
            if (Target.StmtType == TEXT("LdLoc"))
            {
                int32_t LocalIndex = FCString::Atoi(*Target.Text);
                Emit(EIrpOpcode::IrpStLoc, Ctx, OutMethod, LocalIndex);
            }
            else if (Target.StmtType == TEXT("LdArg"))
            {
                int32_t ArgIndex = FCString::Atoi(*Target.Text);
                Emit(EIrpOpcode::IrpStArg, Ctx, OutMethod, ArgIndex);
            }
            else if (Target.StmtType == TEXT("LdFld") || Target.StmtType == TEXT("LdSFld"))
            {
                GenerateFieldAccess(Target, true, Ctx, OutMethod);
            }
        }
    }
    else if (Expr.StmtType == TEXT("UeSpawn"))
    {
        /* Spawn Unreal 对象 */
        int32_t TypeIdx = ResolveTypeRef(Expr.Text);

        /* 生成参数表达式 */
        int32_t ArgCount = 0;
        for (const FAstStatementInfo& Child : Expr.Children)
        {
            if (Child.StmtType == TEXT("Arg"))
            {
                GenerateExpression(Child, Ctx, OutMethod);
                ++ArgCount;
            }
        }

        /* 弹出参数栈类型 */
        for (int32_t i = 0; i < ArgCount; ++i)
        {
            PopStackType(Ctx);
        }

        /* 发射 UeSpawn 指令 */
        Emit(EIrpOpcode::IrpUeSpawn, Ctx, OutMethod, TypeIdx, ArgCount);
        PushStackType(EIrpStackType::Obj, Ctx);
    }
    else if (Expr.StmtType == TEXT("LdFlda"))
    {
        /* 载入字段地址 */
        int32_t FieldIdx = ResolveFieldRef(Expr.Text);
        if (Expr.Children.Num() > 0)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        else
        {
            /* 无对象引用，使用 this */
            Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, 0);
            PopStackType(Ctx);
        }
        Emit(EIrpOpcode::IrpLdFlda, Ctx, OutMethod, FieldIdx);
        PushStackType(EIrpStackType::Ptr, Ctx);
    }
    else if (Expr.StmtType == TEXT("LdElemAddr"))
    {
        /* 载入数组元素地址 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpLdElemAddr, Ctx, OutMethod);
            PushStackType(EIrpStackType::Ptr, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("Rethrow"))
    {
        /* 重新抛出当前异常 */
        Emit(EIrpOpcode::IrpRethrow, Ctx, OutMethod);
    }
    else if (Expr.StmtType == TEXT("IsInst"))
    {
        /* 类型检查（isinst） */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpIsInst, Ctx, OutMethod, TypeIdx);
            PushStackType(EIrpStackType::Obj, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("CastClass"))
    {
        /* 类型转换（castclass） */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpCastClass, Ctx, OutMethod, TypeIdx);
            PushStackType(EIrpStackType::Obj, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("Box"))
    {
        /* 装箱 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpBox, Ctx, OutMethod, TypeIdx);
            PushStackType(EIrpStackType::Obj, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("Unbox"))
    {
        /* 拆箱 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpUnbox, Ctx, OutMethod, TypeIdx);
            PushStackType(EIrpStackType::ValueType, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("NewArr"))
    {
        /* 创建数组 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpNewArr, Ctx, OutMethod, TypeIdx);
            PushStackType(EIrpStackType::Obj, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("LdElem"))
    {
        /* 载入数组元素 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpLdElem, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("StElem"))
    {
        /* 存储数组元素 */
        if (Expr.Children.Num() >= 3)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            GenerateExpression(Expr.Children[2], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpStElem, Ctx, OutMethod);
        }
    }
    else if (Expr.StmtType == TEXT("LdLen"))
    {
        /* 获取数组长度 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpLdLen, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("LdFtn"))
    {
        /* 载入函数指针 */
        int32_t MethodIdx = ResolveMethodRef(Expr.Text);
        Emit(EIrpOpcode::IrpLdFtn, Ctx, OutMethod, MethodIdx);
        PushStackType(EIrpStackType::Ptr, Ctx);
    }
    else if (Expr.StmtType == TEXT("Sizeof"))
    {
        /* 获取类型大小 */
        int32_t TypeIdx = ResolveTypeRef(Expr.Text);
        Emit(EIrpOpcode::IrpSizeof, Ctx, OutMethod, TypeIdx);
        PushStackType(EIrpStackType::I4, Ctx);
    }
    else if (Expr.StmtType == TEXT("UeGetReflected"))
    {
        /* 获取 Unreal 反射属性值 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeGetReflected, Ctx, OutMethod);
            PushStackType(EIrpStackType::Obj, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("UeSetReflected"))
    {
        /* 设置 Unreal 反射属性值 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeSetReflected, Ctx, OutMethod);
        }
    }
    else if (Expr.StmtType == TEXT("UeBindDelegate"))
    {
        /* 绑定 Unreal 委托 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeBindDelegate, Ctx, OutMethod);
        }
    }
    else if (Expr.StmtType == TEXT("UeTArrayAdd"))
    {
        /* TArray::Add */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeTArrayAdd, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("UeTArrayRemove"))
    {
        /* TArray::Remove */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeTArrayRemove, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("UeTArrayNum"))
    {
        /* TArray::Num */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeTArrayNum, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("UeSharedPtrGet"))
    {
        /* TSharedPtr::Get */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpUeSharedPtrGet, Ctx, OutMethod);
            PushStackType(EIrpStackType::Ptr, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("LdInd"))
    {
        /* 间接载入 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpLdInd, Ctx, OutMethod);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else if (Expr.StmtType == TEXT("StInd"))
    {
        /* 间接存储 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpStInd, Ctx, OutMethod);
        }
    }
    else if (Expr.StmtType == TEXT("InitObj"))
    {
        /* 初始化对象 */
        if (Expr.Children.Num() >= 1)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
            int32_t TypeIdx = ResolveTypeRef(Expr.Text);
            Emit(EIrpOpcode::IrpInitObj, Ctx, OutMethod, TypeIdx);
        }
    }
    else if (Expr.StmtType == TEXT("CopyObj"))
    {
        /* 复制值类型 */
        if (Expr.Children.Num() >= 2)
        {
            GenerateExpression(Expr.Children[0], Ctx, OutMethod);
            GenerateExpression(Expr.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpCopyObj, Ctx, OutMethod);
        }
    }
    else
    {
        /* 未知表达式类型，尝试作为通用表达式处理 */
        for (const FAstStatementInfo& Child : Expr.Children)
        {
            GenerateExpression(Child, Ctx, OutMethod);
        }
    }
}

/**
 * 生成语句 IR
 * 处理赋值、返回、变量声明等语句
 * @param Stmt 语句的 AST 信息
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateStatement(const FAstStatementInfo& Stmt,
                                      FIrGenerationContext& Ctx,
                                      FIrpMethod& OutMethod)
{
    if (Stmt.StmtType == TEXT("Return"))
    {
        /* 返回语句 */
        if (Stmt.Children.Num() > 0)
        {
            /* 有返回值 */
            GenerateExpression(Stmt.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        Emit(EIrpOpcode::IrpRet, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Decl"))
    {
        /* 局部变量声明 */
        int32_t LocalIndex = Ctx.LocalCount;
        ++Ctx.LocalCount;
        ++Ctx.RegCount;

        /* 解析变量类型并记录到局部变量类型数组 */
        EIrpStackType VarType = EIrpStackType::I4;
        if (Stmt.Children.Num() > 0)
        {
            VarType = ResolveStackType(Stmt.Children[0].Text);
        }
        OutMethod.LocalTypes.Add(VarType);

        /* 如果有初始化表达式 */
        if (Stmt.Children.Num() > 1)
        {
            GenerateExpression(Stmt.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
            Emit(EIrpOpcode::IrpStLoc, Ctx, OutMethod, LocalIndex);
        }
    }
    else if (Stmt.StmtType == TEXT("Assign"))
    {
        /* 赋值语句 */
        if (Stmt.Children.Num() >= 2)
        {
            GenerateExpression(Stmt.Children[1], Ctx, OutMethod);
            EIrpStackType ValueType = PeekStackType(Ctx);

            const FAstStatementInfo& Target = Stmt.Children[0];
            if (Target.StmtType == TEXT("LdLoc"))
            {
                /* 赋值到局部变量 */
                PopStackType(Ctx);
                int32_t LocalIndex = FCString::Atoi(*Target.Text);
                Emit(EIrpOpcode::IrpStLoc, Ctx, OutMethod, LocalIndex);
            }
            else if (Target.StmtType == TEXT("LdArg"))
            {
                /* 赋值到参数 */
                PopStackType(Ctx);
                int32_t ArgIndex = FCString::Atoi(*Target.Text);
                Emit(EIrpOpcode::IrpStArg, Ctx, OutMethod, ArgIndex);
            }
            else if (Target.StmtType == TEXT("LdFld") || Target.StmtType == TEXT("StFld"))
            {
                /* 赋值到实例字段 */
                GenerateFieldAccess(Target, true, Ctx, OutMethod);
            }
            else if (Target.StmtType == TEXT("LdSFld") || Target.StmtType == TEXT("StSFld"))
            {
                /* 赋值到静态字段 */
                GenerateFieldAccess(Target, true, Ctx, OutMethod);
            }
            else if (Target.StmtType == TEXT("LdElem"))
            {
                /* 赋值到数组元素：标准栈式 IR 顺序为 [数组, 索引, 值]
                 * 先生成数组表达式，再生成索引表达式，最后生成值表达式 */
                GenerateExpression(Target.Children[0], Ctx, OutMethod); /* 数组 */
                GenerateExpression(Target.Children[1], Ctx, OutMethod); /* 索引 */
                PopStackType(Ctx); /* 弹出索引类型 */
                PopStackType(Ctx); /* 弹出数组类型 */
                Emit(EIrpOpcode::IrpStElem, Ctx, OutMethod);
            }
            else if (Target.StmtType == TEXT("LdInd"))
            {
                /* 间接存储：标准栈式 IR 顺序为 [地址, 值]
                 * 先生成地址表达式，再生成值表达式 */
                GenerateExpression(Target.Children[0], Ctx, OutMethod); /* 地址 */
                PopStackType(Ctx); /* 弹出地址类型 */
                Emit(EIrpOpcode::IrpStInd, Ctx, OutMethod);
            }
            else
            {
                /* 不支持的赋值目标 */
                PopStackType(Ctx);
                Errors.Add(FString::Printf(TEXT("Unsupported assignment target: %s"), *Target.StmtType));
            }
        }
    }
    else if (Stmt.StmtType == TEXT("Expr"))
    {
        /* 表达式语句 */
        GenerateExpression(Stmt, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Block"))
    {
        /* 代码块，顺序处理子语句 */
        for (const FAstStatementInfo& Child : Stmt.Children)
        {
            GenerateStatement(Child, Ctx, OutMethod);
        }
    }
    else if (Stmt.StmtType == TEXT("If") || Stmt.StmtType == TEXT("For")
             || Stmt.StmtType == TEXT("While") || Stmt.StmtType == TEXT("DoWhile")
             || Stmt.StmtType == TEXT("Switch"))
    {
        /* 控制流语句 */
        GenerateControlFlow(Stmt, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Try"))
    {
        /* 异常处理 */
        GenerateExceptionHandling(Stmt, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Throw"))
    {
        /* 抛出异常 */
        if (Stmt.Children.Num() > 0)
        {
            GenerateExpression(Stmt.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        Emit(EIrpOpcode::IrpThrow, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Nop"))
    {
        /* 空操作 */
        Emit(EIrpOpcode::IrpNop, Ctx, OutMethod);
    }
    else if (Stmt.StmtType == TEXT("Break"))
    {
        /* break 语句 - 跳出当前循环或 switch
         * 修复 P0-5：使用循环上下文栈记录 break 指令索引，
         * 在循环或 switch 结束时回填 EndLabel 到所有 break 指令
         * 原实现使用 Leave 指令占位且不记录索引，导致无法正确回填 */
        int32_t BreakIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, 0);

        /* 如果存在循环上下文，记录 break 指令索引到当前上下文 */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            Ctx.LoopContextStack.Last().BreakInstIndices.Add(BreakIdx);
        }
        else
        {
            /* 没有循环上下文，记录错误（break 出现在非循环/switch 上下文中） */
            Errors.Add(TEXT("Break statement outside of loop or switch context"));
        }
    }
    else if (Stmt.StmtType == TEXT("Continue"))
    {
        /* continue 语句 - 跳到当前循环的条件判断或 update
         * 修复 P0-5：使用循环上下文栈中的 CondLabel 作为 Br 目标
         * 原实现使用 Br 指令占位且目标为 0，导致 continue 跳转到方法起始
         * 注意：对于 for 循环，CondLabel 可能是 -1（待回填为 updateLabel），
         * 此时需要记录 continue 指令索引，等 UpdateLabel 确定后回填 */
        int32_t ContinueIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, 0);

        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& LoopCtx = Ctx.LoopContextStack.Last();
            if (LoopCtx.CondLabel >= 0)
            {
                /* CondLabel 已确定，直接回填 */
                OutMethod.Instructions[ContinueIdx].Operands[0] = LoopCtx.CondLabel;
            }
            else
            {
                /* CondLabel 待回填（for 循环中 update 在循环体之后），
                 * 记录 continue 指令索引，等 UpdateLabel 确定后回填 */
                LoopCtx.ContinueInstIndices.Add(ContinueIdx);
            }
        }
        else
        {
            /* 没有循环上下文，记录错误（continue 出现在非循环上下文中） */
            Errors.Add(TEXT("Continue statement outside of loop context"));
        }
    }
    else if (Stmt.StmtType == TEXT("DoWhile"))
    {
        /* do-while 循环也走控制流生成 */
        GenerateControlFlow(Stmt, Ctx, OutMethod);
    }
    else
    {
        /* 尝试作为表达式处理 */
        GenerateExpression(Stmt, Ctx, OutMethod);
    }
}

/**
 * 生成控制流 IR（if/for/while/switch）
 * 生成跳转和标签指令
 * @param Stmt 控制流语句的 AST 信息
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateControlFlow(const FAstStatementInfo& Stmt,
                                         FIrGenerationContext& Ctx,
                                         FIrpMethod& OutMethod)
{
    if (Stmt.StmtType == TEXT("If"))
    {
        /* if 语句：条件跳转 + then + 可选 else
         * IR 布局：
         *   <条件表达式>
         *   BrFalse elseLabel
         *   <then 分支>
         *   Br endLabel
         *   elseLabel:
         *   <else 分支>
         *   endLabel:
         */
        int32_t ElseLabel = OutMethod.Instructions.Num();
        int32_t EndLabel = OutMethod.Instructions.Num();

        /* 生成条件表达式 */
        if (Stmt.Children.Num() > 0)
        {
            GenerateExpression(Stmt.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        else
        {
            EmitLdcI4(1, Ctx, OutMethod);
        }

        /* BrFalse 到 else 分支（占位，后续回填） */
        int32_t BrFalseIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBrFalse, Ctx, OutMethod, ElseLabel);

        /* 生成 then 分支 */
        if (Stmt.Children.Num() > 1)
        {
            GenerateStatement(Stmt.Children[1], Ctx, OutMethod);
        }

        /* Br 到 end 标签（占位，后续回填） */
        int32_t BrEndIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, EndLabel);

        /* 回填 else 标签 */
        ElseLabel = OutMethod.Instructions.Num();
        OutMethod.Instructions[BrFalseIdx].Operands[0] = ElseLabel;

        /* 生成 else 分支 */
        if (Stmt.Children.Num() > 2)
        {
            GenerateStatement(Stmt.Children[2], Ctx, OutMethod);
        }

        /* 回填 end 标签 */
        EndLabel = OutMethod.Instructions.Num();
        OutMethod.Instructions[BrEndIdx].Operands[0] = EndLabel;
    }
    else if (Stmt.StmtType == TEXT("For"))
    {
        /* for 循环：init + condition + body + update
         * IR 布局：
         *   <init>
         *   condCheckLabel:
         *   <条件表达式>
         *   BrFalse endLabel
         *   <循环体>
         *   updateLabel:    // continue 跳到这里
         *   <update>
         *   Br condCheckLabel
         *   endLabel:
         * 修复 P0-5：使用循环上下文栈支持 break/continue 回填
         * 注意：continue 跳到 updateLabel（执行 update 后再判断条件），
         *       break 跳到 endLabel
         */
        int32_t EndLabel = 0;

        /* 生成初始化语句 */
        if (Stmt.Children.Num() > 0)
        {
            GenerateStatement(Stmt.Children[0], Ctx, OutMethod);
        }

        /* 条件判断标签（不是 continue 的目标，是 BrFalse 的跳转源） */
        int32_t CondCheckLabel = OutMethod.Instructions.Num();

        /* 生成条件表达式 */
        if (Stmt.Children.Num() > 1)
        {
            GenerateExpression(Stmt.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        else
        {
            /* 无条件表达式，默认为 true */
            EmitLdcI4(1, Ctx, OutMethod);
        }

        /* BrFalse 到 end 标签（占位） */
        int32_t BrFalseIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBrFalse, Ctx, OutMethod, EndLabel);

        /* 修复 P0-5：push 循环上下文，CondLabel = -1（待回填为 updateLabel）
         * 因为 for 循环的 update 在循环体之后，所以 continue 的目标暂时未知 */
        FIrLoopContext LoopCtx;
        LoopCtx.CondLabel = -1;
        LoopCtx.EndLabel = -1;
        Ctx.LoopContextStack.Add(LoopCtx);

        /* 生成循环体 */
        if (Stmt.Children.Num() > 2)
        {
            GenerateStatement(Stmt.Children[2], Ctx, OutMethod);
        }

        /* update 标签（continue 的目标） */
        int32_t UpdateLabel = OutMethod.Instructions.Num();

        /* 修复 P0-5：回填循环上下文的 CondLabel 为 UpdateLabel，
         * 并回填所有 continue 指令的目标 */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& CurLoop = Ctx.LoopContextStack.Last();
            CurLoop.CondLabel = UpdateLabel;
            for (int32_t ContinueIdx : CurLoop.ContinueInstIndices)
            {
                if (ContinueIdx >= 0 && ContinueIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[ContinueIdx].Operands[0] = UpdateLabel;
                }
            }
            CurLoop.ContinueInstIndices.Reset();
        }

        /* 生成更新语句 */
        if (Stmt.Children.Num() > 3)
        {
            GenerateStatement(Stmt.Children[3], Ctx, OutMethod);
        }

        /* 无条件跳回条件判断标签 */
        Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, CondCheckLabel);

        /* 回填 end 标签 */
        EndLabel = OutMethod.Instructions.Num();
        OutMethod.Instructions[BrFalseIdx].Operands[0] = EndLabel;

        /* 修复 P0-5：pop 循环上下文，回填所有 break 指令的 EndLabel */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& FinishedLoop = Ctx.LoopContextStack.Last();
            for (int32_t BreakIdx : FinishedLoop.BreakInstIndices)
            {
                if (BreakIdx >= 0 && BreakIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[BreakIdx].Operands[0] = EndLabel;
                }
            }
            Ctx.LoopContextStack.Pop();
        }
    }
    else if (Stmt.StmtType == TEXT("While"))
    {
        /* while 循环
         * IR 布局：
         *   condLabel:
         *   <条件表达式>
         *   BrFalse endLabel
         *   <循环体>
         *   Br condLabel
         *   endLabel:
         * 修复 P0-5：使用循环上下文栈支持 break/continue 回填
         * 注意：continue 和 break 都跳到 condLabel 和 endLabel
         */
        int32_t CondLabel = OutMethod.Instructions.Num();
        int32_t EndLabel = 0;

        /* 生成条件表达式 */
        if (Stmt.Children.Num() > 0)
        {
            GenerateExpression(Stmt.Children[0], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        else
        {
            EmitLdcI4(1, Ctx, OutMethod);
        }

        /* BrFalse 到 end 标签（占位） */
        int32_t BrFalseIdx = OutMethod.Instructions.Num();
        Emit(EIrpOpcode::IrpBrFalse, Ctx, OutMethod, EndLabel);

        /* 修复 P0-5：push 循环上下文，CondLabel 已确定（continue 跳到条件判断） */
        FIrLoopContext LoopCtx;
        LoopCtx.CondLabel = CondLabel;
        LoopCtx.EndLabel = -1;
        Ctx.LoopContextStack.Add(LoopCtx);

        /* 生成循环体 */
        if (Stmt.Children.Num() > 1)
        {
            GenerateStatement(Stmt.Children[1], Ctx, OutMethod);
        }

        /* 无条件跳回条件标签 */
        Emit(EIrpOpcode::IrpBr, Ctx, OutMethod, CondLabel);

        /* 回填 end 标签 */
        EndLabel = OutMethod.Instructions.Num();
        OutMethod.Instructions[BrFalseIdx].Operands[0] = EndLabel;

        /* 修复 P0-5：pop 循环上下文，回填所有 break 指令的 EndLabel */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& FinishedLoop = Ctx.LoopContextStack.Last();
            for (int32_t BreakIdx : FinishedLoop.BreakInstIndices)
            {
                if (BreakIdx >= 0 && BreakIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[BreakIdx].Operands[0] = EndLabel;
                }
            }
            Ctx.LoopContextStack.Pop();
        }
    }
    else if (Stmt.StmtType == TEXT("DoWhile"))
    {
        /* do-while 循环
         * IR 布局：
         *   bodyLabel:
         *   <循环体>
         *   condLabel:    // continue 跳到这里
         *   <条件表达式>
         *   BrTrue bodyLabel
         *   endLabel:     // break 跳到这里
         * 修复 P0-5：使用循环上下文栈支持 break/continue 回填
         * 注意：continue 跳到 condLabel，break 跳到 endLabel
         */
        int32_t BodyLabel = OutMethod.Instructions.Num();

        /* 修复 P0-5：push 循环上下文，CondLabel 待回填为 condLabel
         * 因为 do-while 的条件判断在循环体之后，所以 continue 的目标暂时未知 */
        FIrLoopContext LoopCtx;
        LoopCtx.CondLabel = -1;
        LoopCtx.EndLabel = -1;
        Ctx.LoopContextStack.Add(LoopCtx);

        /* 生成循环体 */
        if (Stmt.Children.Num() > 0)
        {
            GenerateStatement(Stmt.Children[0], Ctx, OutMethod);
        }

        /* 条件标签（continue 的目标） */
        int32_t CondLabel = OutMethod.Instructions.Num();

        /* 修复 P0-5：回填循环上下文的 CondLabel 为 CondLabel，
         * 并回填所有 continue 指令的目标 */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& CurLoop = Ctx.LoopContextStack.Last();
            CurLoop.CondLabel = CondLabel;
            for (int32_t ContinueIdx : CurLoop.ContinueInstIndices)
            {
                if (ContinueIdx >= 0 && ContinueIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[ContinueIdx].Operands[0] = CondLabel;
                }
            }
            CurLoop.ContinueInstIndices.Reset();
        }

        /* 生成条件表达式 */
        if (Stmt.Children.Num() > 1)
        {
            GenerateExpression(Stmt.Children[1], Ctx, OutMethod);
            PopStackType(Ctx);
        }
        else
        {
            /* 无条件表达式，默认为 true（无限循环） */
            EmitLdcI4(1, Ctx, OutMethod);
        }

        /* BrTrue 回到循环体起始 */
        Emit(EIrpOpcode::IrpBrTrue, Ctx, OutMethod, BodyLabel);

        /* end 标签（break 的目标） */
        int32_t EndLabel = OutMethod.Instructions.Num();

        /* 修复 P0-5：pop 循环上下文，回填所有 break 指令的 EndLabel */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& FinishedLoop = Ctx.LoopContextStack.Last();
            for (int32_t BreakIdx : FinishedLoop.BreakInstIndices)
            {
                if (BreakIdx >= 0 && BreakIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[BreakIdx].Operands[0] = EndLabel;
                }
            }
            Ctx.LoopContextStack.Pop();
        }
    }
    else if (Stmt.StmtType == TEXT("Switch"))
    {
        /* switch 语句
         * IR 布局：
         *   <条件表达式>
         *   Switch N [caseLabel0, caseLabel1, ..., defaultLabel]
         *   caseLabel0: <case body> Br endLabel
         *   caseLabel1: <case body> Br endLabel
         *   ...
         *   defaultLabel: <default body> Br endLabel
         *   endLabel:
         * 修复 P0-5：使用循环上下文栈支持 break 回填
         * 注意：switch 的 break 跳到 switch 的 endLabel，
         *       但 continue 应该跳到外层循环的 CondLabel（如果 switch 在循环内）
         *       所以 switch push 的循环上下文中，CondLabel 设置为外层循环的 CondLabel
         */
        if (Stmt.Children.Num() < 1)
        {
            return;
        }

        /* 生成条件表达式 */
        GenerateExpression(Stmt.Children[0], Ctx, OutMethod);
        PopStackType(Ctx);

        /* 计算分支数量（Children[1..N-1] 为 case 分支，最后一个可能是 default） */
        int32_t CaseCount = Stmt.Children.Num() - 1;
        int32_t SwitchIdx = OutMethod.Instructions.Num();

        /* 发射 Switch 指令（占位，后续回填） */
        Emit(EIrpOpcode::IrpSwitch, Ctx, OutMethod, CaseCount);

        /* 修复 P0-5：push 循环上下文
         * switch 的 break 跳到 switch 的 endLabel，
         * 但 continue 应该跳到外层循环的 CondLabel（如果 switch 在循环内） */
        FIrLoopContext SwitchCtx;
        SwitchCtx.EndLabel = -1;
        /* 如果存在外层循环，继承其 CondLabel，这样 continue 会跳到外层循环 */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            SwitchCtx.CondLabel = Ctx.LoopContextStack.Last().CondLabel;
        }
        else
        {
            /* switch 不在循环内，continue 应该报错 */
            SwitchCtx.CondLabel = -1;
        }
        Ctx.LoopContextStack.Add(SwitchCtx);

        /* 记录每个 case 分支的标签 */
        TArray<int32_t> CaseLabels;
        CaseLabels.Reset(CaseCount);

        /* 为每个 case 分支生成代码 */
        for (int32_t i = 1; i < Stmt.Children.Num(); ++i)
        {
            CaseLabels.Add(OutMethod.Instructions.Num());
            GenerateStatement(Stmt.Children[i], Ctx, OutMethod);
        }

        /* end 标签 */
        int32_t EndLabel = OutMethod.Instructions.Num();

        /* 修复 P0-5：pop 循环上下文，回填所有 break 指令的 EndLabel */
        if (Ctx.LoopContextStack.Num() > 0)
        {
            FIrLoopContext& FinishedSwitch = Ctx.LoopContextStack.Last();
            for (int32_t BreakIdx : FinishedSwitch.BreakInstIndices)
            {
                if (BreakIdx >= 0 && BreakIdx < OutMethod.Instructions.Num())
                {
                    OutMethod.Instructions[BreakIdx].Operands[0] = EndLabel;
                }
            }
            Ctx.LoopContextStack.Pop();
        }

        /* 回填 Switch 指令的操作数
         * 修复 P0-8：原实现 Operands[0] 被覆盖为 CaseLabels[0]，导致 CaseCount 丢失
         * 正确布局：OperandCount = CaseCount，Operands[0..3] = case 标签（最多 4 个）
         * 超过 4 个 case 的情况需要扩展指令结构或使用附加数据区（后续优化） */
        if (SwitchIdx < OutMethod.Instructions.Num())
        {
            FIrpInstruction& SwitchInst = OutMethod.Instructions[SwitchIdx];
            /* OperandCount 存储 case 数量，与 IrTransform 的约定一致 */
            SwitchInst.OperandCount = static_cast<uint8_t>(FMath::Min(CaseCount, 4));
            /* Operands[0..3] 存储 case 标签（最多 4 个） */
            for (int32_t i = 0; i < SwitchInst.OperandCount && i < CaseLabels.Num(); ++i)
            {
                SwitchInst.Operands[i] = CaseLabels[i];
            }
        }
    }
}

/**
 * 生成方法调用 IR
 * 区分直接调用和虚调用，处理参数传递
 * @param CallExpr 调用表达式的 AST 信息
 * @param bIsVirtual 是否为虚调用
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateCall(const FAstStatementInfo& CallExpr,
                                 bool bIsVirtual,
                                 FIrGenerationContext& Ctx,
                                 FIrpMethod& OutMethod)
{
    /* 解析方法引用 */
    int32_t MethodIdx = ResolveMethodRef(CallExpr.Text);

    /* 修复 P0-2：虚调用时需要先推入 this 指针到栈上
     * 栈式 IR 中 CallVirt 的栈布局为：[this, arg1, arg2, ...]
     * IrTransform 和 InstHandlers 都期望 this 在参数之前被推入栈
     * 原实现没有推入 this 指针就直接弹出，导致栈类型追踪错位 */
    if (bIsVirtual)
    {
        /* 推入 this 指针（参数 0）到栈上 */
        Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, 0);
        PushStackType(EIrpStackType::Obj, Ctx);
    }

    /* 生成参数表达式 */
    int32_t ArgCount = 0;
    for (const FAstStatementInfo& Child : CallExpr.Children)
    {
        if (Child.StmtType == TEXT("Arg"))
        {
            GenerateExpression(Child, Ctx, OutMethod);
            ++ArgCount;
        }
    }

    /* 弹出参数栈类型 */
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        PopStackType(Ctx);
    }

    /* 发射调用指令 */
    if (bIsVirtual)
    {
        /* 虚函数调用，弹出 this 指针 */
        PopStackType(Ctx);
        Emit(EIrpOpcode::IrpCallVirt, Ctx, OutMethod, MethodIdx, ArgCount);
    }
    else
    {
        Emit(EIrpOpcode::IrpCall, Ctx, OutMethod, MethodIdx, ArgCount);
    }

    /* 推入返回值栈类型（非 void 方法有返回值）
     * 修复 P0-3：用方法定义的 ReturnTypeIndex 判断返回值类型，而不是用方法名包含 "void" 判断
     * 原实现用 CallExpr.Text.Contains(TEXT("void")) 判断，方法名可能包含 "void" 子串但实际不是 void 返回类型
     * （比如方法名为 "MyVoidFunc" 返回 int），导致错误的栈类型追踪 */
    bool bIsVoidReturn = false;
    if (MethodIdx >= 0 && MethodDefs != nullptr && MethodIdx < MethodDefs->Num())
    {
        const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIdx];
        if (MethodDef.ReturnTypeIndex >= 0 && TypeDefs != nullptr
            && MethodDef.ReturnTypeIndex < TypeDefs->Num())
        {
            const FIrpTypeDefinition& ReturnType = (*TypeDefs)[MethodDef.ReturnTypeIndex];
            FString ReturnTypeName = ResolveStringRef(ReturnType.NameStringRef);
            bIsVoidReturn = (ReturnTypeName == TEXT("void"));
        }
    }

    if (!bIsVoidReturn)
    {
        /* 有返回值的方法，默认推入 Obj 类型 */
        PushStackType(EIrpStackType::Obj, Ctx);
    }
}

/**
 * 生成对象创建 IR
 * @param NewExpr 新建对象表达式的 AST 信息
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateNewObject(const FAstStatementInfo& NewExpr,
                                      FIrGenerationContext& Ctx,
                                      FIrpMethod& OutMethod)
{
    /* 解析类型引用 */
    int32_t TypeIdx = ResolveTypeRef(NewExpr.Text);

    /* 生成构造函数参数表达式 */
    int32_t ArgCount = 0;
    for (const FAstStatementInfo& Child : NewExpr.Children)
    {
        if (Child.StmtType == TEXT("Arg"))
        {
            GenerateExpression(Child, Ctx, OutMethod);
            ++ArgCount;
        }
    }

    /* 弹出参数栈类型 */
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        PopStackType(Ctx);
    }

    /* 发射 NewObjCtor 指令 */
    Emit(EIrpOpcode::IrpNewObjCtor, Ctx, OutMethod, TypeIdx, ArgCount);

    /* 推入新对象的栈类型 */
    PushStackType(EIrpStackType::Obj, Ctx);
}

/**
 * 生成字段访问 IR
 * @param FieldExpr 字段表达式的 AST 信息
 * @param bIsStore 是否为存储操作
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateFieldAccess(const FAstStatementInfo& FieldExpr,
                                        bool bIsStore,
                                        FIrGenerationContext& Ctx,
                                        FIrpMethod& OutMethod)
{
    /* 解析字段引用 */
    int32_t FieldIdx = ResolveFieldRef(FieldExpr.Text);

    bool bIsStatic = (FieldExpr.StmtType == TEXT("LdSFld") || FieldExpr.StmtType == TEXT("StSFld"));

    if (bIsStatic)
    {
        /* 静态字段访问 */
        if (bIsStore)
        {
            /* 存储静态字段：先生成值表达式 */
            if (FieldExpr.Children.Num() > 0)
            {
                GenerateExpression(FieldExpr.Children[0], Ctx, OutMethod);
                PopStackType(Ctx);
            }
            Emit(EIrpOpcode::IrpStSFld, Ctx, OutMethod, FieldIdx);
        }
        else
        {
            /* 载入静态字段 */
            Emit(EIrpOpcode::IrpLdSFld, Ctx, OutMethod, FieldIdx);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
    else
    {
        /* 实例字段访问 */
        if (bIsStore)
        {
            /* 存储实例字段：先生成对象引用和值表达式 */
            if (FieldExpr.Children.Num() >= 2)
            {
                /* Children[0] = 对象引用，Children[1] = 值 */
                GenerateExpression(FieldExpr.Children[0], Ctx, OutMethod);
                GenerateExpression(FieldExpr.Children[1], Ctx, OutMethod);
                PopStackType(Ctx);
                PopStackType(Ctx);
            }
            else if (FieldExpr.Children.Num() == 1)
            {
                /* 只有值，对象引用为 this */
                Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, 0);
                PushStackType(EIrpStackType::Obj, Ctx);
                GenerateExpression(FieldExpr.Children[0], Ctx, OutMethod);
                PopStackType(Ctx);
                PopStackType(Ctx);
            }
            Emit(EIrpOpcode::IrpStFld, Ctx, OutMethod, FieldIdx);
        }
        else
        {
            /* 载入实例字段：先生成对象引用 */
            if (FieldExpr.Children.Num() > 0)
            {
                GenerateExpression(FieldExpr.Children[0], Ctx, OutMethod);
                PopStackType(Ctx);
            }
            else
            {
                /* 无对象引用，使用 this */
                Emit(EIrpOpcode::IrpLdArg, Ctx, OutMethod, 0);
                PopStackType(Ctx);
            }
            Emit(EIrpOpcode::IrpLdFld, Ctx, OutMethod, FieldIdx);
            PushStackType(EIrpStackType::I4, Ctx);
        }
    }
}

/**
 * 生成算术运算 IR
 * 根据运算符和操作数类型选择正确的操作码
 * @param Op 运算符字符串
 * @param LeftType 左操作数栈类型
 * @param RightType 右操作数栈类型
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateArithmetic(const FString& Op,
                                       EIrpStackType LeftType,
                                       EIrpStackType RightType,
                                       FIrGenerationContext& Ctx,
                                       FIrpMethod& OutMethod)
{
    /* 确定结果类型：浮点运算返回浮点，整数运算返回整数 */
    bool bIsFloatOp = (LeftType == EIrpStackType::R4 || LeftType == EIrpStackType::R8
                       || RightType == EIrpStackType::R4 || RightType == EIrpStackType::R8);

    EIrpOpcode Opcode = EIrpOpcode::IrpNop;
    EIrpStackType ResultType = bIsFloatOp ? EIrpStackType::R8 : EIrpStackType::I4;

    if (Op == TEXT("+"))
    {
        Opcode = EIrpOpcode::IrpAdd;
    }
    else if (Op == TEXT("-"))
    {
        Opcode = EIrpOpcode::IrpSub;
    }
    else if (Op == TEXT("*"))
    {
        Opcode = EIrpOpcode::IrpMul;
    }
    else if (Op == TEXT("/"))
    {
        if (bIsFloatOp)
        {
            Opcode = EIrpOpcode::IrpDiv;
        }
        else
        {
            Opcode = EIrpOpcode::IrpDiv;
        }
    }
    else if (Op == TEXT("%"))
    {
        if (bIsFloatOp)
        {
            Opcode = EIrpOpcode::IrpRem;
        }
        else
        {
            Opcode = EIrpOpcode::IrpRem;
        }
    }
    else if (Op == TEXT("&"))
    {
        Opcode = EIrpOpcode::IrpAnd;
        ResultType = EIrpStackType::I4;
    }
    else if (Op == TEXT("|"))
    {
        Opcode = EIrpOpcode::IrpOr;
        ResultType = EIrpStackType::I4;
    }
    else if (Op == TEXT("^"))
    {
        Opcode = EIrpOpcode::IrpXor;
        ResultType = EIrpStackType::I4;
    }
    else if (Op == TEXT("<<"))
    {
        Opcode = EIrpOpcode::IrpShl;
        ResultType = EIrpStackType::I4;
    }
    else if (Op == TEXT(">>"))
    {
        Opcode = EIrpOpcode::IrpShr;
        ResultType = EIrpStackType::I4;
    }

    if (Opcode != EIrpOpcode::IrpNop)
    {
        Emit(Opcode, Ctx, OutMethod);
        PushStackType(ResultType, Ctx);
    }
}

/**
 * 生成比较运算 IR
 * 比较运算弹出两个操作数，推入一个 I4 结果（0 或 1）
 * @param Op 比较运算符字符串
 * @param LeftType 左操作数栈类型
 * @param RightType 右操作数栈类型
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateComparison(const FString& Op,
                                       EIrpStackType LeftType,
                                       EIrpStackType RightType,
                                       FIrGenerationContext& Ctx,
                                       FIrpMethod& OutMethod)
{
    EIrpOpcode Opcode = EIrpOpcode::IrpNop;

    /* 判断是否为无符号比较 */
    bool bIsUnsigned = (LeftType == EIrpStackType::Ptr || RightType == EIrpStackType::Ptr);

    if (Op == TEXT("=="))
    {
        Opcode = EIrpOpcode::IrpEq;
    }
    else if (Op == TEXT("!="))
    {
        Opcode = EIrpOpcode::IrpNe;
    }
    else if (Op == TEXT(">"))
    {
        Opcode = bIsUnsigned ? EIrpOpcode::IrpGtUn : EIrpOpcode::IrpGt;
    }
    else if (Op == TEXT("<"))
    {
        Opcode = bIsUnsigned ? EIrpOpcode::IrpLtUn : EIrpOpcode::IrpLt;
    }
    else if (Op == TEXT(">="))
    {
        Opcode = bIsUnsigned ? EIrpOpcode::IrpGeUn : EIrpOpcode::IrpGe;
    }
    else if (Op == TEXT("<="))
    {
        Opcode = bIsUnsigned ? EIrpOpcode::IrpLeUn : EIrpOpcode::IrpLe;
    }

    if (Opcode != EIrpOpcode::IrpNop)
    {
        Emit(Opcode, Ctx, OutMethod);
        PushStackType(EIrpStackType::I4, Ctx);
    }
}

/**
 * 生成类型转换 IR
 * 根据源类型和目标类型选择正确的转换操作码
 * @param FromType 源栈类型
 * @param ToType 目标栈类型
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateConversion(EIrpStackType FromType,
                                       EIrpStackType ToType,
                                       FIrGenerationContext& Ctx,
                                       FIrpMethod& OutMethod)
{
    /* 相同类型无需转换 */
    if (FromType == ToType)
    {
        PushStackType(ToType, Ctx);
        return;
    }

    /* Ptr/Ref/Obj 之间可直接转换 */
    if ((FromType == EIrpStackType::Ptr || FromType == EIrpStackType::Ref || FromType == EIrpStackType::Obj)
        && (ToType == EIrpStackType::Ptr || ToType == EIrpStackType::Ref || ToType == EIrpStackType::Obj))
    {
        PushStackType(ToType, Ctx);
        return;
    }

    EIrpOpcode ConvOpcode = EIrpOpcode::IrpNop;

    switch (ToType)
    {
    case EIrpStackType::I4:
        ConvOpcode = EIrpOpcode::IrpConvI4;
        break;
    case EIrpStackType::I8:
        ConvOpcode = EIrpOpcode::IrpConvI8;
        break;
    case EIrpStackType::R4:
        ConvOpcode = EIrpOpcode::IrpConvR4;
        break;
    case EIrpStackType::R8:
        ConvOpcode = EIrpOpcode::IrpConvR8;
        break;
    case EIrpStackType::Ptr:
        ConvOpcode = EIrpOpcode::IrpConvPtr;
        break;
    default:
        /* 不支持的转换，保持原类型 */
        PushStackType(FromType, Ctx);
        return;
    }

    Emit(ConvOpcode, Ctx, OutMethod);
    PushStackType(ToType, Ctx);
}

/**
 * 生成异常处理 IR
 * 生成 try-catch-finally 的 IR 结构
 * @param TryStmt 异常处理语句的 AST 信息
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::GenerateExceptionHandling(const FAstStatementInfo& TryStmt,
                                              FIrGenerationContext& Ctx,
                                              FIrpMethod& OutMethod)
{
    /* 创建异常处理器 */
    FIrpExHandler ExHandler;
    ExHandler.TryStart = OutMethod.Instructions.Num();
    ExHandler.TryEnd = 0;
    ExHandler.HandlerStart = 0;
    ExHandler.HandlerEnd = 0;
    ExHandler.FilterStart = INDEX_NONE;
    ExHandler.CatchTypeIndex = INDEX_NONE;
    ExHandler.HandlerKind = static_cast<uint8_t>(EIrpHandlerKind::Catch);

    /* 修复 P0-6：记录当前 try-catch 的所有 Leave 指令索引
     * 原实现遍历所有 ExHandlers 查找 Leave 指令并回填，
     * 导致嵌套 try-catch 的 Leave 指令被外层 try-catch 错误回填
     * 正确做法：只回填当前 try-catch 的 Leave 指令 */
    TArray<int32_t> CurrentLeaveIndices;

    /* 生成 try 块 */
    if (TryStmt.Children.Num() > 0)
    {
        /* 第一个子节点为 try 块体 */
        const FAstStatementInfo& TryBody = TryStmt.Children[0];
        if (TryBody.StmtType == TEXT("Block"))
        {
            for (const FAstStatementInfo& Child : TryBody.Children)
            {
                GenerateStatement(Child, Ctx, OutMethod);
            }
        }
        else
        {
            GenerateStatement(TryBody, Ctx, OutMethod);
        }
    }

    /* try 块结束位置 */
    ExHandler.TryEnd = OutMethod.Instructions.Num();

    /* 生成 Leave 指令离开 try 块（占位，后续回填） */
    int32_t LeaveIdx = OutMethod.Instructions.Num();
    Emit(EIrpOpcode::IrpLeave, Ctx, OutMethod, 0);
    CurrentLeaveIndices.Add(LeaveIdx);

    /* 处理 catch/finally 分支 */
    for (int32_t i = 1; i < TryStmt.Children.Num(); ++i)
    {
        const FAstStatementInfo& HandlerStmt = TryStmt.Children[i];
        ExHandler.HandlerStart = OutMethod.Instructions.Num();

        if (HandlerStmt.StmtType == TEXT("Catch"))
        {
            /* catch 块 */
            ExHandler.HandlerKind = static_cast<uint8_t>(EIrpHandlerKind::Catch);

            /* 解析 catch 类型 */
            if (HandlerStmt.Children.Num() > 0 && !HandlerStmt.Text.IsEmpty())
            {
                ExHandler.CatchTypeIndex = ResolveTypeRef(HandlerStmt.Text);
            }

            /* 发射 BeginCatch 指令 */
            Emit(EIrpOpcode::IrpBeginCatch, Ctx, OutMethod, ExHandler.CatchTypeIndex);
            PushStackType(EIrpStackType::Obj, Ctx);

            /* 生成 catch 块体 */
            if (HandlerStmt.Children.Num() > 0)
            {
                const FAstStatementInfo& CatchBody = HandlerStmt.Children[0];
                if (CatchBody.StmtType == TEXT("Block"))
                {
                    for (const FAstStatementInfo& Child : CatchBody.Children)
                    {
                        GenerateStatement(Child, Ctx, OutMethod);
                    }
                }
                else
                {
                    GenerateStatement(CatchBody, Ctx, OutMethod);
                }
            }

            /* 发射 EndCatch 指令 */
            Emit(EIrpOpcode::IrpEndCatch, Ctx, OutMethod);

            /* 发射 Leave 指令离开 catch 块 */
            int32_t CatchLeaveIdx = OutMethod.Instructions.Num();
            Emit(EIrpOpcode::IrpLeave, Ctx, OutMethod, 0);
            CurrentLeaveIndices.Add(CatchLeaveIdx);

            ExHandler.HandlerEnd = OutMethod.Instructions.Num();
        }
        else if (HandlerStmt.StmtType == TEXT("Finally"))
        {
            /* finally 块 */
            ExHandler.HandlerKind = static_cast<uint8_t>(EIrpHandlerKind::Finally);
            ExHandler.CatchTypeIndex = INDEX_NONE;

            /* 生成 finally 块体 */
            if (HandlerStmt.Children.Num() > 0)
            {
                const FAstStatementInfo& FinallyBody = HandlerStmt.Children[0];
                if (FinallyBody.StmtType == TEXT("Block"))
                {
                    for (const FAstStatementInfo& Child : FinallyBody.Children)
                    {
                        GenerateStatement(Child, Ctx, OutMethod);
                    }
                }
                else
                {
                    GenerateStatement(FinallyBody, Ctx, OutMethod);
                }
            }

            /* 发射 EndFinally 指令 */
            Emit(EIrpOpcode::IrpEndFinally, Ctx, OutMethod);

            ExHandler.HandlerEnd = OutMethod.Instructions.Num();
        }
        else if (HandlerStmt.StmtType == TEXT("Fault"))
        {
            /* fault 块 */
            ExHandler.HandlerKind = static_cast<uint8_t>(EIrpHandlerKind::Fault);
            ExHandler.CatchTypeIndex = INDEX_NONE;

            /* 生成 fault 块体 */
            if (HandlerStmt.Children.Num() > 0)
            {
                const FAstStatementInfo& FaultBody = HandlerStmt.Children[0];
                if (FaultBody.StmtType == TEXT("Block"))
                {
                    for (const FAstStatementInfo& Child : FaultBody.Children)
                    {
                        GenerateStatement(Child, Ctx, OutMethod);
                    }
                }
                else
                {
                    GenerateStatement(FaultBody, Ctx, OutMethod);
                }
            }

            ExHandler.HandlerEnd = OutMethod.Instructions.Num();
        }

        /* 添加异常处理器到方法 */
        OutMethod.ExHandlers.Add(ExHandler);
    }

    /* 回填当前 try-catch 的所有 Leave 指令目标为当前指令位置
     * 修复 P0-6：只回填当前 try-catch 的 Leave 指令，不遍历所有 ExHandlers
     * 这样嵌套 try-catch 的 Leave 指令不会被外层 try-catch 错误回填 */
    int32_t EndOfTryCatch = OutMethod.Instructions.Num();
    for (int32_t CurLeaveIdx : CurrentLeaveIndices)
    {
        if (CurLeaveIdx >= 0 && CurLeaveIdx < OutMethod.Instructions.Num())
        {
            OutMethod.Instructions[CurLeaveIdx].Operands[0] = EndOfTryCatch;
        }
    }
}

/**
 * 发射一条 IR 指令
 * 创建 FIrpInstruction 并追加到指令数组
 * @param Opcode 操作码
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 * @param Operand0 操作数0
 * @param Operand1 操作数1
 * @param Operand2 操作数2
 * @param Operand3 操作数3
 */
void FIrGenerator::Emit(EIrpOpcode Opcode,
                         FIrGenerationContext& Ctx,
                         FIrpMethod& OutMethod,
                         int32_t Operand0, int32_t Operand1,
                         int32_t Operand2, int32_t Operand3)
{
    FIrpInstruction Inst;
    FMemory::Memzero(&Inst, sizeof(FIrpInstruction));
    Inst.Opcode = Opcode;
    Inst.ResultType = EIrpStackType::I4;
    Inst.OperandCount = 0;
    Inst.Operands[0] = Operand0;
    Inst.Operands[1] = Operand1;
    Inst.Operands[2] = Operand2;
    Inst.Operands[3] = Operand3;
    Inst.IntConstant = 0;
    Inst.FloatConstant = 0.0;

    /* 根据操作码设置操作数数量：使用 GetDefaultOperandCount 获取默认值
     * 避免依赖操作数值是否为 0 来推断操作数数量（当操作数合法值为 0 时会出错） */
    Inst.OperandCount = GetDefaultOperandCount(Opcode);

    /* 对于有多个操作数的指令，根据实际传入的非零操作数数量调整
     * 但下限为 GetDefaultOperandCount 返回的值 */
    uint8_t ActualCount = 0;
    if (Operand3 != 0) ActualCount = 4;
    else if (Operand2 != 0) ActualCount = 3;
    else if (Operand1 != 0) ActualCount = 2;
    else if (Operand0 != 0) ActualCount = 1;

    /* 取默认值和实际值的较大值，确保操作数数量不少于默认值 */
    if (ActualCount > Inst.OperandCount)
    {
        Inst.OperandCount = ActualCount;
    }

    /* 分支指令始终有 1 个操作数（跳转目标） */
    if (IsBranchOpcode(Opcode))
    {
        Inst.OperandCount = 1;
    }

    /* 调用指令的操作数数量由调用参数决定 */
    if (IsCallOpcode(Opcode))
    {
        Inst.OperandCount = 2;
    }

    OutMethod.Instructions.Add(Inst);
}

/**
 * 发射整数常量载入指令
 * @param Value 整数值
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::EmitLdcI4(int32_t Value,
                               FIrGenerationContext& Ctx,
                               FIrpMethod& OutMethod)
{
    FIrpInstruction Inst;
    FMemory::Memzero(&Inst, sizeof(FIrpInstruction));
    Inst.Opcode = EIrpOpcode::IrpLdcI4;
    Inst.ResultType = EIrpStackType::I4;
    Inst.OperandCount = 0;
    Inst.IntConstant = static_cast<int64_t>(Value);
    Inst.FloatConstant = 0.0;
    OutMethod.Instructions.Add(Inst);

    PushStackType(EIrpStackType::I4, Ctx);
}

/**
 * 发射浮点常量载入指令
 * @param Value 浮点值
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::EmitLdcR4(float Value,
                               FIrGenerationContext& Ctx,
                               FIrpMethod& OutMethod)
{
    FIrpInstruction Inst;
    FMemory::Memzero(&Inst, sizeof(FIrpInstruction));
    Inst.Opcode = EIrpOpcode::IrpLdcR4;
    Inst.ResultType = EIrpStackType::R4;
    Inst.OperandCount = 0;
    Inst.IntConstant = 0;
    Inst.FloatConstant = static_cast<double>(Value);
    OutMethod.Instructions.Add(Inst);

    PushStackType(EIrpStackType::R4, Ctx);
}

/**
 * 发射双精度浮点常量载入指令
 * @param Value 双精度浮点值
 * @param Ctx 生成上下文
 * @param OutMethod 输出的 IR 方法
 */
void FIrGenerator::EmitLdcR8(double Value,
                               FIrGenerationContext& Ctx,
                               FIrpMethod& OutMethod)
{
    FIrpInstruction Inst;
    FMemory::Memzero(&Inst, sizeof(FIrpInstruction));
    Inst.Opcode = EIrpOpcode::IrpLdcR8;
    Inst.ResultType = EIrpStackType::R8;
    Inst.OperandCount = 0;
    Inst.IntConstant = 0;
    Inst.FloatConstant = Value;
    OutMethod.Instructions.Add(Inst);

    PushStackType(EIrpStackType::R8, Ctx);
}

/**
 * 推入栈类型
 * 维护栈深度和最大栈深度
 * @param Type 栈类型
 * @param Ctx 生成上下文
 */
void FIrGenerator::PushStackType(EIrpStackType Type,
                                  FIrGenerationContext& Ctx)
{
    Ctx.StackTypes.Add(Type);
    ++Ctx.StackDepth;
    if (Ctx.StackDepth > Ctx.MaxStackDepth)
    {
        Ctx.MaxStackDepth = Ctx.StackDepth;
    }
}

/**
 * 弹出栈类型
 * 如果栈为空，记录错误并返回 I4 作为默认值
 * @param Ctx 生成上下文
 * @return 弹出的栈类型
 */
EIrpStackType FIrGenerator::PopStackType(FIrGenerationContext& Ctx)
{
    if (Ctx.StackTypes.Num() == 0)
    {
        Errors.Add(TEXT("Stack underflow: attempted to pop from empty stack"));
        return EIrpStackType::I4;
    }

    EIrpStackType Type = Ctx.StackTypes.Last();
    Ctx.StackTypes.Pop();
    --Ctx.StackDepth;
    return Type;
}

/**
 * 查看栈顶类型
 * 如果栈为空，返回 I4 作为默认值
 * @param Ctx 生成上下文
 * @return 栈顶类型
 */
EIrpStackType FIrGenerator::PeekStackType(FIrGenerationContext& Ctx) const
{
    if (Ctx.StackTypes.Num() == 0)
    {
        return EIrpStackType::I4;
    }
    return Ctx.StackTypes.Last();
}

/**
 * 解析 C++ 类型名为栈类型
 * 委托给 IrStackType.h 中的 CppTypeToStackType 函数
 * @param CppType C++ 类型名字符串
 * @return 对应的栈类型枚举值
 */
EIrpStackType FIrGenerator::ResolveStackType(const FString& CppType) const
{
    if (CppType.IsEmpty())
    {
        return EIrpStackType::I4;
    }

    /* void 类型无栈表示，返回 I4 作为占位 */
    if (CppType == TEXT("void"))
    {
        return EIrpStackType::I4;
    }

    return CppTypeToStackType(CppType);
}

/**
 * 解析方法引用索引
 * 在全局方法定义表中查找方法名对应的索引
 * 使用 IrNameKey::MakeMethodName() 生成唯一键进行缓存查找
 * @param MethodName 方法名
 * @return 方法定义索引，未找到返回 INDEX_NONE
 */
int32_t FIrGenerator::ResolveMethodRef(const FString& MethodName)
{
    /* 先从缓存查找 */
    const int32_t* CachedIdx = MethodNameCache.Find(MethodName);
    if (CachedIdx != nullptr)
    {
        return *CachedIdx;
    }

    if (MethodDefs == nullptr)
    {
        return INDEX_NONE;
    }

    /* 在方法定义表中线性查找，通过字符串表解析实际方法名后比较 */
    for (int32_t i = 0; i < MethodDefs->Num(); ++i)
    {
        const FIrpMethodDefinition& MethodDef = (*MethodDefs)[i];
        /* 通过字符串表解析 NameStringRef 获取实际方法名 */
        FString ActualMethodName = ResolveStringRef(MethodDef.NameStringRef);
        /* 如果 NameStringRef 无效（-1），使用 MethodIndex 作为 fallback 键 */
        if (MethodDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(MethodDef.MethodIndex);
            if (FallbackKey == MethodName)
            {
                MethodNameCache.Add(MethodName, i);
                return i;
            }
            continue;
        }
        /* 直接比较实际方法名（支持简单方法名匹配） */
        if (ActualMethodName == MethodName)
        {
            MethodNameCache.Add(MethodName, i);
            return i;
        }
        /* 尝试使用 IrNameKey::MakeMethodName() 生成的完整键匹配 */
        if (TypeDefs != nullptr && MethodDef.DeclaringTypeIndex >= 0 && MethodDef.DeclaringTypeIndex < TypeDefs->Num())
        {
            const FIrpTypeDefinition& DeclaringType = (*TypeDefs)[MethodDef.DeclaringTypeIndex];
            FString DeclaringTypeName = ResolveStringRef(DeclaringType.NameStringRef);
            FString Namespace = ResolveStringRef(DeclaringType.NamespaceStringRef);
            FString FullTypeName = IrNameKey::MakeTypeName(Namespace, DeclaringTypeName);
            /* 构建参数类型列表 */
            TArray<FString> ParamTypes;
            for (int32_t ParamIdx : MethodDef.ParameterTypeIndices)
            {
                if (ParamIdx >= 0 && ParamIdx < TypeDefs->Num())
                {
                    const FIrpTypeDefinition& ParamType = (*TypeDefs)[ParamIdx];
                    ParamTypes.Add(ResolveStringRef(ParamType.NameStringRef));
                }
                else
                {
                    ParamTypes.Add(TEXT("?"));
                }
            }
            /* 返回类型 */
            FString ReturnTypeName = TEXT("void");
            if (MethodDef.ReturnTypeIndex >= 0 && MethodDef.ReturnTypeIndex < TypeDefs->Num())
            {
                ReturnTypeName = ResolveStringRef((*TypeDefs)[MethodDef.ReturnTypeIndex].NameStringRef);
            }
            FString FullMethodKey = IrNameKey::MakeMethodName(FullTypeName, ActualMethodName, ParamTypes, ReturnTypeName);
            if (FullMethodKey == MethodName)
            {
                MethodNameCache.Add(MethodName, i);
                return i;
            }
        }
    }

    /* 未找到匹配的方法定义，返回 INDEX_NONE */
    return INDEX_NONE;
}

/**
 * 解析类型引用索引
 * 在全局类型定义表中查找类型名对应的索引
 * 使用 IrNameKey::MakeTypeName() 生成唯一键进行缓存查找
 * @param TypeName 类型名
 * @return 类型定义索引，未找到返回 INDEX_NONE
 */
int32_t FIrGenerator::ResolveTypeRef(const FString& TypeName)
{
    /* 先从缓存查找 */
    const int32_t* CachedIdx = TypeNameCache.Find(TypeName);
    if (CachedIdx != nullptr)
    {
        return *CachedIdx;
    }

    if (TypeDefs == nullptr)
    {
        return INDEX_NONE;
    }

    /* 在类型定义表中线性查找，通过字符串表解析实际类型名后比较 */
    for (int32_t i = 0; i < TypeDefs->Num(); ++i)
    {
        const FIrpTypeDefinition& TypeDef = (*TypeDefs)[i];
        /* 通过字符串表解析 NameStringRef 获取实际类型名 */
        FString ActualTypeName = ResolveStringRef(TypeDef.NameStringRef);
        /* 如果 NameStringRef 无效（-1），使用 TypeIndex 作为 fallback 键 */
        if (TypeDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(TypeDef.TypeIndex);
            if (FallbackKey == TypeName)
            {
                TypeNameCache.Add(TypeName, i);
                return i;
            }
            continue;
        }
        /* 直接比较实际类型名（支持简单类型名匹配） */
        if (ActualTypeName == TypeName)
        {
            TypeNameCache.Add(TypeName, i);
            return i;
        }
        /* 尝试使用 IrNameKey::MakeTypeName() 生成的完整键匹配 */
        FString Namespace = ResolveStringRef(TypeDef.NamespaceStringRef);
        int32_t Arity = TypeDef.GenericArgIndices.Num();
        FString FullTypeKey = IrNameKey::MakeTypeName(Namespace, ActualTypeName, Arity);
        if (FullTypeKey == TypeName)
        {
            TypeNameCache.Add(TypeName, i);
            return i;
        }
    }

    return INDEX_NONE;
}

/**
 * 解析字段引用索引
 * 在全局字段定义表中查找字段名对应的索引
 * 使用 IrNameKey::MakeFieldName() 生成唯一键进行缓存查找
 * @param FieldName 字段名
 * @return 字段定义索引，未找到返回 INDEX_NONE
 */
int32_t FIrGenerator::ResolveFieldRef(const FString& FieldName)
{
    /* 先从缓存查找 */
    const int32_t* CachedIdx = FieldNameCache.Find(FieldName);
    if (CachedIdx != nullptr)
    {
        return *CachedIdx;
    }

    if (FieldDefs == nullptr)
    {
        return INDEX_NONE;
    }

    /* 在字段定义表中线性查找，通过字符串表解析实际字段名后比较 */
    for (int32_t i = 0; i < FieldDefs->Num(); ++i)
    {
        const FIrpFieldDefinition& FieldDef = (*FieldDefs)[i];
        /* 通过字符串表解析 NameStringRef 获取实际字段名 */
        FString ActualFieldName = ResolveStringRef(FieldDef.NameStringRef);
        /* 如果 NameStringRef 无效（-1），使用 FieldIndex 作为 fallback 键 */
        if (FieldDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(FieldDef.FieldIndex);
            if (FallbackKey == FieldName)
            {
                FieldNameCache.Add(FieldName, i);
                return i;
            }
            continue;
        }
        /* 直接比较实际字段名（支持简单字段名匹配） */
        if (ActualFieldName == FieldName)
        {
            FieldNameCache.Add(FieldName, i);
            return i;
        }
        /* 尝试使用 IrNameKey::MakeFieldName() 生成的完整键匹配 */
        if (TypeDefs != nullptr && FieldDef.DeclaringTypeIndex >= 0 && FieldDef.DeclaringTypeIndex < TypeDefs->Num())
        {
            const FIrpTypeDefinition& DeclaringType = (*TypeDefs)[FieldDef.DeclaringTypeIndex];
            FString DeclaringTypeName = ResolveStringRef(DeclaringType.NameStringRef);
            FString FieldType = TEXT("?");
            if (FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
            {
                FieldType = ResolveStringRef((*TypeDefs)[FieldDef.FieldTypeIndex].NameStringRef);
            }
            FString FullFieldKey = IrNameKey::MakeFieldName(DeclaringTypeName, ActualFieldName, FieldType);
            if (FullFieldKey == FieldName)
            {
                FieldNameCache.Add(FieldName, i);
                return i;
            }
        }
    }

    return INDEX_NONE;
}

/**
 * 构建方法名缓存
 * 遍历方法定义表，通过字符串表解析 NameStringRef 获取实际方法名，
 * 使用 IrNameKey::MakeMethodName() 生成唯一键映射到定义索引
 */
void FIrGenerator::BuildMethodNameCache()
{
    MethodNameCache.Reset();
    if (MethodDefs == nullptr)
    {
        return;
    }

    for (int32_t i = 0; i < MethodDefs->Num(); ++i)
    {
        const FIrpMethodDefinition& MethodDef = (*MethodDefs)[i];
        /* 如果 NameStringRef 无效（-1），使用 MethodIndex 作为 fallback 键 */
        if (MethodDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(MethodDef.MethodIndex);
            if (!MethodNameCache.Contains(FallbackKey))
            {
                MethodNameCache.Add(FallbackKey, i);
            }
            continue;
        }
        /* 通过字符串表解析 NameStringRef 获取实际方法名 */
        FString ActualMethodName = ResolveStringRef(MethodDef.NameStringRef);
        /* 添加简单方法名键（支持直接用方法名查找） */
        if (!ActualMethodName.IsEmpty() && !MethodNameCache.Contains(ActualMethodName))
        {
            MethodNameCache.Add(ActualMethodName, i);
        }
        /* 使用 IrNameKey::MakeMethodName() 生成完整唯一键 */
        if (TypeDefs != nullptr && MethodDef.DeclaringTypeIndex >= 0 && MethodDef.DeclaringTypeIndex < TypeDefs->Num())
        {
            const FIrpTypeDefinition& DeclaringType = (*TypeDefs)[MethodDef.DeclaringTypeIndex];
            FString DeclaringTypeName = ResolveStringRef(DeclaringType.NameStringRef);
            FString Namespace = ResolveStringRef(DeclaringType.NamespaceStringRef);
            FString FullTypeName = IrNameKey::MakeTypeName(Namespace, DeclaringTypeName);
            /* 构建参数类型列表 */
            TArray<FString> ParamTypes;
            for (int32_t ParamIdx : MethodDef.ParameterTypeIndices)
            {
                if (ParamIdx >= 0 && ParamIdx < TypeDefs->Num())
                {
                    const FIrpTypeDefinition& ParamType = (*TypeDefs)[ParamIdx];
                    ParamTypes.Add(ResolveStringRef(ParamType.NameStringRef));
                }
                else
                {
                    ParamTypes.Add(TEXT("?"));
                }
            }
            /* 返回类型 */
            FString ReturnTypeName = TEXT("void");
            if (MethodDef.ReturnTypeIndex >= 0 && MethodDef.ReturnTypeIndex < TypeDefs->Num())
            {
                ReturnTypeName = ResolveStringRef((*TypeDefs)[MethodDef.ReturnTypeIndex].NameStringRef);
            }
            FString FullMethodKey = IrNameKey::MakeMethodName(FullTypeName, ActualMethodName, ParamTypes, ReturnTypeName);
            if (!MethodNameCache.Contains(FullMethodKey))
            {
                MethodNameCache.Add(FullMethodKey, i);
            }
        }
    }
}

/**
 * 构建类型名缓存
 * 遍历类型定义表，通过字符串表解析 NameStringRef 获取实际类型名，
 * 使用 IrNameKey::MakeTypeName() 生成唯一键映射到定义索引
 */
void FIrGenerator::BuildTypeNameCache()
{
    TypeNameCache.Reset();
    if (TypeDefs == nullptr)
    {
        return;
    }

    for (int32_t i = 0; i < TypeDefs->Num(); ++i)
    {
        const FIrpTypeDefinition& TypeDef = (*TypeDefs)[i];
        /* 如果 NameStringRef 无效（-1），使用 TypeIndex 作为 fallback 键 */
        if (TypeDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(TypeDef.TypeIndex);
            if (!TypeNameCache.Contains(FallbackKey))
            {
                TypeNameCache.Add(FallbackKey, i);
            }
            continue;
        }
        /* 通过字符串表解析 NameStringRef 获取实际类型名 */
        FString ActualTypeName = ResolveStringRef(TypeDef.NameStringRef);
        /* 添加简单类型名键（支持直接用类型名查找） */
        if (!ActualTypeName.IsEmpty() && !TypeNameCache.Contains(ActualTypeName))
        {
            TypeNameCache.Add(ActualTypeName, i);
        }
        /* 使用 IrNameKey::MakeTypeName() 生成完整唯一键 */
        FString Namespace = ResolveStringRef(TypeDef.NamespaceStringRef);
        int32_t Arity = TypeDef.GenericArgIndices.Num();
        FString FullTypeKey = IrNameKey::MakeTypeName(Namespace, ActualTypeName, Arity);
        if (!TypeNameCache.Contains(FullTypeKey))
        {
            TypeNameCache.Add(FullTypeKey, i);
        }
    }
}

/**
 * 构建字段名缓存
 * 遍历字段定义表，通过字符串表解析 NameStringRef 获取实际字段名，
 * 使用 IrNameKey::MakeFieldName() 生成唯一键映射到定义索引
 */
void FIrGenerator::BuildFieldNameCache()
{
    FieldNameCache.Reset();
    if (FieldDefs == nullptr)
    {
        return;
    }

    for (int32_t i = 0; i < FieldDefs->Num(); ++i)
    {
        const FIrpFieldDefinition& FieldDef = (*FieldDefs)[i];
        /* 如果 NameStringRef 无效（-1），使用 FieldIndex 作为 fallback 键 */
        if (FieldDef.NameStringRef < 0)
        {
            FString FallbackKey = FString::FromInt(FieldDef.FieldIndex);
            if (!FieldNameCache.Contains(FallbackKey))
            {
                FieldNameCache.Add(FallbackKey, i);
            }
            continue;
        }
        /* 通过字符串表解析 NameStringRef 获取实际字段名 */
        FString ActualFieldName = ResolveStringRef(FieldDef.NameStringRef);
        /* 添加简单字段名键（支持直接用字段名查找） */
        if (!ActualFieldName.IsEmpty() && !FieldNameCache.Contains(ActualFieldName))
        {
            FieldNameCache.Add(ActualFieldName, i);
        }
        /* 使用 IrNameKey::MakeFieldName() 生成完整唯一键 */
        if (TypeDefs != nullptr && FieldDef.DeclaringTypeIndex >= 0 && FieldDef.DeclaringTypeIndex < TypeDefs->Num())
        {
            const FIrpTypeDefinition& DeclaringType = (*TypeDefs)[FieldDef.DeclaringTypeIndex];
            FString DeclaringTypeName = ResolveStringRef(DeclaringType.NameStringRef);
            FString FieldType = TEXT("?");
            if (FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
            {
                FieldType = ResolveStringRef((*TypeDefs)[FieldDef.FieldTypeIndex].NameStringRef);
            }
            FString FullFieldKey = IrNameKey::MakeFieldName(DeclaringTypeName, ActualFieldName, FieldType);
            if (!FieldNameCache.Contains(FullFieldKey))
            {
                FieldNameCache.Add(FullFieldKey, i);
            }
        }
    }
}

/**
 * 通过字符串表索引解析实际字符串
 * NameStringRef 为 -1 或 StringTable 未设置时返回空串
 * @param NameStringRef 字符串表索引
 * @return 解析出的实际字符串
 */
FString FIrGenerator::ResolveStringRef(int32_t NameStringRef) const
{
    if (StringTable == nullptr || NameStringRef < 0 || NameStringRef >= StringTable->Num())
    {
        return TEXT("");
    }
    return (*StringTable)[NameStringRef];
}
