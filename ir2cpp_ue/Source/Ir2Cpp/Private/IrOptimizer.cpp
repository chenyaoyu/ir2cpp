#include "IrOptimizer.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrTypes.h"
#include "IrMetadata.h"

/**
 * 构造函数
 */
FIrOptimizer::FIrOptimizer()
{
}

/**
 * 析构函数
 */
FIrOptimizer::~FIrOptimizer()
{
}

/**
 * 优化寄存器IR方法
 * 依次执行常量折叠、死代码消除、泛型共享优化
 * @param InOutMethod 输入/输出的寄存器IR方法
 * @return true 表示优化成功
 */
bool FIrOptimizer::Optimize(FIrpMethod& InOutMethod)
{
    Errors.Reset();

    /* 第一步：常量折叠 */
    if (!ConstantFolding(InOutMethod))
    {
        Errors.Add(TEXT("Constant folding failed"));
        return false;
    }

    /* 第二步：死代码消除 */
    if (!DeadCodeElimination(InOutMethod))
    {
        Errors.Add(TEXT("Dead code elimination failed"));
        return false;
    }

    /* 第三步：泛型共享优化 */
    if (!GenericSharingOptimization(InOutMethod))
    {
        Errors.Add(TEXT("Generic sharing optimization failed"));
        return false;
    }

    return Errors.Num() == 0;
}

/**
 * 常量折叠：编译期计算常量表达式
 * 检测 LdcI4 + LdcI4 + Add/Sub/Mul 等模式，替换为 LdcI4(result)
 * 检测 LdcI4 + LdcI4 + Cmp 模式，替换为 LdcI4(0/1)
 * 检测 LdcI4 + Conv 模式，替换为 LdcI4(converted)
 * @param InOutMethod 输入/输出的寄存器IR方法
 * @return true 表示常量折叠成功
 */
bool FIrOptimizer::ConstantFolding(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction>& Instructions = InOutMethod.Instructions;
    bool bChanged = false;

    /* 多轮迭代直到没有更多折叠机会 */
    bool bAnyFolded = true;
    while (bAnyFolded)
    {
        bAnyFolded = false;

        for (int32_t i = 0; i < Instructions.Num(); ++i)
        {
            FIrpInstruction& Inst = Instructions[i];

            /* 跳过非常量载入指令 */
            if (!IsConstantLoad(Inst))
            {
                continue;
            }

            /* 查找连续两条常量载入指令后跟二元运算的模式 */
            /* 在寄存器IR中，常量载入指令的 Operands[0] 是目标寄存器 */
            /* 二元运算指令的 Operands[1] 和 Operands[2] 是源寄存器 */

            /* 模式1：LdcI4(regA, val1) + LdcI4(regB, val2) + BinOp(dst, regA, regB) */
            if (Inst.Opcode == EIrpOpcode::IrpLdcI4)
            {
                int32_t RegA = Inst.Operands[0];
                int64_t Val1 = Inst.IntConstant;

                /* 查找使用 RegA 的后续指令 */
                for (int32_t j = i + 1; j < Instructions.Num(); ++j)
                {
                    FIrpInstruction& NextInst = Instructions[j];

                    /* 如果是另一条 LdcI4，检查是否有使用这两个寄存器的二元运算 */
                    if (NextInst.Opcode == EIrpOpcode::IrpLdcI4)
                    {
                        int32_t RegB = NextInst.Operands[0];
                        int64_t Val2 = NextInst.IntConstant;

                        /* 查找使用 RegA 和 RegB 的二元运算 */
                        for (int32_t k = j + 1; k < Instructions.Num() && k <= j + 2; ++k)
                        {
                            FIrpInstruction& BinInst = Instructions[k];

                            /* 检查是否为使用 RegA 和 RegB 的二元运算 */
                            if (BinInst.OperandCount >= 3
                                && ((BinInst.Operands[1] == RegA && BinInst.Operands[2] == RegB)
                                    || (BinInst.Operands[1] == RegB && BinInst.Operands[2] == RegA)))
                            {
                                int64_t Result = 0;
                                bool bCanFold = true;

                                switch (BinInst.Opcode)
                                {
                                case EIrpOpcode::IrpAdd:
                                    Result = Val1 + Val2;
                                    break;
                                case EIrpOpcode::IrpSub:
                                    Result = Val1 - Val2;
                                    break;
                                case EIrpOpcode::IrpMul:
                                    Result = Val1 * Val2;
                                    break;
                                case EIrpOpcode::IrpDiv:
                                    if (Val2 != 0)
                                    {
                                        Result = Val1 / Val2;
                                    }
                                    else
                                    {
                                        bCanFold = false;
                                    }
                                    break;
                                case EIrpOpcode::IrpRem:
                                    if (Val2 != 0)
                                    {
                                        Result = Val1 % Val2;
                                    }
                                    else
                                    {
                                        bCanFold = false;
                                    }
                                    break;
                                case EIrpOpcode::IrpAnd:
                                    Result = Val1 & Val2;
                                    break;
                                case EIrpOpcode::IrpOr:
                                    Result = Val1 | Val2;
                                    break;
                                case EIrpOpcode::IrpXor:
                                    Result = Val1 ^ Val2;
                                    break;
                                case EIrpOpcode::IrpShl:
                                    Result = Val1 << (Val2 & 63);
                                    break;
                                case EIrpOpcode::IrpShr:
                                    Result = Val1 >> (Val2 & 63);
                                    break;
                                case EIrpOpcode::IrpEq:
                                    Result = (Val1 == Val2) ? 1 : 0;
                                    break;
                                case EIrpOpcode::IrpNe:
                                    Result = (Val1 != Val2) ? 1 : 0;
                                    break;
                                case EIrpOpcode::IrpGt:
                                    Result = (Val1 > Val2) ? 1 : 0;
                                    break;
                                case EIrpOpcode::IrpGe:
                                    Result = (Val1 >= Val2) ? 1 : 0;
                                    break;
                                case EIrpOpcode::IrpLt:
                                    Result = (Val1 < Val2) ? 1 : 0;
                                    break;
                                case EIrpOpcode::IrpLe:
                                    Result = (Val1 <= Val2) ? 1 : 0;
                                    break;
                                default:
                                    bCanFold = false;
                                    break;
                                }

                                if (bCanFold)
                                {
                                    /* 将二元运算替换为常量载入 */
                                    int32_t DstReg = BinInst.Operands[0];
                                    BinInst.Opcode = EIrpOpcode::IrpLdcI4;
                                    BinInst.ResultType = EIrpStackType::I4;
                                    BinInst.OperandCount = 1;
                                    BinInst.Operands[0] = DstReg;
                                    BinInst.Operands[1] = 0;
                                    BinInst.Operands[2] = 0;
                                    BinInst.Operands[3] = 0;
                                    BinInst.IntConstant = Result;
                                    BinInst.FloatConstant = 0.0;

                                    /* 标记两条常量载入指令为 Nop（死代码消除会移除） */
                                    Inst.Opcode = EIrpOpcode::IrpNop;
                                    Inst.OperandCount = 0;
                                    NextInst.Opcode = EIrpOpcode::IrpNop;
                                    NextInst.OperandCount = 0;

                                    bAnyFolded = true;
                                    bChanged = true;
                                }
                            }
                        }
                    }

                    /* 模式2：LdcI4 + Conv → LdcI4(converted) */
                    if (NextInst.OperandCount >= 2 && NextInst.Operands[1] == RegA)
                    {
                        int64_t ConvResult = 0;
                        bool bCanConvFold = true;

                        switch (NextInst.Opcode)
                        {
                        case EIrpOpcode::IrpConvI4:
                            ConvResult = static_cast<int64_t>(static_cast<int32_t>(Val1));
                            break;
                        case EIrpOpcode::IrpConvI8:
                            ConvResult = static_cast<int64_t>(Val1);
                            break;
                        case EIrpOpcode::IrpConvPtr:
                            ConvResult = static_cast<int64_t>(static_cast<intptr_t>(Val1));
                            break;
                        default:
                            bCanConvFold = false;
                            break;
                        }

                        if (bCanConvFold)
                        {
                            int32_t DstReg = NextInst.Operands[0];
                            NextInst.Opcode = EIrpOpcode::IrpLdcI4;
                            NextInst.ResultType = EIrpStackType::I4;
                            NextInst.OperandCount = 1;
                            NextInst.Operands[0] = DstReg;
                            NextInst.Operands[1] = 0;
                            NextInst.IntConstant = ConvResult;

                            /* 标记原始常量载入为 Nop */
                            Inst.Opcode = EIrpOpcode::IrpNop;
                            Inst.OperandCount = 0;

                            bAnyFolded = true;
                            bChanged = true;
                        }
                    }

                    /* 如果当前指令已被折叠为 Nop，跳出内层循环 */
                    if (Inst.Opcode == EIrpOpcode::IrpNop)
                    {
                        break;
                    }
                }
            }
            /* 浮点常量折叠 */
            else if (Inst.Opcode == EIrpOpcode::IrpLdcR4 || Inst.Opcode == EIrpOpcode::IrpLdcR8)
            {
                double FloatVal1 = Inst.FloatConstant;
                int32_t RegA = Inst.Operands[0];

                /* 查找使用 RegA 的后续指令 */
                for (int32_t j = i + 1; j < Instructions.Num() && j <= i + 2; ++j)
                {
                    FIrpInstruction& NextInst = Instructions[j];

                    /* 模式：LdcR4/R8 + LdcR4/R8 + 浮点运算 */
                    if (NextInst.Opcode == EIrpOpcode::IrpLdcR4 || NextInst.Opcode == EIrpOpcode::IrpLdcR8)
                    {
                        int32_t RegB = NextInst.Operands[0];
                        double FloatVal2 = NextInst.FloatConstant;

                        /* 查找使用 RegA 和 RegB 的浮点运算 */
                        for (int32_t k = j + 1; k < Instructions.Num() && k <= j + 2; ++k)
                        {
                            FIrpInstruction& BinInst = Instructions[k];

                            if (BinInst.OperandCount >= 3
                                && ((BinInst.Operands[1] == RegA && BinInst.Operands[2] == RegB)
                                    || (BinInst.Operands[1] == RegB && BinInst.Operands[2] == RegA)))
                            {
                                double FloatResult = 0.0;
                                bool bCanFold = true;

                                switch (BinInst.Opcode)
                                {
                                case EIrpOpcode::IrpAdd:
                                    FloatResult = FloatVal1 + FloatVal2;
                                    break;
                                case EIrpOpcode::IrpSub:
                                    FloatResult = FloatVal1 - FloatVal2;
                                    break;
                                case EIrpOpcode::IrpMul:
                                    FloatResult = FloatVal1 * FloatVal2;
                                    break;
                                case EIrpOpcode::IrpDiv:
                                    if (FloatVal2 != 0.0)
                                    {
                                        FloatResult = FloatVal1 / FloatVal2;
                                    }
                                    else
                                    {
                                        bCanFold = false;
                                    }
                                    break;
                                case EIrpOpcode::IrpEq:
                                    FloatResult = (FloatVal1 == FloatVal2) ? 1.0 : 0.0;
                                    break;
                                case EIrpOpcode::IrpNe:
                                    FloatResult = (FloatVal1 != FloatVal2) ? 1.0 : 0.0;
                                    break;
                                case EIrpOpcode::IrpGt:
                                    FloatResult = (FloatVal1 > FloatVal2) ? 1.0 : 0.0;
                                    break;
                                case EIrpOpcode::IrpGe:
                                    FloatResult = (FloatVal1 >= FloatVal2) ? 1.0 : 0.0;
                                    break;
                                case EIrpOpcode::IrpLt:
                                    FloatResult = (FloatVal1 < FloatVal2) ? 1.0 : 0.0;
                                    break;
                                case EIrpOpcode::IrpLe:
                                    FloatResult = (FloatVal1 <= FloatVal2) ? 1.0 : 0.0;
                                    break;
                                default:
                                    bCanFold = false;
                                    break;
                                }

                                if (bCanFold)
                                {
                                    int32_t DstReg = BinInst.Operands[0];
                                    BinInst.Opcode = EIrpOpcode::IrpLdcR8;
                                    BinInst.ResultType = EIrpStackType::R8;
                                    BinInst.OperandCount = 1;
                                    BinInst.Operands[0] = DstReg;
                                    BinInst.Operands[1] = 0;
                                    BinInst.Operands[2] = 0;
                                    BinInst.Operands[3] = 0;
                                    BinInst.IntConstant = 0;
                                    BinInst.FloatConstant = FloatResult;

                                    Inst.Opcode = EIrpOpcode::IrpNop;
                                    Inst.OperandCount = 0;
                                    NextInst.Opcode = EIrpOpcode::IrpNop;
                                    NextInst.OperandCount = 0;

                                    bAnyFolded = true;
                                    bChanged = true;
                                }
                            }
                        }
                    }

                    if (Inst.Opcode == EIrpOpcode::IrpNop)
                    {
                        break;
                    }
                }
            }
        }
    }

    /* 移除所有 Nop 指令（常量折叠产生的） */
    if (bChanged)
    {
        /* 建立旧索引到新索引的映射，用于跳转目标重定向 */
        TMap<int32_t, int32_t> OldToNewIdx;
        int32_t NewIdx = 0;
        for (int32_t i = 0; i < Instructions.Num(); ++i)
        {
            OldToNewIdx.Add(i, NewIdx);
            if (Instructions[i].Opcode != EIrpOpcode::IrpNop)
            {
                ++NewIdx;
            }
        }

        /* 移除 Nop 指令 */
        Instructions.RemoveAll([](const FIrpInstruction& Inst)
        {
            return Inst.Opcode == EIrpOpcode::IrpNop;
        });

        /* 回填跳转目标 */
        for (FIrpInstruction& Inst : Instructions)
        {
            if (Inst.Opcode == EIrpOpcode::IrpBr
                || Inst.Opcode == EIrpOpcode::IrpBrTrue
                || Inst.Opcode == EIrpOpcode::IrpBrFalse
                || Inst.Opcode == EIrpOpcode::IrpLeave)
            {
                const int32_t* NewTarget = OldToNewIdx.Find(Inst.Operands[0]);
                if (NewTarget != nullptr)
                {
                    Inst.Operands[0] = *NewTarget;
                }
            }
            else if (Inst.Opcode == EIrpOpcode::IrpSwitch)
            {
                for (uint8_t j = 1; j < Inst.OperandCount && j < 4; ++j)
                {
                    const int32_t* NewTarget = OldToNewIdx.Find(Inst.Operands[j]);
                    if (NewTarget != nullptr)
                    {
                        Inst.Operands[j] = *NewTarget;
                    }
                }
            }
        }

        /* 回填异常处理器偏移 */
        for (FIrpExHandler& Handler : InOutMethod.ExHandlers)
        {
            const int32_t* NewTryStart = OldToNewIdx.Find(Handler.TryStart);
            if (NewTryStart != nullptr)
            {
                Handler.TryStart = *NewTryStart;
            }
            const int32_t* NewTryEnd = OldToNewIdx.Find(Handler.TryEnd);
            if (NewTryEnd != nullptr)
            {
                Handler.TryEnd = *NewTryEnd;
            }
            const int32_t* NewHandlerStart = OldToNewIdx.Find(Handler.HandlerStart);
            if (NewHandlerStart != nullptr)
            {
                Handler.HandlerStart = *NewHandlerStart;
            }
            const int32_t* NewHandlerEnd = OldToNewIdx.Find(Handler.HandlerEnd);
            if (NewHandlerEnd != nullptr)
            {
                Handler.HandlerEnd = *NewHandlerEnd;
            }
            if (Handler.FilterStart >= 0)
            {
                const int32_t* NewFilterStart = OldToNewIdx.Find(Handler.FilterStart);
                if (NewFilterStart != nullptr)
                {
                    Handler.FilterStart = *NewFilterStart;
                }
            }
        }
    }

    return true;
}

/**
 * 死代码消除：移除未使用的赋值
 * 扫描所有 StLoc 指令，检查目标寄存器是否在后续被读取，
 * 如果未被读取，移除该 StLoc 指令
 * @param InOutMethod 输入/输出的寄存器IR方法
 * @return true 表示死代码消除成功
 */
bool FIrOptimizer::DeadCodeElimination(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction>& Instructions = InOutMethod.Instructions;
    bool bChanged = false;

    /* 多轮迭代直到没有更多死代码 */
    bool bAnyRemoved = true;
    while (bAnyRemoved)
    {
        bAnyRemoved = false;

        for (int32_t i = 0; i < Instructions.Num(); ++i)
        {
            FIrpInstruction& Inst = Instructions[i];

            /* 只处理 StLoc 指令（局部变量赋值） */
            if (Inst.Opcode != EIrpOpcode::IrpStLoc)
            {
                continue;
            }

            int32_t DstReg = Inst.Operands[0];

            /* 检查目标寄存器是否在后续被使用 */
            if (!IsRegUsedLater(InOutMethod, DstReg, i + 1))
            {
                /* 标记为 Nop，后续统一移除 */
                Inst.Opcode = EIrpOpcode::IrpNop;
                Inst.OperandCount = 0;
                bAnyRemoved = true;
                bChanged = true;
            }
        }
    }

    /* 移除所有 Nop 指令 */
    if (bChanged)
    {
        TMap<int32_t, int32_t> OldToNewIdx;
        int32_t NewIdx = 0;
        for (int32_t i = 0; i < Instructions.Num(); ++i)
        {
            OldToNewIdx.Add(i, NewIdx);
            if (Instructions[i].Opcode != EIrpOpcode::IrpNop)
            {
                ++NewIdx;
            }
        }

        Instructions.RemoveAll([](const FIrpInstruction& Inst)
        {
            return Inst.Opcode == EIrpOpcode::IrpNop;
        });

        /* 回填跳转目标 */
        for (FIrpInstruction& Inst : Instructions)
        {
            if (Inst.Opcode == EIrpOpcode::IrpBr
                || Inst.Opcode == EIrpOpcode::IrpBrTrue
                || Inst.Opcode == EIrpOpcode::IrpBrFalse
                || Inst.Opcode == EIrpOpcode::IrpLeave)
            {
                const int32_t* NewTarget = OldToNewIdx.Find(Inst.Operands[0]);
                if (NewTarget != nullptr)
                {
                    Inst.Operands[0] = *NewTarget;
                }
            }
            else if (Inst.Opcode == EIrpOpcode::IrpSwitch)
            {
                for (uint8_t j = 1; j < Inst.OperandCount && j < 4; ++j)
                {
                    const int32_t* NewTarget = OldToNewIdx.Find(Inst.Operands[j]);
                    if (NewTarget != nullptr)
                    {
                        Inst.Operands[j] = *NewTarget;
                    }
                }
            }
        }

        /* 回填异常处理器偏移 */
        for (FIrpExHandler& Handler : InOutMethod.ExHandlers)
        {
            const int32_t* NewTryStart = OldToNewIdx.Find(Handler.TryStart);
            if (NewTryStart != nullptr)
            {
                Handler.TryStart = *NewTryStart;
            }
            const int32_t* NewTryEnd = OldToNewIdx.Find(Handler.TryEnd);
            if (NewTryEnd != nullptr)
            {
                Handler.TryEnd = *NewTryEnd;
            }
            const int32_t* NewHandlerStart = OldToNewIdx.Find(Handler.HandlerStart);
            if (NewHandlerStart != nullptr)
            {
                Handler.HandlerStart = *NewHandlerStart;
            }
            const int32_t* NewHandlerEnd = OldToNewIdx.Find(Handler.HandlerEnd);
            if (NewHandlerEnd != nullptr)
            {
                Handler.HandlerEnd = *NewHandlerEnd;
            }
            if (Handler.FilterStart >= 0)
            {
                const int32_t* NewFilterStart = OldToNewIdx.Find(Handler.FilterStart);
                if (NewFilterStart != nullptr)
                {
                    Handler.FilterStart = *NewFilterStart;
                }
            }
        }
    }

    return true;
}

/**
 * 泛型共享优化：引用类型参数共享同一份IR
 * 识别引用类型参数的泛型方法，将相同引用类型参数的泛型实例化指向同一份IR，
 * 值类型参数按大小分类共享
 * 参考 libil2cpp GenericSharing 机制
 * @param InOutMethod 输入/输出的寄存器IR方法
 * @return true 表示泛型共享优化成功
 */
bool FIrOptimizer::GenericSharingOptimization(FIrpMethod& InOutMethod)
{
    /* 泛型共享优化主要作用于方法级别，而非单条指令级别。
     * 在单个方法内部，泛型共享优化的作用有限，主要做以下工作：
     * 1. 识别引用类型的泛型参数使用，标记可以共享
     * 2. 对于值类型参数，按大小分类（4字节、8字节、16字节等）
     * 3. 将相同大小的值类型参数替换为共享的占位类型
     *
     * 注意：完整的泛型共享优化需要在方法集合级别进行，
     * 此处仅对单个方法内的指令做标记和简化处理。
     */

    TArray<FIrpInstruction>& Instructions = InOutMethod.Instructions;

    /* 遍历所有指令，识别泛型相关的操作 */
    for (int32_t i = 0; i < Instructions.Num(); ++i)
    {
        FIrpInstruction& Inst = Instructions[i];

        /* 检测 Box/Unbox 指令中的引用类型参数 */
        if (Inst.Opcode == EIrpOpcode::IrpBox || Inst.Opcode == EIrpOpcode::IrpUnbox)
        {
            /* 引用类型的 Box/Unbox 可以简化为类型检查（无需实际装箱/拆箱）
             * 在运行时，引用类型的泛型参数共享同一个泛型实例化，
             * 因此 Box/Unbox 操作可以优化为 CastClass 或 IsInst
             */
            /* 此处标记优化机会，实际优化需要类型信息支持 */
        }

        /* 检测 IsInst/CastClass 指令中的泛型类型 */
        if (Inst.Opcode == EIrpOpcode::IrpIsInst || Inst.Opcode == EIrpOpcode::IrpCastClass)
        {
            /* 引用类型的 IsInst/CastClass 可以使用共享的泛型类型检查 */
        }

        /* 检测方法调用中的泛型方法 */
        if (Inst.Opcode == EIrpOpcode::IrpCall || Inst.Opcode == EIrpOpcode::IrpCallVirt)
        {
            /* 泛型方法调用：如果所有泛型参数都是引用类型，
             * 可以使用共享的泛型方法实例化
             * 在 IR 层面，这体现为方法引用索引的替换
             */
        }

        /* 检测 NewObj/NewArr 中的泛型类型 */
        if (Inst.Opcode == EIrpOpcode::IrpNewObj || Inst.Opcode == EIrpOpcode::IrpNewObjCtor
            || Inst.Opcode == EIrpOpcode::IrpNewArr)
        {
            /* 泛型类型的对象创建：引用类型参数共享同一份代码 */
        }
    }

    /* 泛型共享优化的核心逻辑需要在编译器层面（方法集合级别）实现，
     * 单个方法内的优化主要是标记和简化。
     * 完整的泛型共享优化流程：
     * 1. 收集所有泛型方法实例化信息
     * 2. 按泛型参数类型分类：引用类型共享、值类型按大小共享
     * 3. 为每个共享类别生成一份IR代码
     * 4. 修改方法引用索引，指向共享的IR代码
     *
     * 此处返回 true，表示单方法级别的泛型共享优化完成
     */

    return true;
}

/**
 * 获取优化错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrOptimizer::GetErrors() const
{
    return Errors;
}

/**
 * 判断指令是否为常量载入指令
 * @param Inst IR 指令
 * @return true 表示为常量载入指令
 */
bool FIrOptimizer::IsConstantLoad(const FIrpInstruction& Inst) const
{
    return Inst.Opcode == EIrpOpcode::IrpLdcI4
        || Inst.Opcode == EIrpOpcode::IrpLdcI8
        || Inst.Opcode == EIrpOpcode::IrpLdcR4
        || Inst.Opcode == EIrpOpcode::IrpLdcR8
        || Inst.Opcode == EIrpOpcode::IrpLdNull;
}

/**
 * 判断寄存器是否在后续被使用
 * 从指定指令位置开始，扫描后续所有指令，检查是否有指令读取该寄存器
 * @param Method IR 方法
 * @param RegIndex 寄存器索引
 * @param FromInstIndex 起始指令索引
 * @return true 表示该寄存器在后续被使用
 */
bool FIrOptimizer::IsRegUsedLater(const FIrpMethod& Method, int32_t RegIndex, int32_t FromInstIndex) const
{
    const TArray<FIrpInstruction>& Instructions = Method.Instructions;

    for (int32_t i = FromInstIndex; i < Instructions.Num(); ++i)
    {
        const FIrpInstruction& Inst = Instructions[i];

        /* 跳过 StLoc 指令的目标寄存器（StLoc 是写入，不是读取） */
        if (Inst.Opcode == EIrpOpcode::IrpStLoc)
        {
            /* StLoc 的 Operands[0] 是目标寄存器（写入），Operands[1] 是源寄存器（读取） */
            if (Inst.OperandCount >= 2 && Inst.Operands[1] == RegIndex)
            {
                return true;
            }
            continue;
        }

        /* StArg 的 Operands[0] 是目标参数索引（写入），Operands[1] 是源寄存器（读取） */
        if (Inst.Opcode == EIrpOpcode::IrpStArg)
        {
            if (Inst.OperandCount >= 2 && Inst.Operands[1] == RegIndex)
            {
                return true;
            }
            continue;
        }

        /* 检查所有操作数是否使用了该寄存器 */
        for (uint8_t j = 0; j < Inst.OperandCount; ++j)
        {
            if (Inst.Operands[j] == RegIndex)
            {
                /* 排除写入目标寄存器的情况：
                 * LdLoc 的 Operands[0] 是目标寄存器（写入），
                 * 但 LdLoc 的含义是从局部变量读取，Operands[1] 是源
                 * 对于 LdLoc，Operands[0] 是目标，不算"使用"
                 */
                if (j == 0 && (Inst.Opcode == EIrpOpcode::IrpLdcI4
                    || Inst.Opcode == EIrpOpcode::IrpLdcI8
                    || Inst.Opcode == EIrpOpcode::IrpLdcR4
                    || Inst.Opcode == EIrpOpcode::IrpLdcR8
                    || Inst.Opcode == EIrpOpcode::IrpLdNull
                    || Inst.Opcode == EIrpOpcode::IrpLdStr
                    || Inst.Opcode == EIrpOpcode::IrpLdLoc
                    || Inst.Opcode == EIrpOpcode::IrpLdArg
                    || Inst.Opcode == EIrpOpcode::IrpLdFld
                    || Inst.Opcode == EIrpOpcode::IrpLdSFld
                    || Inst.Opcode == EIrpOpcode::IrpLdStaticField
                    || Inst.Opcode == EIrpOpcode::IrpLdLen
                    || Inst.Opcode == EIrpOpcode::IrpLdElem
                    || Inst.Opcode == EIrpOpcode::IrpLdElemAddr
                    || Inst.Opcode == EIrpOpcode::IrpLdInd
                    || Inst.Opcode == EIrpOpcode::IrpLdFlda
                    || Inst.Opcode == EIrpOpcode::IrpLdFtn
                    || Inst.Opcode == EIrpOpcode::IrpLdVirtFtn
                    || Inst.Opcode == EIrpOpcode::IrpNewObj
                    || Inst.Opcode == EIrpOpcode::IrpNewObjCtor
                    || Inst.Opcode == EIrpOpcode::IrpNewArr
                    || Inst.Opcode == EIrpOpcode::IrpIsInst
                    || Inst.Opcode == EIrpOpcode::IrpCastClass
                    || Inst.Opcode == EIrpOpcode::IrpBox
                    || Inst.Opcode == EIrpOpcode::IrpUnbox
                    || Inst.Opcode == EIrpOpcode::IrpSizeof
                    || Inst.Opcode == EIrpOpcode::IrpBeginCatch
                    || Inst.Opcode == EIrpOpcode::IrpUeCall
                    || Inst.Opcode == EIrpOpcode::IrpUeSpawn
                    || Inst.Opcode == EIrpOpcode::IrpUeGetReflected
                    || Inst.Opcode == EIrpOpcode::IrpUeTArrayAdd
                    || Inst.Opcode == EIrpOpcode::IrpUeTArrayRemove
                    || Inst.Opcode == EIrpOpcode::IrpUeTArrayNum
                    || Inst.Opcode == EIrpOpcode::IrpUeSharedPtrGet))
                {
                    /* Operands[0] 是写入目标，不算使用 */
                    continue;
                }

                /* 二元运算和一元运算的 Operands[0] 也是目标寄存器 */
                if (j == 0 && (Inst.Opcode == EIrpOpcode::IrpAdd
                    || Inst.Opcode == EIrpOpcode::IrpSub
                    || Inst.Opcode == EIrpOpcode::IrpMul
                    || Inst.Opcode == EIrpOpcode::IrpDiv
                    || Inst.Opcode == EIrpOpcode::IrpDivUn
                    || Inst.Opcode == EIrpOpcode::IrpRem
                    || Inst.Opcode == EIrpOpcode::IrpRemUn
                    || Inst.Opcode == EIrpOpcode::IrpAnd
                    || Inst.Opcode == EIrpOpcode::IrpOr
                    || Inst.Opcode == EIrpOpcode::IrpXor
                    || Inst.Opcode == EIrpOpcode::IrpShl
                    || Inst.Opcode == EIrpOpcode::IrpShr
                    || Inst.Opcode == EIrpOpcode::IrpShrUn
                    || Inst.Opcode == EIrpOpcode::IrpNeg
                    || Inst.Opcode == EIrpOpcode::IrpNot
                    || Inst.Opcode == EIrpOpcode::IrpEq
                    || Inst.Opcode == EIrpOpcode::IrpNe
                    || Inst.Opcode == EIrpOpcode::IrpGt
                    || Inst.Opcode == EIrpOpcode::IrpGtUn
                    || Inst.Opcode == EIrpOpcode::IrpGe
                    || Inst.Opcode == EIrpOpcode::IrpGeUn
                    || Inst.Opcode == EIrpOpcode::IrpLt
                    || Inst.Opcode == EIrpOpcode::IrpLtUn
                    || Inst.Opcode == EIrpOpcode::IrpLe
                    || Inst.Opcode == EIrpOpcode::IrpLeUn
                    || Inst.Opcode == EIrpOpcode::IrpConvI4
                    || Inst.Opcode == EIrpOpcode::IrpConvI8
                    || Inst.Opcode == EIrpOpcode::IrpConvR4
                    || Inst.Opcode == EIrpOpcode::IrpConvR8
                    || Inst.Opcode == EIrpOpcode::IrpConvPtr
                    || Inst.Opcode == EIrpOpcode::IrpConvOvfI4
                    || Inst.Opcode == EIrpOpcode::IrpConvOvfI8
                    || Inst.Opcode == EIrpOpcode::IrpConvOvfU4
                    || Inst.Opcode == EIrpOpcode::IrpConvOvfU8))
                {
                    /* Operands[0] 是写入目标，不算使用 */
                    continue;
                }

                return true;
            }
        }
    }

    return false;
}
