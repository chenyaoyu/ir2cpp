#include "ir2cpp/IlToIrConverter.h"
#include "ir2cpp/PeMetadataParser.h"
#include "ir2cpp/SignatureParser.h"
#include "ir2cpp/AssemblyResolver.h"

namespace ir2cpp
{

    /** 构造函数 */
    FIlToIrConverter::FIlToIrConverter()
    {
    }

    /** 析构函数 */
    FIlToIrConverter::~FIlToIrConverter()
    {
    }

    /**
     * 将IL方法体转换为IR方法
     * 入口函数，初始化输出结构后调用核心转换逻辑
     */
    bool FIlToIrConverter::Convert(const FIlMethodBody& IlBody,
        const FIrpMethodDefinition& MethodDef,
        FIrpCompileContext& Context,
        FIrpMethod& OutIrMethod)
    {
        /* 初始化输出IR方法 */
        OutIrMethod.MethodDefIndex = MethodDef.MethodIndex;
        OutIrMethod.Instructions.clear();
        OutIrMethod.ExHandlers.clear();
        OutIrMethod.LocalCount = MethodDef.LocalCount;
        OutIrMethod.ParamCount = MethodDef.ParamCount;
        OutIrMethod.RegCount = 0;
        OutIrMethod.LocalTypes.clear();
        OutIrMethod.ParamTypes.clear();
        OutIrMethod.ReturnType = EIrpStackType::I4;

        /* 执行核心转换 */
        bool bResult = ConvertCore(IlBody, MethodDef, Context, OutIrMethod);

        return bResult;
    }

    /**
     * 执行IL→IR转换的核心逻辑
     * 遍历IL指令，模拟评估栈，生成寄存器IR指令
     */
    bool FIlToIrConverter::ConvertCore(const FIlMethodBody& IlBody,
        const FIrpMethodDefinition& MethodDef,
        FIrpCompileContext& Context,
        FIrpMethod& OutIrMethod)
    {
        FRegAllocator RegAlloc;
        TArray<FStackItem> EvalStack;
        TMap<int32_t, int32_t> IlToIrIndex;  /* IL偏移 → IR指令索引映射 */

        /* 收集所有 filter 块的起始偏移，用于在 filter 块头部插入 IrpBeginFilter */
        TSet<int32_t> FilterStartOffsets;
        for (const FIlExceptionHandler& Handler : IlBody.ExHandlers)
        {
            if (Handler.HandlerKind == 1 && Handler.FilterOffset >= 0) /* Filter类型 */
            {
                FilterStartOffsets.insert(Handler.FilterOffset);
            }
        }

        /* 第一遍：预计算每条IL指令产生的IR指令数量，建立完整的偏移映射表 */
        /* 这样前向跳转也能正确映射到目标IR指令索引 */
        int32_t IrIndexCounter = 0;
        for (int32_t i = 0; i < static_cast<int32_t>(IlBody.Instructions.size()); ++i)
        {
            const FIlInstruction& IlInstr = IlBody.Instructions[i];

            /* 如果当前IL偏移是 filter 块起始，IrpBeginFilter 占用1条IR指令 */
            /* IlToIrIndex[FilterOffset] 指向 IrpBeginFilter，运行时跳转到此处执行 */
            int32_t BeginFilterCount = 0;
            if (FilterStartOffsets.count(IlInstr.Offset) > 0)
            {
                BeginFilterCount = 1; /* IrpBeginFilter */
            }

            IlToIrIndex[IlInstr.Offset] = IrIndexCounter; /* 指向 IrpBeginFilter（如果有） */
            IrIndexCounter += BeginFilterCount;

            /* 估算每条IL指令产生的IR指令数量 */
            EIlOpcode IlOp = IlInstr.Opcode;
            int32_t IrCount = 1;  /* 大多数IL指令产生1条IR指令 */

            /* 复合分支指令（Beq/Bge/Bgt/Ble/Blt/Bne_Un）产生2条IR指令：比较+条件跳转 */
            if (IlOp == EIlOpcode::Beq || IlOp == EIlOpcode::Beq_S
                || IlOp == EIlOpcode::Bge || IlOp == EIlOpcode::Bge_S
                || IlOp == EIlOpcode::Bgt || IlOp == EIlOpcode::Bgt_S
                || IlOp == EIlOpcode::Ble || IlOp == EIlOpcode::Ble_S
                || IlOp == EIlOpcode::Blt || IlOp == EIlOpcode::Blt_S
                || IlOp == EIlOpcode::Bne_Un || IlOp == EIlOpcode::Bne_Un_S)
            {
                IrCount = 2;  /* 比较指令 + BrTrue/BrFalse */
            }
            /* Dup产生1条IR指令（LdLoc复制） */
            /* Pop不产生IR指令，但为简化估算仍计为1 */
            /* Switch产生1条IR指令（但操作数较多） */

            IrIndexCounter += IrCount;
        }

        /* 第二遍：遍历IL指令，逐条转换并生成IR指令 */
        for (int32_t i = 0; i < static_cast<int32_t>(IlBody.Instructions.size()); ++i)
        {
            const FIlInstruction& IlInstr = IlBody.Instructions[i];
            EIlOpcode IlOp = IlInstr.Opcode;

            /* filter 块头部：插入 IrpBeginFilter，将异常对象载入寄存器并压入求值栈 */
            /* IL 语义：进入 filter 块时异常对象已在栈顶，IR 需显式用 IrpBeginFilter 获取 */
            if (FilterStartOffsets.count(IlInstr.Offset) > 0)
            {
                int32_t ExReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBeginFilter, EIrpStackType::Obj, { ExReg });
                PushStack(EvalStack, ExReg, EIrpStackType::Obj);
            }

            /* ===== 常量载入 ===== */
            if (IlOp == EIlOpcode::Ldc_I4_M1 || IlOp == EIlOpcode::Ldc_I4_0
                || IlOp == EIlOpcode::Ldc_I4_1 || IlOp == EIlOpcode::Ldc_I4_2
                || IlOp == EIlOpcode::Ldc_I4_3 || IlOp == EIlOpcode::Ldc_I4_4
                || IlOp == EIlOpcode::Ldc_I4_5 || IlOp == EIlOpcode::Ldc_I4_6
                || IlOp == EIlOpcode::Ldc_I4_7 || IlOp == EIlOpcode::Ldc_I4_8)
            {
                /* Ldc_I4_0 ~ Ldc_I4_8 和 Ldc_I4_M1：内联常量 */
                int32_t ConstVal = 0;
                if (IlOp == EIlOpcode::Ldc_I4_M1) ConstVal = -1;
                else ConstVal = static_cast<int32_t>(IlOp) - static_cast<int32_t>(EIlOpcode::Ldc_I4_0);
                int32_t Reg = RegAlloc.Alloc();
                EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpLdcI4, EIrpStackType::I4, ConstVal, { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Ldc_I4_S || IlOp == EIlOpcode::Ldc_I4)
            {
                /* Ldc_I4_S（int8）和 Ldc_I4（int32） */
                int32_t Reg = RegAlloc.Alloc();
                EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpLdcI4, EIrpStackType::I4,
                    static_cast<int64_t>(IlInstr.IntOperand), { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Ldc_I8)
            {
                /* Ldc_I8：64位整数常量 */
                int32_t Reg = RegAlloc.Alloc();
                EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpLdcI8, EIrpStackType::I8,
                    IlInstr.LongOperand, { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::I8);
            }
            else if (IlOp == EIlOpcode::Ldc_R4)
            {
                /* Ldc_R4：32位浮点常量 */
                int32_t Reg = RegAlloc.Alloc();
                EmitIrFloat(OutIrMethod.Instructions, EIrpOpcode::IrpLdcR4, EIrpStackType::R4,
                    static_cast<double>(IlInstr.FloatOperand), { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::R4);
            }
            else if (IlOp == EIlOpcode::Ldc_R8)
            {
                /* Ldc_R8：64位浮点常量 */
                int32_t Reg = RegAlloc.Alloc();
                EmitIrFloat(OutIrMethod.Instructions, EIrpOpcode::IrpLdcR8, EIrpStackType::R8,
                    IlInstr.DoubleOperand, { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::R8);
            }
            else if (IlOp == EIlOpcode::LdNull)
            {
                /* LdNull：载入null引用 */
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdNull, EIrpStackType::Obj, { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::LdStr)
            {
                /* LdStr：载入字符串字面量 */
                int32_t StrIndex = ResolveToken(IlInstr.TokenOperand, Context);
                int32_t Reg = RegAlloc.Alloc();
                EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpLdStr, EIrpStackType::Obj,
                    static_cast<int64_t>(StrIndex), { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            /* ===== 局部变量/参数载入 ===== */
            else if (IlOp == EIlOpcode::LdLoc_0 || IlOp == EIlOpcode::LdLoc_1
                || IlOp == EIlOpcode::LdLoc_2 || IlOp == EIlOpcode::LdLoc_3)
            {
                int32_t VarIdx = static_cast<int32_t>(IlOp) - static_cast<int32_t>(EIlOpcode::LdLoc_0);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdLoc, EIrpStackType::I4, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::LdLoc_S || IlOp == EIlOpcode::LdLoc)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdLoc, EIrpStackType::I4, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::LdArg_0 || IlOp == EIlOpcode::LdArg_1
                || IlOp == EIlOpcode::LdArg_2 || IlOp == EIlOpcode::LdArg_3)
            {
                int32_t VarIdx = static_cast<int32_t>(IlOp) - static_cast<int32_t>(EIlOpcode::LdArg_0);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdArg, EIrpStackType::I4, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::LdArg_S || IlOp == EIlOpcode::LdArg)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdArg, EIrpStackType::I4, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            /* ===== 局部变量/参数存储 ===== */
            else if (IlOp == EIlOpcode::StLoc_0 || IlOp == EIlOpcode::StLoc_1
                || IlOp == EIlOpcode::StLoc_2 || IlOp == EIlOpcode::StLoc_3)
            {
                int32_t VarIdx = static_cast<int32_t>(IlOp) - static_cast<int32_t>(EIlOpcode::StLoc_0);
                FStackItem Src = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStLoc, EIrpStackType::I4, { VarIdx, Src.RegIndex });
            }
            else if (IlOp == EIlOpcode::StLoc_S || IlOp == EIlOpcode::StLoc)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                FStackItem Src = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStLoc, EIrpStackType::I4, { VarIdx, Src.RegIndex });
            }
            else if (IlOp == EIlOpcode::StArg_S || IlOp == EIlOpcode::StArg)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                FStackItem Src = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStArg, EIrpStackType::I4, { VarIdx, Src.RegIndex });
            }
            /* ===== 算术/位运算（双目） ===== */
            else if (IlOp == EIlOpcode::Add || IlOp == EIlOpcode::Sub
                || IlOp == EIlOpcode::Mul || IlOp == EIlOpcode::Div
                || IlOp == EIlOpcode::Div_Un || IlOp == EIlOpcode::Rem
                || IlOp == EIlOpcode::Rem_Un || IlOp == EIlOpcode::And
                || IlOp == EIlOpcode::Or || IlOp == EIlOpcode::Xor
                || IlOp == EIlOpcode::Shl || IlOp == EIlOpcode::Shr
                || IlOp == EIlOpcode::Shr_Un || IlOp == EIlOpcode::Add_Ovf
                || IlOp == EIlOpcode::Add_Ovf_Un || IlOp == EIlOpcode::Mul_Ovf
                || IlOp == EIlOpcode::Mul_Ovf_Un || IlOp == EIlOpcode::Sub_Ovf
                || IlOp == EIlOpcode::Sub_Ovf_Un)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                EIrpOpcode IrOp = MapIlToIrOpcode(IlOp);
                EIrpStackType ResultType = Left.StackType;
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, IrOp, ResultType, { Reg, Left.RegIndex, Right.RegIndex });
                PushStack(EvalStack, Reg, ResultType);
            }
            /* ===== 单目运算 ===== */
            else if (IlOp == EIlOpcode::Neg)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNeg, Val.StackType, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, Val.StackType);
            }
            else if (IlOp == EIlOpcode::Not)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNot, Val.StackType, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, Val.StackType);
            }
            /* ===== 比较运算 ===== */
            else if (IlOp == EIlOpcode::Ceq || IlOp == EIlOpcode::Cgt
                || IlOp == EIlOpcode::Cgt_Un || IlOp == EIlOpcode::Clt
                || IlOp == EIlOpcode::Clt_Un)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                EIrpOpcode IrOp = MapIlToIrOpcode(IlOp);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, IrOp, EIrpStackType::I4, { Reg, Left.RegIndex, Right.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            /* ===== 类型转换 ===== */
            else if (IlOp == EIlOpcode::Conv_I4 || IlOp == EIlOpcode::Conv_U4)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvI4, EIrpStackType::I4, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Conv_I8 || IlOp == EIlOpcode::Conv_U8)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvI8, EIrpStackType::I8, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I8);
            }
            else if (IlOp == EIlOpcode::Conv_R4)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvR4, EIrpStackType::R4, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::R4);
            }
            else if (IlOp == EIlOpcode::Conv_R8)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvR8, EIrpStackType::R8, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::R8);
            }
            else if (IlOp == EIlOpcode::Conv_I || IlOp == EIlOpcode::Conv_U)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvPtr, EIrpStackType::Ptr, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            else if (IlOp == EIlOpcode::Conv_I1 || IlOp == EIlOpcode::Conv_I2
                || IlOp == EIlOpcode::Conv_Ovf_I1 || IlOp == EIlOpcode::Conv_Ovf_I2
                || IlOp == EIlOpcode::Conv_Ovf_U1 || IlOp == EIlOpcode::Conv_Ovf_U2
                || IlOp == EIlOpcode::Conv_Ovf_I4 || IlOp == EIlOpcode::Conv_Ovf_U4)
            {
                /* I1/I2/U1/U2在IR中统一为I4 */
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvI4, EIrpStackType::I4, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Conv_Ovf_I8 || IlOp == EIlOpcode::Conv_Ovf_U8)
            {
                FStackItem Val = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvI8, EIrpStackType::I8, { Reg, Val.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I8);
            }
            /* ===== 无条件分支 ===== */
            else if (IlOp == EIlOpcode::Br || IlOp == EIlOpcode::Br_S)
            {
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBr, EIrpStackType::I4, { TargetIrIdx });
            }
            /* ===== 条件分支 ===== */
            else if (IlOp == EIlOpcode::Brtrue || IlOp == EIlOpcode::Brtrue_S)
            {
                FStackItem Cond = PopStack(EvalStack);
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { Cond.RegIndex, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Brfalse || IlOp == EIlOpcode::Brfalse_S)
            {
                FStackItem Cond = PopStack(EvalStack);
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrFalse, EIrpStackType::I4, { Cond.RegIndex, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Beq || IlOp == EIlOpcode::Beq_S)
            {
                /* Beq = Ceq + Brtrue */
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpEq, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Bne_Un || IlOp == EIlOpcode::Bne_Un_S)
            {
                /* Bne_Un = Ceq + Brfalse */
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpEq, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrFalse, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Bge || IlOp == EIlOpcode::Bge_S)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpGe, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Bgt || IlOp == EIlOpcode::Bgt_S)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpGt, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Ble || IlOp == EIlOpcode::Ble_S)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLe, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Blt || IlOp == EIlOpcode::Blt_S)
            {
                FStackItem Right = PopStack(EvalStack);
                FStackItem Left = PopStack(EvalStack);
                int32_t CmpReg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLt, EIrpStackType::I4, { CmpReg, Left.RegIndex, Right.RegIndex });
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBrTrue, EIrpStackType::I4, { CmpReg, TargetIrIdx });
            }
            /* ===== Switch ===== */
            else if (IlOp == EIlOpcode::Switch)
            {
                FStackItem Val = PopStack(EvalStack);
                TArray<int32_t> Targets;
                Targets.push_back(Val.RegIndex);
                Targets.push_back(static_cast<int32_t>(IlInstr.SwitchTargets.size()));
                for (int32_t t : IlInstr.SwitchTargets)
                {
                    Targets.push_back(MapBranchTarget(t, IlToIrIndex));
                }
                TArray<int32_t> Ops;
                for (size_t oi = 0; oi < Targets.size() && oi < 4; ++oi)
                {
                    Ops.push_back(Targets[oi]);
                }
                /* 如果目标数超过操作数数组容量，将剩余目标存入IntConstant */
                int64_t ExtraTargets = 0;
                if (Targets.size() > 4)
                {
                    /* 将额外目标数编码到IntConstant */
                    ExtraTargets = static_cast<int64_t>(Targets.size());
                }
                if (ExtraTargets != 0)
                {
                    EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpSwitch, EIrpStackType::I4,
                        ExtraTargets, Ops);
                }
                else
                {
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpSwitch, EIrpStackType::I4, Ops);
                }
            }
            /* ===== 方法调用 ===== */
            else if (IlOp == EIlOpcode::Call)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                /* 查找方法定义以获取参数数量和返回类型 */
                int32_t ArgCount = 0;
                bool bHasReturn = false;
                int32_t MethodIdx = -1;  /* IR指令操作数使用的方法索引 */

                if (TokenResult.Kind == ETokenResolveKind::MethodDef)
                {
                    /* MethodDef：直接使用编译上下文的方法定义 */
                    MethodIdx = TokenResult.GetMethodIndex();
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                        bHasReturn = Context.MethodDefs[MethodIdx].ReturnTypeIndex >= 0;
                        /* 非静态方法需要额外弹出this */
                        if (!Context.MethodDefs[MethodIdx].bIsStatic)
                        {
                            ArgCount += 1;
                        }
                    }
                }
                else if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    /* MethodSpec：泛型方法实例化，使用MethodSpec表索引作为操作数 */
                    MethodIdx = TokenResult.GetMethodSpecIndex();
                    ArgCount = TokenResult.MethodParamCount;
                    bHasReturn = TokenResult.bMethodHasReturn;
                    if (TokenResult.bMethodIsInstance)
                    {
                        ArgCount += 1;
                    }
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && !TokenResult.bIsFieldRef)
                {
                    /* MemberRef：跨程序集方法引用，使用MemberRef表索引作为操作数 */
                    MethodIdx = TokenResult.GetMemberRefIndex();
                    if (TokenResult.bHasMethodSig)
                    {
                        ArgCount = TokenResult.MethodParamCount;
                        bHasReturn = TokenResult.bMethodHasReturn;
                        if (TokenResult.bMethodIsInstance)
                        {
                            ArgCount += 1;
                        }
                    }
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    MethodIdx = ResolveToken(IlInstr.TokenOperand, Context);
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                        bHasReturn = Context.MethodDefs[MethodIdx].ReturnTypeIndex >= 0;
                        if (!Context.MethodDefs[MethodIdx].bIsStatic)
                        {
                            ArgCount += 1;
                        }
                    }
                }

                /* 逆序弹出参数 */
                TArray<FStackItem> Args;
                for (int32_t a = 0; a < ArgCount; ++a)
                {
                    Args.insert(Args.begin(), PopStack(EvalStack));
                }

                /* MethodSpec：泛型方法调用，发射IrpCallGeneric */
                if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    /*
                     * IrpCallGeneric操作数布局:
                     * [DestReg, OriginalMethodIdx, bIsMemberRef, TypeArgCount, TypeArg1...TypeArgN, ArgCount, Arg1...ArgN]
                     * DestReg: 结果寄存器（-1表示无返回值）
                     * OriginalMethodIdx: 原始方法定义索引（MethodDef或MemberRef索引）
                     * bIsMemberRef: 原始方法是否为MemberRef（1=MemberRef，0=MethodDef）
                     * TypeArgCount: 泛型类型实参数量
                     * TypeArg1...TypeArgN: 泛型类型实参的类型索引
                     * ArgCount: 方法参数数量（包含this）
                     * Arg1...ArgN: 参数寄存器索引
                     */
                    int32_t DestReg = -1;
                    if (bHasReturn)
                    {
                        DestReg = RegAlloc.Alloc();
                    }

                    TArray<int32_t> Ops;
                    /* DestReg: 结果寄存器 */
                    Ops.push_back(DestReg);
                    /* OriginalMethodIdx: 原始方法定义索引 */
                    Ops.push_back(TokenResult.OriginalMethodIndex);
                    /* bIsMemberRef: 原始方法是否为MemberRef标志 */
                    Ops.push_back(TokenResult.bOriginalIsMemberRef ? 1 : 0);
                    /* TypeArgCount: 泛型类型实参数量 */
                    Ops.push_back(TokenResult.GenericArgCount);
                    /* TypeArg1...TypeArgN: 泛型类型实参的类型索引 */
                    for (int32_t t = 0; t < TokenResult.GenericArgCount; ++t)
                    {
                        if (t < static_cast<int32_t>(TokenResult.GenericArgTypeIndices.size()))
                        {
                            Ops.push_back(TokenResult.GenericArgTypeIndices[t]);
                        }
                        else
                        {
                            Ops.push_back(-1);
                        }
                    }
                    /* ArgCount: 方法参数数量（包含this） */
                    Ops.push_back(ArgCount);
                    /* Arg1...ArgN: 参数寄存器索引 */
                    for (const FStackItem& Arg : Args)
                    {
                        Ops.push_back(Arg.RegIndex);
                    }

                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCallGeneric,
                        EIrpStackType::I4, Ops);
                    if (bHasReturn && DestReg >= 0)
                    {
                        PushStack(EvalStack, DestReg, EIrpStackType::I4);
                    }
                }
                else
                {
                    /* 非泛型调用：使用IrpCall */
                    TArray<int32_t> Ops;
                    Ops.push_back(MethodIdx);
                    for (const FStackItem& Arg : Args)
                    {
                        Ops.push_back(Arg.RegIndex);
                    }

                    if (bHasReturn)
                    {
                        int32_t Reg = RegAlloc.Alloc();
                        Ops.insert(Ops.begin() + 1, Reg);
                        EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCall, EIrpStackType::I4, Ops);
                        PushStack(EvalStack, Reg, EIrpStackType::I4);
                    }
                    else
                    {
                        EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCall, EIrpStackType::I4, Ops);
                    }
                }
            }
            else if (IlOp == EIlOpcode::Callvirt)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t ArgCount = 0;
                bool bHasReturn = false;
                int32_t MethodIdx = -1;

                if (TokenResult.Kind == ETokenResolveKind::MethodDef)
                {
                    /* MethodDef：直接使用编译上下文的方法定义 */
                    MethodIdx = TokenResult.GetMethodIndex();
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                        bHasReturn = Context.MethodDefs[MethodIdx].ReturnTypeIndex >= 0;
                        /* Callvirt总是有this参数 */
                        ArgCount += 1;
                    }
                }
                else if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    /* MethodSpec：泛型方法实例化 */
                    MethodIdx = TokenResult.GetMethodSpecIndex();
                    ArgCount = TokenResult.MethodParamCount;
                    bHasReturn = TokenResult.bMethodHasReturn;
                    /* Callvirt总是有this参数 */
                    ArgCount += 1;
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && !TokenResult.bIsFieldRef)
                {
                    /* MemberRef：跨程序集方法引用 */
                    MethodIdx = TokenResult.GetMemberRefIndex();
                    if (TokenResult.bHasMethodSig)
                    {
                        ArgCount = TokenResult.MethodParamCount;
                        bHasReturn = TokenResult.bMethodHasReturn;
                        /* Callvirt总是有this参数 */
                        ArgCount += 1;
                    }
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    MethodIdx = ResolveToken(IlInstr.TokenOperand, Context);
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                        bHasReturn = Context.MethodDefs[MethodIdx].ReturnTypeIndex >= 0;
                        ArgCount += 1;
                    }
                }

                TArray<FStackItem> Args;
                for (int32_t a = 0; a < ArgCount; ++a)
                {
                    Args.insert(Args.begin(), PopStack(EvalStack));
                }

                /* MethodSpec：泛型方法调用，发射IrpCallGeneric（运行时处理虚分派） */
                if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    /*
                     * IrpCallGeneric操作数布局:
                     * [DestReg, OriginalMethodIdx, bIsMemberRef, TypeArgCount, TypeArg1...TypeArgN, ArgCount, Arg1...ArgN]
                     * DestReg: 结果寄存器（-1表示无返回值）
                     * OriginalMethodIdx: 原始方法定义索引（MethodDef或MemberRef索引）
                     * bIsMemberRef: 原始方法是否为MemberRef（1=MemberRef，0=MethodDef）
                     * TypeArgCount: 泛型类型实参数量
                     * TypeArg1...TypeArgN: 泛型类型实参的类型索引
                     * ArgCount: 方法参数数量（包含this）
                     * Arg1...ArgN: 参数寄存器索引
                     */
                    int32_t DestReg = -1;
                    if (bHasReturn)
                    {
                        DestReg = RegAlloc.Alloc();
                    }

                    TArray<int32_t> Ops;
                    /* DestReg: 结果寄存器 */
                    Ops.push_back(DestReg);
                    /* OriginalMethodIdx: 原始方法定义索引 */
                    Ops.push_back(TokenResult.OriginalMethodIndex);
                    /* bIsMemberRef: 原始方法是否为MemberRef标志 */
                    Ops.push_back(TokenResult.bOriginalIsMemberRef ? 1 : 0);
                    /* TypeArgCount: 泛型类型实参数量 */
                    Ops.push_back(TokenResult.GenericArgCount);
                    /* TypeArg1...TypeArgN: 泛型类型实参的类型索引 */
                    for (int32_t t = 0; t < TokenResult.GenericArgCount; ++t)
                    {
                        if (t < static_cast<int32_t>(TokenResult.GenericArgTypeIndices.size()))
                        {
                            Ops.push_back(TokenResult.GenericArgTypeIndices[t]);
                        }
                        else
                        {
                            Ops.push_back(-1);
                        }
                    }
                    /* ArgCount: 方法参数数量（包含this） */
                    Ops.push_back(ArgCount);
                    /* Arg1...ArgN: 参数寄存器索引 */
                    for (const FStackItem& Arg : Args)
                    {
                        Ops.push_back(Arg.RegIndex);
                    }

                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCallGeneric,
                        EIrpStackType::I4, Ops);
                    if (bHasReturn && DestReg >= 0)
                    {
                        PushStack(EvalStack, DestReg, EIrpStackType::I4);
                    }
                }
                else
                {
                    /* 非泛型虚调用：使用IrpCallVirt */
                    /* 构建IrpCallVirt操作数布局: [DestReg, TypeIdx, Slot, ArgCount, Arg1, Arg2, ...] */
                    /* 运行时通过TypeIdx和Slot执行虚表查找，ArgCount指示参数数量 */
                    int32_t TypeIdx = -1;
                    int32_t VSlot = -1;
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        TypeIdx = Context.MethodDefs[MethodIdx].DeclaringTypeIndex;
                        VSlot = static_cast<int32_t>(Context.MethodDefs[MethodIdx].Slot);
                    }

                    TArray<int32_t> Ops;
                    /* DestReg: 有返回值时分配结果寄存器，无返回值时填-1 */
                    int32_t DestReg = -1;
                    if (bHasReturn)
                    {
                        DestReg = RegAlloc.Alloc();
                    }
                    Ops.push_back(DestReg);
                    /* TypeIdx: 声明类型索引，运行时用于虚表查找 */
                    Ops.push_back(TypeIdx);
                    /* Slot: 虚表槽位号，运行时通过此索引从vtable获取实际方法 */
                    Ops.push_back(VSlot);
                    /* ArgCount: 参数数量（包含this） */
                    Ops.push_back(ArgCount);
                    /* 参数寄存器列表 */
                    for (const FStackItem& Arg : Args)
                    {
                        Ops.push_back(Arg.RegIndex);
                    }

                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCallVirt, EIrpStackType::I4, Ops);
                    if (bHasReturn && DestReg >= 0)
                    {
                        PushStack(EvalStack, DestReg, EIrpStackType::I4);
                    }
                }
            }
            else if (IlOp == EIlOpcode::Newobj)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t ArgCount = 0;
                int32_t MethodIdx = -1;

                if (TokenResult.Kind == ETokenResolveKind::MethodDef)
                {
                    /* MethodDef：直接使用编译上下文的方法定义 */
                    MethodIdx = TokenResult.GetMethodIndex();
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                    }
                }
                else if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    /* MethodSpec：泛型构造函数实例化（罕见） */
                    MethodIdx = TokenResult.GetMethodSpecIndex();
                    ArgCount = TokenResult.MethodParamCount;
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && !TokenResult.bIsFieldRef)
                {
                    /* MemberRef：跨程序集构造函数引用 */
                    MethodIdx = TokenResult.GetMemberRefIndex();
                    if (TokenResult.bHasMethodSig)
                    {
                        ArgCount = TokenResult.MethodParamCount;
                    }
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    MethodIdx = ResolveToken(IlInstr.TokenOperand, Context);
                    if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                    {
                        ArgCount = Context.MethodDefs[MethodIdx].ParamCount;
                    }
                }

                TArray<FStackItem> Args;
                for (int32_t a = 0; a < ArgCount; ++a)
                {
                    Args.insert(Args.begin(), PopStack(EvalStack));
                }

                int32_t Reg = RegAlloc.Alloc();
                TArray<int32_t> Ops;
                Ops.push_back(MethodIdx);
                Ops.push_back(Reg);
                for (const FStackItem& Arg : Args)
                {
                    Ops.push_back(Arg.RegIndex);
                }
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNewObjCtor, EIrpStackType::Obj, Ops);
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::Calli)
            {
                /* 间接调用：弹出函数指针和参数 */
                FStackItem FtnPtr = PopStack(EvalStack);
                /* 简化处理：仅生成Call指令 */
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCall, EIrpStackType::I4, { FtnPtr.RegIndex, Reg });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            /* ===== 字段操作 ===== */
            else if (IlOp == EIlOpcode::Ldfld || IlOp == EIlOpcode::Ldflda)
            {
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t FieldIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::FieldDef)
                {
                    FieldIdx = TokenResult.GetFieldIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && TokenResult.bIsFieldRef)
                {
                    /* MemberRef字段引用：使用MemberRef表索引作为操作数 */
                    FieldIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    FieldIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdFld, EIrpStackType::I4, { Reg, Obj.RegIndex, FieldIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Stfld)
            {
                FStackItem Val = PopStack(EvalStack);
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t FieldIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::FieldDef)
                {
                    FieldIdx = TokenResult.GetFieldIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && TokenResult.bIsFieldRef)
                {
                    FieldIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    FieldIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStFld, EIrpStackType::I4, { FieldIdx, Obj.RegIndex, Val.RegIndex });
            }
            else if (IlOp == EIlOpcode::Ldsfld || IlOp == EIlOpcode::Ldsflda)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t FieldIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::FieldDef)
                {
                    FieldIdx = TokenResult.GetFieldIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && TokenResult.bIsFieldRef)
                {
                    FieldIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    FieldIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdSFld, EIrpStackType::I4, { Reg, FieldIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Stsfld)
            {
                FStackItem Val = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t FieldIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::FieldDef)
                {
                    FieldIdx = TokenResult.GetFieldIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && TokenResult.bIsFieldRef)
                {
                    FieldIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    FieldIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStSFld, EIrpStackType::I4, { FieldIdx, Val.RegIndex });
            }
            /* ===== 数组操作 ===== */
            else if (IlOp == EIlOpcode::Newarr)
            {
                FStackItem Size = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t ElemTypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    ElemTypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    /* TypeSpec：泛型实例化数组元素类型，使用TypeSpec表索引 */
                    ElemTypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    ElemTypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNewArr, EIrpStackType::Obj, { Reg, Size.RegIndex, ElemTypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::Ldelem_I4 || IlOp == EIlOpcode::Ldelem_I8
                || IlOp == EIlOpcode::Ldelem_R4 || IlOp == EIlOpcode::Ldelem_R8
                || IlOp == EIlOpcode::Ldelem_Ref || IlOp == EIlOpcode::Ldelem
                || IlOp == EIlOpcode::Ldelema)
            {
                FStackItem Index = PopStack(EvalStack);
                FStackItem Array = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EIrpStackType ElemType = EIrpStackType::I4;
                if (IlOp == EIlOpcode::Ldelem_I8) ElemType = EIrpStackType::I8;
                else if (IlOp == EIlOpcode::Ldelem_R4) ElemType = EIrpStackType::R4;
                else if (IlOp == EIlOpcode::Ldelem_R8) ElemType = EIrpStackType::R8;
                else if (IlOp == EIlOpcode::Ldelem_Ref) ElemType = EIrpStackType::Obj;
                else if (IlOp == EIlOpcode::Ldelema) ElemType = EIrpStackType::Ptr;

                if (IlOp == EIlOpcode::Ldelema)
                {
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdElemAddr, ElemType, { Reg, Array.RegIndex, Index.RegIndex });
                }
                else
                {
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdElem, ElemType, { Reg, Array.RegIndex, Index.RegIndex });
                }
                PushStack(EvalStack, Reg, ElemType);
            }
            else if (IlOp == EIlOpcode::Stelem_I4 || IlOp == EIlOpcode::Stelem_I8
                || IlOp == EIlOpcode::Stelem_R4 || IlOp == EIlOpcode::Stelem_R8
                || IlOp == EIlOpcode::Stelem_Ref || IlOp == EIlOpcode::Stelem)
            {
                FStackItem Val = PopStack(EvalStack);
                FStackItem Index = PopStack(EvalStack);
                FStackItem Array = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStElem, EIrpStackType::I4, { Array.RegIndex, Index.RegIndex, Val.RegIndex });
            }
            else if (IlOp == EIlOpcode::Ldlen)
            {
                FStackItem Array = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdLen, EIrpStackType::I4, { Reg, Array.RegIndex });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            /* ===== 类型操作 ===== */
            else if (IlOp == EIlOpcode::Isinst)
            {
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpIsInst, EIrpStackType::Obj, { Reg, Obj.RegIndex, TypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::Castclass)
            {
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCastClass, EIrpStackType::Obj, { Reg, Obj.RegIndex, TypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::Box)
            {
                FStackItem Val = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpBox, EIrpStackType::Obj, { Reg, Val.RegIndex, TypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Obj);
            }
            else if (IlOp == EIlOpcode::Unbox || IlOp == EIlOpcode::Unbox_Any)
            {
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpUnbox, EIrpStackType::I4, { Reg, Obj.RegIndex, TypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            else if (IlOp == EIlOpcode::Sizeof)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpSizeof, EIrpStackType::I4, { Reg, TypeIdx });
                PushStack(EvalStack, Reg, EIrpStackType::I4);
            }
            /* ===== 间接访问 ===== */
            else if (IlOp == EIlOpcode::Ldind_I1 || IlOp == EIlOpcode::Ldind_I4
                || IlOp == EIlOpcode::Ldind_I8 || IlOp == EIlOpcode::Ldind_R4
                || IlOp == EIlOpcode::Ldind_R8 || IlOp == EIlOpcode::Ldind_Ref
                || IlOp == EIlOpcode::Ldobj)
            {
                FStackItem Addr = PopStack(EvalStack);
                int32_t Reg = RegAlloc.Alloc();
                EIrpStackType LoadType = EIrpStackType::I4;
                if (IlOp == EIlOpcode::Ldind_I8) LoadType = EIrpStackType::I8;
                else if (IlOp == EIlOpcode::Ldind_R4) LoadType = EIrpStackType::R4;
                else if (IlOp == EIlOpcode::Ldind_R8) LoadType = EIrpStackType::R8;
                else if (IlOp == EIlOpcode::Ldind_Ref) LoadType = EIrpStackType::Obj;
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdInd, LoadType, { Reg, Addr.RegIndex });
                PushStack(EvalStack, Reg, LoadType);
            }
            else if (IlOp == EIlOpcode::Stind_I4 || IlOp == EIlOpcode::Stind_I8
                || IlOp == EIlOpcode::Stind_R4 || IlOp == EIlOpcode::Stind_R8
                || IlOp == EIlOpcode::Stind_Ref || IlOp == EIlOpcode::Stobj)
            {
                FStackItem Val = PopStack(EvalStack);
                FStackItem Addr = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpStInd, EIrpStackType::I4, { Addr.RegIndex, Val.RegIndex });
            }
            else if (IlOp == EIlOpcode::Cpobj)
            {
                FStackItem Src = PopStack(EvalStack);
                FStackItem Dst = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpCopyObj, EIrpStackType::I4, { Dst.RegIndex, Src.RegIndex });
            }
            /* ===== 异常处理 ===== */
            else if (IlOp == EIlOpcode::Throw)
            {
                FStackItem Ex = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpThrow, EIrpStackType::Obj, { Ex.RegIndex });
            }
            else if (IlOp == EIlOpcode::Rethrow)
            {
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpRethrow, EIrpStackType::I4, {});
            }
            else if (IlOp == EIlOpcode::Leave || IlOp == EIlOpcode::Leave_S)
            {
                int32_t TargetIrIdx = MapBranchTarget(IlInstr.BranchTarget, IlToIrIndex);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLeave, EIrpStackType::I4, { TargetIrIdx });
            }
            else if (IlOp == EIlOpcode::Endfinally)
            {
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpEndFinally, EIrpStackType::I4, {});
            }
            else if (IlOp == EIlOpcode::Endfilter)
            {
                // Endfilter：结束 filter 块，根据栈顶值决定是否进入 catch
                // IL 语义：弹出栈顶的 int32 值（非零表示匹配），生成 IrpEndFilter
                FStackItem Cond = PopStack(EvalStack);
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpEndFilter, EIrpStackType::I4, { Cond.RegIndex });
            }
            /* ===== 函数指针 ===== */
            else if (IlOp == EIlOpcode::Ldftn)
            {
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t MethodIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::MethodDef)
                {
                    MethodIdx = TokenResult.GetMethodIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    MethodIdx = TokenResult.GetMethodSpecIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && !TokenResult.bIsFieldRef)
                {
                    MethodIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    MethodIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdFtn, EIrpStackType::Ptr, { Reg, MethodIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            else if (IlOp == EIlOpcode::Ldvirtftn)
            {
                FStackItem Obj = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t MethodIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::MethodDef)
                {
                    MethodIdx = TokenResult.GetMethodIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MethodSpec)
                {
                    MethodIdx = TokenResult.GetMethodSpecIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::MemberRef && !TokenResult.bIsFieldRef)
                {
                    MethodIdx = TokenResult.GetMemberRefIndex();
                }
                else
                {
                    /* 回退：使用兼容版ResolveToken的索引 */
                    MethodIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdVirtFtn, EIrpStackType::Ptr, { Reg, Obj.RegIndex, MethodIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            /* ===== Initobj ===== */
            else if (IlOp == EIlOpcode::Initobj)
            {
                FStackItem Addr = PopStack(EvalStack);
                FTokenResolveResult TokenResult = ResolveTokenEx(IlInstr.TokenOperand, Context);
                int32_t TypeIdx = -1;
                if (TokenResult.Kind == ETokenResolveKind::TypeDef || TokenResult.Kind == ETokenResolveKind::CoreType)
                {
                    TypeIdx = TokenResult.GetTypeIndex();
                }
                else if (TokenResult.Kind == ETokenResolveKind::TypeSpec)
                {
                    TypeIdx = TokenResult.GetTypeSpecIndex();
                }
                else
                {
                    TypeIdx = ResolveToken(IlInstr.TokenOperand, Context);
                }
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpInitObj, EIrpStackType::I4, { Addr.RegIndex, TypeIdx });
            }
            /* ===== Dup/Pop ===== */
            else if (IlOp == EIlOpcode::Dup)
            {
                /* 复制栈顶值，使用相同的寄存器索引 */
                if (!EvalStack.empty())
                {
                    FStackItem Top = EvalStack.back();
                    PushStack(EvalStack, Top.RegIndex, Top.StackType);
                }
            }
            else if (IlOp == EIlOpcode::Pop)
            {
                /* 弹出栈顶值，不生成IR指令 */
                PopStack(EvalStack);
            }
            /* ===== Nop ===== */
            else if (IlOp == EIlOpcode::Nop)
            {
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNop, EIrpStackType::I4, {});
            }
            /* ===== Break ===== */
            else if (IlOp == EIlOpcode::Break)
            {
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNop, EIrpStackType::I4, {});
            }
            /* ===== Ret ===== */
            else if (IlOp == EIlOpcode::Ret)
            {
                /* 根据方法返回类型决定是否弹出返回值 */
                bool bHasReturn = MethodDef.ReturnTypeIndex >= 0;
                if (bHasReturn && !EvalStack.empty())
                {
                    FStackItem RetVal = PopStack(EvalStack);
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpRet, RetVal.StackType, { RetVal.RegIndex });
                }
                else
                {
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpRet, EIrpStackType::I4, {});
                }
            }
            /* ===== LdLocA/LdArgA（地址载入） ===== */
            else if (IlOp == EIlOpcode::LdLocA_S)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdLoc, EIrpStackType::Ptr, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            else if (IlOp == EIlOpcode::LdArgA_S)
            {
                int32_t VarIdx = IlInstr.IntOperand;
                int32_t Reg = RegAlloc.Alloc();
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdArg, EIrpStackType::Ptr, { Reg, VarIdx });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            /* ===== LdToken ===== */
            else if (IlOp == EIlOpcode::LdToken)
            {
                int32_t TokenIdx = ResolveToken(IlInstr.TokenOperand, Context);
                int32_t Reg = RegAlloc.Alloc();
                EmitIrConst(OutIrMethod.Instructions, EIrpOpcode::IrpLdcI4, EIrpStackType::Ptr,
                    static_cast<int64_t>(TokenIdx), { Reg });
                PushStack(EvalStack, Reg, EIrpStackType::Ptr);
            }
            /* ===== 前缀指令（忽略，不影响栈状态） ===== */
            else if (IlOp == EIlOpcode::Volatile || IlOp == EIlOpcode::Unaligned
                || IlOp == EIlOpcode::Tail || IlOp == EIlOpcode::Readonly
                || IlOp == EIlOpcode::Constrained || IlOp == EIlOpcode::Arglist
                || IlOp == EIlOpcode::Localloc)
            {
                /* 前缀指令不直接生成IR，它们修饰后续指令 */
                /* Arglist和Localloc简化处理 */
                if (IlOp == EIlOpcode::Arglist)
                {
                    int32_t Reg = RegAlloc.Alloc();
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpLdcI4, EIrpStackType::Ptr, { Reg });
                    PushStack(EvalStack, Reg, EIrpStackType::Ptr);
                }
                else if (IlOp == EIlOpcode::Localloc)
                {
                    FStackItem Size = PopStack(EvalStack);
                    int32_t Reg = RegAlloc.Alloc();
                    EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpConvPtr, EIrpStackType::Ptr, { Reg, Size.RegIndex });
                    PushStack(EvalStack, Reg, EIrpStackType::Ptr);
                }
                /* Volatile/Unaligned/Tail/Readonly/Constrained 不生成独立IR指令 */
            }
            else
            {
                /* 未识别的IL指令，生成Nop */
                EmitIr(OutIrMethod.Instructions, EIrpOpcode::IrpNop, EIrpStackType::I4, {});
            }
        }

        /* 更新寄存器数量 */
        OutIrMethod.RegCount = RegAlloc.NextReg;

        /* 转换异常处理子句 */
        ConvertExceptionHandlers(IlBody.ExHandlers, IlToIrIndex, OutIrMethod.ExHandlers);

        return true;
    }

    /**
     * 将IL操作码映射为IR操作码
     * 覆盖算术、位运算、比较等操作
     */
    EIrpOpcode FIlToIrConverter::MapIlToIrOpcode(EIlOpcode IlOp)
    {
        switch (IlOp)
        {
        /* 算术运算 */
        case EIlOpcode::Add:        return EIrpOpcode::IrpAdd;
        case EIlOpcode::Sub:        return EIrpOpcode::IrpSub;
        case EIlOpcode::Mul:        return EIrpOpcode::IrpMul;
        case EIlOpcode::Div:        return EIrpOpcode::IrpDiv;
        case EIlOpcode::Div_Un:     return EIrpOpcode::IrpDivUn;
        case EIlOpcode::Rem:        return EIrpOpcode::IrpRem;
        case EIlOpcode::Rem_Un:     return EIrpOpcode::IrpRemUn;
        case EIlOpcode::Add_Ovf:    return EIrpOpcode::IrpAddOvf;
        case EIlOpcode::Add_Ovf_Un: return EIrpOpcode::IrpAddOvf;
        case EIlOpcode::Sub_Ovf:    return EIrpOpcode::IrpSubOvf;
        case EIlOpcode::Sub_Ovf_Un: return EIrpOpcode::IrpSubOvf;
        case EIlOpcode::Mul_Ovf:    return EIrpOpcode::IrpMulOvf;
        case EIlOpcode::Mul_Ovf_Un: return EIrpOpcode::IrpMulOvf;

        /* 位运算 */
        case EIlOpcode::And:        return EIrpOpcode::IrpAnd;
        case EIlOpcode::Or:         return EIrpOpcode::IrpOr;
        case EIlOpcode::Xor:        return EIrpOpcode::IrpXor;
        case EIlOpcode::Shl:        return EIrpOpcode::IrpShl;
        case EIlOpcode::Shr:        return EIrpOpcode::IrpShr;
        case EIlOpcode::Shr_Un:     return EIrpOpcode::IrpShrUn;

        /* 比较运算 */
        case EIlOpcode::Ceq:        return EIrpOpcode::IrpEq;
        case EIlOpcode::Cgt:        return EIrpOpcode::IrpGt;
        case EIlOpcode::Cgt_Un:     return EIrpOpcode::IrpGtUn;
        case EIlOpcode::Clt:        return EIrpOpcode::IrpLt;
        case EIlOpcode::Clt_Un:     return EIrpOpcode::IrpLtUn;

        default:                    return EIrpOpcode::IrpNop;
        }
    }

    /**
     * 解析元数据token获取结构化解析结果
     * 增强版：返回FTokenResolveResult，包含类别和附加元数据
     * 替代原先使用负索引/高位标记的脆弱方案
     *
     * 支持的表：
     * 0x01 - TypeRef：通过AssemblyResolver解析为类型索引
     * 0x02 - TypeDef：直接映射为类型索引
     * 0x04 - FieldDef：直接映射为字段索引
     * 0x06 - MethodDef：直接映射为方法索引
     * 0x0A - MemberRef：解析签名确定是方法还是字段
     * 0x1B - TypeSpec：解析签名获取类型信息（支持TypeDef/TypeRef/TypeSpec标签）
     * 0x2C - MethodSpec：解析泛型实例化签名和原始方法引用
     * 0x70 - UserString：返回字符串索引
     */
    FTokenResolveResult FIlToIrConverter::ResolveTokenEx(uint32_t Token, FIrpCompileContext& Context)
    {
        FTokenResolveResult Result;

        /* 提取表编号和行索引 */
        uint8_t Table = static_cast<uint8_t>((Token >> 24) & 0xFF);
        uint32_t RowIndex = Token & 0x00FFFFFF;

        switch (Table)
        {
        case 0x02:  /* TypeDef表 */
        {
            /* 类型定义表：行索引减1作为类型索引 */
            int32_t TypeIdx = static_cast<int32_t>(RowIndex) - 1;
            if (TypeIdx >= 0 && TypeIdx < static_cast<int32_t>(Context.TypeDefs.size()))
            {
                Result.Kind = ETokenResolveKind::TypeDef;
                Result.Index = TypeIdx;
            }
            return Result;
        }

        case 0x01:  /* TypeRef表 */
        {
            /* 类型引用表：通过AssemblyResolver解析 */
            int32_t RefIdx = static_cast<int32_t>(RowIndex) - 1;
            if (Context.AssemblyResolverPtr && Context.MetadataParser)
            {
                FResolvedTypeInfo ResolvedInfo;
                if (Context.AssemblyResolverPtr->ResolveTypeRef(RefIdx,
                    *Context.MetadataParser, ResolvedInfo))
                {
                    /* 在当前编译上下文中查找同名类型 */
                    FString FullName = ResolvedInfo.Namespace.empty()
                        ? ResolvedInfo.TypeName
                        : ResolvedInfo.Namespace + "." + ResolvedInfo.TypeName;
                    for (int32_t i = 0; i < static_cast<int32_t>(Context.TypeDefs.size()); ++i)
                    {
                        /* 安全访问字符串表 */
                        if (Context.TypeDefs[i].NamespaceStringRef < 0
                            || Context.TypeDefs[i].NamespaceStringRef >= static_cast<int32_t>(Context.StringTable.size())
                            || Context.TypeDefs[i].NameStringRef < 0
                            || Context.TypeDefs[i].NameStringRef >= static_cast<int32_t>(Context.StringTable.size()))
                        {
                            continue;
                        }
                        FString TypeFullName = Context.StringTable[Context.TypeDefs[i].NamespaceStringRef]
                            + "." + Context.StringTable[Context.TypeDefs[i].NameStringRef];
                        if (TypeFullName == FullName)
                        {
                            Result.Kind = ETokenResolveKind::TypeDef;
                            Result.Index = i;
                            return Result;
                        }
                    }

                    /* 如果是核心类型，使用核心类型索引 */
                    int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                        ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                    if (CoreIdx >= 0)
                    {
                        Result.Kind = ETokenResolveKind::CoreType;
                        Result.Index = CoreIdx;
                        return Result;
                    }
                }
            }
            /* 回退：返回Invalid类别，让调用方明确知道解析失败 */
            /* 不再回退为MemberRef，避免类型引用被误判为成员引用 */
            Result.Kind = ETokenResolveKind::Invalid;
            Result.Index = RefIdx;
            return Result;
        }

        case 0x06:  /* MethodDef表 */
        {
            /* 方法定义表：行索引减1作为方法索引 */
            int32_t MethodIdx = static_cast<int32_t>(RowIndex) - 1;
            if (MethodIdx >= 0 && MethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
            {
                Result.Kind = ETokenResolveKind::MethodDef;
                Result.Index = MethodIdx;
            }
            return Result;
        }

        case 0x04:  /* FieldDef表 */
        {
            /* 字段定义表：行索引减1作为字段索引 */
            int32_t FieldIdx = static_cast<int32_t>(RowIndex) - 1;
            if (FieldIdx >= 0 && FieldIdx < static_cast<int32_t>(Context.FieldDefs.size()))
            {
                Result.Kind = ETokenResolveKind::FieldDef;
                Result.Index = FieldIdx;
            }
            return Result;
        }

        case 0x0A:  /* MemberRef表 */
        {
            /* 成员引用表：需要解析ClassToken和签名确定是方法还是字段 */
            int32_t MemberRefIdx = static_cast<int32_t>(RowIndex) - 1;
            if (Context.MetadataParser && Context.SignatureParserPtr)
            {
                const auto& MemberRefs = Context.MetadataParser->GetMemberRefs();
                if (MemberRefIdx >= 0 && MemberRefIdx < static_cast<int32_t>(MemberRefs.size()))
                {
                    const FMemberRefRow& MemberRef = MemberRefs[MemberRefIdx];

                    /* 解析签名判断是方法还是字段 */
                    TArray<uint8_t> SigBlob = Context.MetadataParser->GetBlob(MemberRef.SignatureIndex);
                    if (!SigBlob.empty())
                    {
                        uint8_t SigHeader = SigBlob[0];
                        if (SigHeader == SIGNATURE_FIELD)
                        {
                            /* 字段引用：解析字段签名获取类型信息 */
                            FFieldSignature FieldSig;
                            if (Context.SignatureParserPtr->ParseFieldSignature(SigBlob, FieldSig))
                            {
                                Result.Kind = ETokenResolveKind::MemberRef;
                                Result.Index = MemberRefIdx;
                                Result.bIsFieldRef = true;
                                return Result;
                            }
                        }
                        else
                        {
                            /* 方法引用：解析方法签名获取参数信息 */
                            FMethodSignature MethodSig;
                            if (Context.SignatureParserPtr->ParseMethodSignature(SigBlob, MethodSig))
                            {
                                Result.Kind = ETokenResolveKind::MemberRef;
                                Result.Index = MemberRefIdx;
                                Result.bIsFieldRef = false;
                                Result.bHasMethodSig = true;
                                Result.MethodParamCount = MethodSig.ParamCount;
                                Result.bMethodHasReturn = (MethodSig.ReturnType.ElementType != ELEMENT_TYPE_VOID);
                                Result.bMethodIsInstance = MethodSig.HasThis();
                                return Result;
                            }
                        }
                    }
                }
            }
            /* 回退：返回MemberRef类别 */
            Result.Kind = ETokenResolveKind::MemberRef;
            Result.Index = MemberRefIdx;
            return Result;
        }

        case 0x1B:  /* TypeSpec表 */
        {
            /* 类型规范表：解析签名获取复杂类型信息 */
            int32_t SpecIdx = static_cast<int32_t>(RowIndex) - 1;
            if (Context.MetadataParser && Context.SignatureParserPtr)
            {
                const auto& TypeSpecs = Context.MetadataParser->GetTypeSpecs();
                if (SpecIdx >= 0 && SpecIdx < static_cast<int32_t>(TypeSpecs.size()))
                {
                    TArray<uint8_t> SigBlob = Context.MetadataParser->GetBlob(TypeSpecs[SpecIdx].SignatureIndex);
                    if (!SigBlob.empty())
                    {
                        FSignatureType SpecType;
                        if (Context.SignatureParserPtr->ParseTypeSpec(SigBlob, SpecType))
                        {
                            /* 对于泛型实例化类型，尝试在编译上下文中查找基础类型 */
                            if (SpecType.IsGenericInstance())
                            {
                                int32_t RowIdx = SpecType.TypeDefOrRefIndex & 0x00FFFFFF;
                                int32_t Tag = (SpecType.TypeDefOrRefIndex >> 24) & 0xFF;

                                /* 根据Tag查找对应的类型 */
                                if (Tag == TYPEDEFORREF_TYPEDEF && RowIdx > 0)
                                {
                                    /* TypeDef标签：直接映射 */
                                    int32_t TypeIdx = RowIdx - 1;
                                    if (TypeIdx >= 0 && TypeIdx < static_cast<int32_t>(Context.TypeDefs.size()))
                                    {
                                        Result.Kind = ETokenResolveKind::TypeDef;
                                        Result.Index = TypeIdx;
                                        return Result;
                                    }
                                }
                                else if (Tag == TYPEDEFORREF_TYPEREF && RowIdx > 0)
                                {
                                    /* TypeRef标签：通过AssemblyResolver解析 */
                                    /* 与case 0x01保持一致：先查当前程序集TypeDefs，再查CoreType */
                                    if (Context.AssemblyResolverPtr && Context.MetadataParser)
                                    {
                                        FResolvedTypeInfo ResolvedInfo;
                                        if (Context.AssemblyResolverPtr->ResolveTypeRef(RowIdx - 1,
                                            *Context.MetadataParser, ResolvedInfo))
                                        {
                                            /* 先在当前编译上下文中查找同名类型 */
                                            FString FullName = ResolvedInfo.Namespace.empty()
                                                ? ResolvedInfo.TypeName
                                                : ResolvedInfo.Namespace + "." + ResolvedInfo.TypeName;
                                            bool bFoundInCurrentAssembly = false;
                                            for (int32_t i = 0; i < static_cast<int32_t>(Context.TypeDefs.size()); ++i)
                                            {
                                                /* 安全访问字符串表 */
                                                if (Context.TypeDefs[i].NamespaceStringRef < 0
                                                    || Context.TypeDefs[i].NamespaceStringRef >= static_cast<int32_t>(Context.StringTable.size())
                                                    || Context.TypeDefs[i].NameStringRef < 0
                                                    || Context.TypeDefs[i].NameStringRef >= static_cast<int32_t>(Context.StringTable.size()))
                                                {
                                                    continue;
                                                }
                                                FString TypeFullName = Context.StringTable[Context.TypeDefs[i].NamespaceStringRef]
                                                    + "." + Context.StringTable[Context.TypeDefs[i].NameStringRef];
                                                if (TypeFullName == FullName)
                                                {
                                                    Result.Kind = ETokenResolveKind::TypeDef;
                                                    Result.Index = i;
                                                    bFoundInCurrentAssembly = true;
                                                    return Result;
                                                }
                                            }

                                            /* 未在当前程序集找到，查找核心类型索引 */
                                            if (!bFoundInCurrentAssembly)
                                            {
                                                int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                                                    ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                                                if (CoreIdx >= 0)
                                                {
                                                    Result.Kind = ETokenResolveKind::CoreType;
                                                    Result.Index = CoreIdx;
                                                    return Result;
                                                }
                                            }
                                        }
                                    }
                                }
                                else if (Tag == TYPEDEFORREF_TYPESPEC && RowIdx > 0)
                                {
                                    /* TypeSpec标签：递归解析嵌套的TypeSpec */
                                    /* TypeSpec索引指向另一个TypeSpec行，需要递归解析 */
                                    /* 简化处理：返回TypeSpec类别，运行时处理 */
                                    Result.Kind = ETokenResolveKind::TypeSpec;
                                    Result.Index = SpecIdx;
                                    return Result;
                                }
                            }
                            else if (SpecType.IsArray() || SpecType.IsPointer() || SpecType.IsByRef())
                            {
                                /* 数组/指针/引用类型：返回TypeSpec类别 */
                                Result.Kind = ETokenResolveKind::TypeSpec;
                                Result.Index = SpecIdx;
                                return Result;
                            }
                        }
                    }
                }
            }
            /* 回退：返回TypeSpec类别 */
            Result.Kind = ETokenResolveKind::TypeSpec;
            Result.Index = SpecIdx;
            return Result;
        }

        case 0x2C:  /* MethodSpec表 */
        {
            /* 方法规范表：泛型方法实例化 */
            int32_t SpecIdx = static_cast<int32_t>(RowIndex) - 1;
            if (Context.MetadataParser && Context.SignatureParserPtr)
            {
                const auto& MethodSpecs = Context.MetadataParser->GetMethodSpecs();
                if (SpecIdx >= 0 && SpecIdx < static_cast<int32_t>(MethodSpecs.size()))
                {
                    const FMethodSpecRow& MethodSpec = MethodSpecs[SpecIdx];

                    /* 解析MethodDefOrRef编码索引获取原始方法引用 */
                    /* MethodSpec.MethodIndex是MethodDefOrRef编码索引 */
                    /* 编码格式：低1位为标签（0=MethodDef, 1=MemberRef），其余为行索引 */
                    int32_t MethodEncoded = MethodSpec.MethodIndex;
                    int32_t MethodTag = MethodEncoded & 0x01;
                    int32_t MethodRow = MethodEncoded >> 1;

                    /* 解析泛型实例化签名 */
                    TArray<uint8_t> SigBlob = Context.MetadataParser->GetBlob(MethodSpec.InstantiationIndex);
                    if (!SigBlob.empty())
                    {
                        FMethodSignature InstSig;
                        if (Context.SignatureParserPtr->ParseMethodSpec(SigBlob, InstSig))
                        {
                            Result.Kind = ETokenResolveKind::MethodSpec;
                            Result.Index = SpecIdx;
                            /* 记录泛型实例化信息 */
                            Result.bHasMethodSig = true;
                            Result.GenericArgCount = InstSig.GenericParamCount;

                            /* 解析每个泛型类型实参为类型索引，存入GenericArgTypeIndices */
                            /* InstSig.ParamTypes在ParseMethodSpec中存储的是泛型实参类型 */
                            for (int32_t i = 0; i < InstSig.GenericParamCount; ++i)
                            {
                                int32_t TypeIdx = ResolveSignatureTypeToTypeIndex(
                                    InstSig.ParamTypes[i], Context);
                                Result.GenericArgTypeIndices.push_back(TypeIdx);
                            }

                            /* 根据MethodDefOrRef标签解析原始方法引用 */
                            if (MethodTag == 0 && MethodRow > 0)
                            {
                                /* MethodDef标签：映射到编译上下文的方法索引 */
                                int32_t OrigMethodIdx = MethodRow - 1;
                                if (OrigMethodIdx >= 0 && OrigMethodIdx < static_cast<int32_t>(Context.MethodDefs.size()))
                                {
                                    Result.OriginalMethodIndex = OrigMethodIdx;
                                    Result.bOriginalIsMemberRef = false;
                                    /* 从MethodDef获取方法签名信息 */
                                    const FIrpMethodDefinition& OrigMethod = Context.MethodDefs[OrigMethodIdx];
                                    Result.MethodParamCount = OrigMethod.ParamCount;
                                    Result.bMethodIsInstance = !OrigMethod.bIsStatic;
                                    Result.bMethodHasReturn = (OrigMethod.ReturnTypeIndex >= 0);
                                }
                            }
                            else if (MethodTag == 1 && MethodRow > 0)
                            {
                                /* MemberRef标签：解析MemberRef签名获取原始方法信息 */
                                Result.bOriginalIsMemberRef = true;
                                const auto& MemberRefs = Context.MetadataParser->GetMemberRefs();
                                int32_t MemberRefIdx = MethodRow - 1;
                                /* 存储MemberRef索引到OriginalMethodIndex，运行时通过bOriginalIsMemberRef区分 */
                                Result.OriginalMethodIndex = MemberRefIdx;
                                if (MemberRefIdx >= 0 && MemberRefIdx < static_cast<int32_t>(MemberRefs.size()))
                                {
                                    const FMemberRefRow& MemberRef = MemberRefs[MemberRefIdx];
                                    TArray<uint8_t> MemberSigBlob = Context.MetadataParser->GetBlob(MemberRef.SignatureIndex);
                                    if (!MemberSigBlob.empty())
                                    {
                                        FMethodSignature MemberMethodSig;
                                        if (Context.SignatureParserPtr->ParseMethodSignature(MemberSigBlob, MemberMethodSig))
                                        {
                                            Result.MethodParamCount = MemberMethodSig.ParamCount;
                                            Result.bMethodHasReturn = (MemberMethodSig.ReturnType.ElementType != ELEMENT_TYPE_VOID);
                                            Result.bMethodIsInstance = MemberMethodSig.HasThis();
                                        }
                                    }
                                }
                            }
                            return Result;
                        }
                    }
                }
            }
            /* 回退：返回MethodSpec类别 */
            Result.Kind = ETokenResolveKind::MethodSpec;
            Result.Index = SpecIdx;
            return Result;
        }

        case 0x70:  /* UserString表 */
        {
            /* 字符串token：返回行索引作为字符串表索引 */
            Result.Kind = ETokenResolveKind::UserString;
            Result.Index = static_cast<int32_t>(RowIndex);
            return Result;
        }

        default:
        {
            /* 其他表：返回Invalid类别，索引为行索引减1 */
            Result.Kind = ETokenResolveKind::Invalid;
            Result.Index = static_cast<int32_t>(RowIndex) - 1;
            return Result;
        }
        }
    }

    /**
     * 解析元数据token获取类型/方法索引（兼容版）
     * 内部调用ResolveTokenEx，将结果转换为int32_t索引
     * 保持与现有调用点的兼容性
     */
    int32_t FIlToIrConverter::ResolveToken(uint32_t Token, FIrpCompileContext& Context)
    {
        FTokenResolveResult Result = ResolveTokenEx(Token, Context);

        /* 根据类别返回对应的索引 */
        switch (Result.Kind)
        {
        case ETokenResolveKind::TypeDef:
        case ETokenResolveKind::CoreType:
            return Result.GetTypeIndex();

        case ETokenResolveKind::MethodDef:
            return Result.GetMethodIndex();

        case ETokenResolveKind::FieldDef:
            return Result.GetFieldIndex();

        case ETokenResolveKind::UserString:
            return Result.GetStringIndex();

        case ETokenResolveKind::MemberRef:
        case ETokenResolveKind::TypeSpec:
        case ETokenResolveKind::MethodSpec:
            /* 这些类别返回原始索引，调用方需根据上下文处理 */
            return Result.Index;

        default:
            return Result.Index;
        }
    }

    /**
     * 将签名类型解析为编译上下文中的类型索引
     * 处理CLASS/VALUETYPE（TypeDef/TypeRef标签）、基本类型、泛型实例化等
     * 无法解析的类型返回-1，由运行时处理
     */
    int32_t FIlToIrConverter::ResolveSignatureTypeToTypeIndex(const FSignatureType& SigType,
        FIrpCompileContext& Context)
    {
        /* 处理CLASS和VALUETYPE：通过TypeDefOrRefIndex解析 */
        if (SigType.ElementType == ELEMENT_TYPE_CLASS
            || SigType.ElementType == ELEMENT_TYPE_VALUETYPE)
        {
            /* TypeDefOrRefIndex编码格式：(Tag << 24) | RowIndex */
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;

            if (Tag == TYPEDEFORREF_TYPEDEF && RowIndex > 0)
            {
                /* TypeDef标签：直接映射为类型索引 */
                int32_t TypeIdx = RowIndex - 1;
                if (TypeIdx >= 0 && TypeIdx < static_cast<int32_t>(Context.TypeDefs.size()))
                {
                    return TypeIdx;
                }
            }
            else if (Tag == TYPEDEFORREF_TYPEREF && RowIndex > 0)
            {
                /* TypeRef标签：通过AssemblyResolver解析 */
                if (Context.AssemblyResolverPtr && Context.MetadataParser)
                {
                    FResolvedTypeInfo ResolvedInfo;
                    if (Context.AssemblyResolverPtr->ResolveTypeRef(RowIndex - 1,
                        *Context.MetadataParser, ResolvedInfo))
                    {
                        /* 先在当前编译上下文中查找同名类型 */
                        FString FullName = ResolvedInfo.Namespace.empty()
                            ? ResolvedInfo.TypeName
                            : ResolvedInfo.Namespace + "." + ResolvedInfo.TypeName;
                        for (int32_t i = 0; i < static_cast<int32_t>(Context.TypeDefs.size()); ++i)
                        {
                            /* 安全访问字符串表 */
                            if (Context.TypeDefs[i].NamespaceStringRef < 0
                                || Context.TypeDefs[i].NamespaceStringRef >= static_cast<int32_t>(Context.StringTable.size())
                                || Context.TypeDefs[i].NameStringRef < 0
                                || Context.TypeDefs[i].NameStringRef >= static_cast<int32_t>(Context.StringTable.size()))
                            {
                                continue;
                            }
                            FString TypeFullName = Context.StringTable[Context.TypeDefs[i].NamespaceStringRef]
                                + "." + Context.StringTable[Context.TypeDefs[i].NameStringRef];
                            if (TypeFullName == FullName)
                            {
                                return i;
                            }
                        }

                        /* 未在当前程序集找到，查找核心类型索引 */
                        int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                            ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                        if (CoreIdx >= 0)
                        {
                            return CoreIdx;
                        }
                    }
                }
            }
            /* TypeSpec标签或其他情况：返回-1，运行时处理 */
            return -1;
        }

        /* 处理GENERICINST：解析泛型实例化的基础类型 */
        if (SigType.ElementType == ELEMENT_TYPE_GENERICINST)
        {
            /* 泛型实例化的TypeDefOrRefIndex指向基础类型 */
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;

            if (Tag == TYPEDEFORREF_TYPEDEF && RowIndex > 0)
            {
                int32_t TypeIdx = RowIndex - 1;
                if (TypeIdx >= 0 && TypeIdx < static_cast<int32_t>(Context.TypeDefs.size()))
                {
                    return TypeIdx;
                }
            }
            else if (Tag == TYPEDEFORREF_TYPEREF && RowIndex > 0)
            {
                /* TypeRef标签：通过AssemblyResolver解析 */
                if (Context.AssemblyResolverPtr && Context.MetadataParser)
                {
                    FResolvedTypeInfo ResolvedInfo;
                    if (Context.AssemblyResolverPtr->ResolveTypeRef(RowIndex - 1,
                        *Context.MetadataParser, ResolvedInfo))
                    {
                        FString FullName = ResolvedInfo.Namespace.empty()
                            ? ResolvedInfo.TypeName
                            : ResolvedInfo.Namespace + "." + ResolvedInfo.TypeName;
                        for (int32_t i = 0; i < static_cast<int32_t>(Context.TypeDefs.size()); ++i)
                        {
                            if (Context.TypeDefs[i].NamespaceStringRef < 0
                                || Context.TypeDefs[i].NamespaceStringRef >= static_cast<int32_t>(Context.StringTable.size())
                                || Context.TypeDefs[i].NameStringRef < 0
                                || Context.TypeDefs[i].NameStringRef >= static_cast<int32_t>(Context.StringTable.size()))
                            {
                                continue;
                            }
                            FString TypeFullName = Context.StringTable[Context.TypeDefs[i].NamespaceStringRef]
                                + "." + Context.StringTable[Context.TypeDefs[i].NameStringRef];
                            if (TypeFullName == FullName)
                            {
                                return i;
                            }
                        }

                        int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                            ResolvedInfo.TypeName, ResolvedInfo.Namespace);
                        if (CoreIdx >= 0)
                        {
                            return CoreIdx;
                        }
                    }
                }
            }
            return -1;
        }

        /* 处理基本类型：通过AssemblyResolver的核心类型映射解析 */
        if (Context.AssemblyResolverPtr)
        {
            const char* TypeName = nullptr;
            const char* TypeNamespace = "System";

            switch (SigType.ElementType)
            {
            case ELEMENT_TYPE_BOOLEAN:
                TypeName = "Boolean";
                break;
            case ELEMENT_TYPE_CHAR:
                TypeName = "Char";
                break;
            case ELEMENT_TYPE_I1:
                TypeName = "SByte";
                break;
            case ELEMENT_TYPE_U1:
                TypeName = "Byte";
                break;
            case ELEMENT_TYPE_I2:
                TypeName = "Int16";
                break;
            case ELEMENT_TYPE_U2:
                TypeName = "UInt16";
                break;
            case ELEMENT_TYPE_I4:
                TypeName = "Int32";
                break;
            case ELEMENT_TYPE_U4:
                TypeName = "UInt32";
                break;
            case ELEMENT_TYPE_I8:
                TypeName = "Int64";
                break;
            case ELEMENT_TYPE_U8:
                TypeName = "UInt64";
                break;
            case ELEMENT_TYPE_R4:
                TypeName = "Single";
                break;
            case ELEMENT_TYPE_R8:
                TypeName = "Double";
                break;
            case ELEMENT_TYPE_STRING:
                TypeName = "String";
                break;
            case ELEMENT_TYPE_OBJECT:
                TypeName = "Object";
                break;
            case ELEMENT_TYPE_I:
                TypeName = "IntPtr";
                break;
            case ELEMENT_TYPE_U:
                TypeName = "UIntPtr";
                break;
            case ELEMENT_TYPE_TYPEDBYREF:
                TypeName = "TypedReference";
                break;
            default:
                break;
            }

            if (TypeName)
            {
                int32_t CoreIdx = Context.AssemblyResolverPtr->GetCoreTypeIndex(
                    TypeName, TypeNamespace);
                if (CoreIdx >= 0)
                {
                    return CoreIdx;
                }
            }
        }

        /* VAR/MVAR/数组/指针/引用等复杂类型：返回-1，运行时处理 */
        return -1;
    }

    /**
     * 将IL分支偏移映射为IR指令索引
     * 使用IlToIrIndex映射表查找对应的IR指令索引
     */
    int32_t FIlToIrConverter::MapBranchTarget(int32_t IlOffset, const TMap<int32_t, int32_t>& IlToIrIndex)
    {
        auto It = IlToIrIndex.find(IlOffset);
        if (It != IlToIrIndex.end())
        {
            return It->second;
        }
        /* 前向跳转目标未找到映射，使用线性搜索查找最近的IL偏移 */
        int32_t BestIrIndex = 0;
        int32_t BestDist = INT32_MAX;
        for (const auto& Pair : IlToIrIndex)
        {
            int32_t Dist = std::abs(Pair.first - IlOffset);
            if (Dist < BestDist)
            {
                BestDist = Dist;
                BestIrIndex = Pair.second;
            }
        }
        return BestIrIndex;
    }

    /**
     * 弹出评估栈顶项
     * 如果栈为空，返回一个默认的FStackItem
     */
    FIlToIrConverter::FStackItem FIlToIrConverter::PopStack(TArray<FStackItem>& Stack)
    {
        if (Stack.empty())
        {
            /* 栈为空时返回默认项，避免崩溃 */
            FStackItem DefaultItem;
            DefaultItem.RegIndex = -1;
            DefaultItem.StackType = EIrpStackType::I4;
            return DefaultItem;
        }
        FStackItem Top = Stack.back();
        Stack.pop_back();
        return Top;
    }

    /**
     * 压入评估栈
     * 将虚拟寄存器索引和栈类型组合为FStackItem压入栈
     */
    void FIlToIrConverter::PushStack(TArray<FStackItem>& Stack, int32_t RegIndex, EIrpStackType Type)
    {
        FStackItem Item;
        Item.RegIndex = RegIndex;
        Item.StackType = Type;
        Stack.push_back(Item);
    }

    /**
     * 生成IR指令
     * 创建FIrpInstruction并添加到指令列表
     */
    int32_t FIlToIrConverter::EmitIr(TArray<FIrpInstruction>& OutInstructions,
        EIrpOpcode Op, EIrpStackType ResultType,
        const TArray<int32_t>& Operands)
    {
        FIrpInstruction Instr;
        Instr.Opcode = Op;
        Instr.ResultType = ResultType;
        /* 操作数总数（支持超过4个，溢出部分存入ExtraOperands） */
        int32_t TotalOps = static_cast<int32_t>(Operands.size());
        Instr.OperandCount = static_cast<uint16_t>(TotalOps);
        Instr.IntConstant = 0;
        Instr.FloatConstant = 0.0;

        /* 前4个操作数存入固定数组Operands[4] */
        int32_t FixedCount = TotalOps > 4 ? 4 : TotalOps;
        for (int32_t i = 0; i < FixedCount; ++i)
        {
            Instr.Operands[i] = Operands[i];
        }
        /* 未使用的操作数槽位清零 */
        for (int32_t i = FixedCount; i < 4; ++i)
        {
            Instr.Operands[i] = 0;
        }
        /* 超过4个的操作数存入ExtraOperands */
        for (int32_t i = 4; i < TotalOps; ++i)
        {
            Instr.ExtraOperands.push_back(Operands[i]);
        }

        int32_t Index = static_cast<int32_t>(OutInstructions.size());
        OutInstructions.push_back(Instr);
        return Index;
    }

    /**
     * 生成带整数常量的IR指令
     * 用于LdcI4/LdcI8/LdStr等需要携带常量值的指令
     */
    int32_t FIlToIrConverter::EmitIrConst(TArray<FIrpInstruction>& OutInstructions,
        EIrpOpcode Op, EIrpStackType ResultType,
        int64_t IntConst, const TArray<int32_t>& Operands)
    {
        FIrpInstruction Instr;
        Instr.Opcode = Op;
        Instr.ResultType = ResultType;
        /* 操作数总数（支持超过4个，溢出部分存入ExtraOperands） */
        int32_t TotalOps = static_cast<int32_t>(Operands.size());
        Instr.OperandCount = static_cast<uint16_t>(TotalOps);
        Instr.IntConstant = IntConst;
        Instr.FloatConstant = 0.0;

        /* 前4个操作数存入固定数组Operands[4] */
        int32_t FixedCount = TotalOps > 4 ? 4 : TotalOps;
        for (int32_t i = 0; i < FixedCount; ++i)
        {
            Instr.Operands[i] = Operands[i];
        }
        for (int32_t i = FixedCount; i < 4; ++i)
        {
            Instr.Operands[i] = 0;
        }
        /* 超过4个的操作数存入ExtraOperands */
        for (int32_t i = 4; i < TotalOps; ++i)
        {
            Instr.ExtraOperands.push_back(Operands[i]);
        }

        int32_t Index = static_cast<int32_t>(OutInstructions.size());
        OutInstructions.push_back(Instr);
        return Index;
    }

    /**
     * 生成带浮点常量的IR指令
     * 用于LdcR4/LdcR8等需要携带浮点常量值的指令
     */
    int32_t FIlToIrConverter::EmitIrFloat(TArray<FIrpInstruction>& OutInstructions,
        EIrpOpcode Op, EIrpStackType ResultType,
        double FloatConst, const TArray<int32_t>& Operands)
    {
        FIrpInstruction Instr;
        Instr.Opcode = Op;
        Instr.ResultType = ResultType;
        /* 操作数总数（支持超过4个，溢出部分存入ExtraOperands） */
        int32_t TotalOps = static_cast<int32_t>(Operands.size());
        Instr.OperandCount = static_cast<uint16_t>(TotalOps);
        Instr.IntConstant = 0;
        Instr.FloatConstant = FloatConst;

        /* 前4个操作数存入固定数组Operands[4] */
        int32_t FixedCount = TotalOps > 4 ? 4 : TotalOps;
        for (int32_t i = 0; i < FixedCount; ++i)
        {
            Instr.Operands[i] = Operands[i];
        }
        for (int32_t i = FixedCount; i < 4; ++i)
        {
            Instr.Operands[i] = 0;
        }
        /* 超过4个的操作数存入ExtraOperands */
        for (int32_t i = 4; i < TotalOps; ++i)
        {
            Instr.ExtraOperands.push_back(Operands[i]);
        }

        int32_t Index = static_cast<int32_t>(OutInstructions.size());
        OutInstructions.push_back(Instr);
        return Index;
    }

    /**
     * 转换IL异常处理子句为IR异常处理器
     * 将IL偏移映射为IR指令索引
     */
    void FIlToIrConverter::ConvertExceptionHandlers(const TArray<FIlExceptionHandler>& IlHandlers,
        const TMap<int32_t, int32_t>& IlToIrIndex,
        TArray<FIrpExHandler>& OutExHandlers)
    {
        for (const FIlExceptionHandler& IlHandler : IlHandlers)
        {
            FIrpExHandler IrHandler;

            /* 映射try块范围 */
            auto TryStartIt = IlToIrIndex.find(IlHandler.TryOffset);
            IrHandler.TryStart = (TryStartIt != IlToIrIndex.end()) ? TryStartIt->second : 0;

            /* try块结束偏移 = try起始偏移 + try长度 */
            int32_t TryEndIlOffset = IlHandler.TryOffset + IlHandler.TryLength;
            auto TryEndIt = IlToIrIndex.find(TryEndIlOffset);
            IrHandler.TryEnd = (TryEndIt != IlToIrIndex.end()) ? TryEndIt->second : IrHandler.TryStart;

            /* 映射handler范围 */
            auto HandlerStartIt = IlToIrIndex.find(IlHandler.HandlerOffset);
            IrHandler.HandlerStart = (HandlerStartIt != IlToIrIndex.end()) ? HandlerStartIt->second : 0;

            /* handler结束偏移 = handler起始偏移 + handler长度 */
            int32_t HandlerEndIlOffset = IlHandler.HandlerOffset + IlHandler.HandlerLength;
            auto HandlerEndIt = IlToIrIndex.find(HandlerEndIlOffset);
            IrHandler.HandlerEnd = (HandlerEndIt != IlToIrIndex.end()) ? HandlerEndIt->second : IrHandler.HandlerStart;

            /* 映射filter起始偏移 */
            if (IlHandler.HandlerKind == 1 && IlHandler.FilterOffset >= 0)  /* Filter类型 */
            {
                auto FilterIt = IlToIrIndex.find(IlHandler.FilterOffset);
                IrHandler.FilterStart = (FilterIt != IlToIrIndex.end()) ? FilterIt->second : -1;
            }
            else
            {
                IrHandler.FilterStart = -1;
            }

            /* 解析catch类型token为类型索引 */
            if (IlHandler.CatchTypeToken != 0)
            {
                /* 从token中提取类型索引 */
                uint8_t Table = static_cast<uint8_t>((IlHandler.CatchTypeToken >> 24) & 0xFF);
                uint32_t RowIndex = IlHandler.CatchTypeToken & 0x00FFFFFF;
                if (Table == 0x01 || Table == 0x02)  /* TypeRef或TypeDef */
                {
                    IrHandler.CatchTypeIndex = static_cast<int32_t>(RowIndex) - 1;
                }
                else
                {
                    IrHandler.CatchTypeIndex = static_cast<int32_t>(RowIndex) - 1;
                }
            }
            else
            {
                IrHandler.CatchTypeIndex = -1;  /* catch all */
            }

            /* 复制处理器类型 */
            IrHandler.HandlerKind = IlHandler.HandlerKind;

            OutExHandlers.push_back(IrHandler);
        }
    }

} // namespace ir2cpp
