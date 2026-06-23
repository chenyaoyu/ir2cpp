#include "ir2cpp/IrOptimizer.h"
#include <limits>
#include <cmath>

namespace ir2cpp
{

    /** 构造函数，初始化统计计数器 */
    FIrOptimizer::FIrOptimizer()
        : ConstantFoldCount_(0)
        , DeadCodeEliminateCount_(0)
        , ConstantPropagateCount_(0)
    {
    }

    /** 析构函数 */
    FIrOptimizer::~FIrOptimizer()
    {
    }

    /**
     * 优化 IR 方法（原位修改）
     * 按序执行常量传播、常量折叠、死代码消除，迭代至收敛
     */
    bool FIrOptimizer::Optimize(FIrpMethod& Method)
    {
        bool bAnyChanged = false;
        bool bChanged = true;

        /* 迭代优化直到无更多变化 */
        while (bChanged)
        {
            bChanged = false;

            /* 先做常量传播，为常量折叠创造更多机会 */
            if (ConstantPropagation(Method))
            {
                bChanged = true;
            }

            /* 常量折叠 */
            if (ConstantFolding(Method))
            {
                bChanged = true;
            }

            /* 死代码消除 */
            if (DeadCodeElimination(Method))
            {
                bChanged = true;
            }

            if (bChanged)
            {
                bAnyChanged = true;
            }
        }

        return bAnyChanged;
    }

    /** 获取常量折叠次数 */
    int32_t FIrOptimizer::GetConstantFoldCount() const
    {
        return ConstantFoldCount_;
    }

    /** 获取死代码消除次数 */
    int32_t FIrOptimizer::GetDeadCodeEliminateCount() const
    {
        return DeadCodeEliminateCount_;
    }

    /** 获取常量传播次数 */
    int32_t FIrOptimizer::GetConstantPropagateCount() const
    {
        return ConstantPropagateCount_;
    }

    /**
     * 常量折叠：在编译期求值常量表达式
     * 跟踪哪些寄存器持有常量值，当算术/比较操作的两个操作数均为常量时折叠
     */
    bool FIrOptimizer::ConstantFolding(FIrpMethod& Method)
    {
        bool bChanged = false;
        auto& Instrs = Method.Instructions;
        const int32_t InstrCount = static_cast<int32_t>(Instrs.size());

        /*
         * 常量寄存器映射：寄存器索引 → (整数常量值, 浮点常量值, 栈类型, 是否为常量)
         * 对于每条定义寄存器的常量载入指令，记录其值
         */
        struct FConstInfo
        {
            bool bIsConst = false;       // 是否为常量
            int64_t IntVal = 0;          // 整数常量值
            double FloatVal = 0.0;       // 浮点常量值
            EIrpStackType StackType = EIrpStackType::I4; // 栈类型
        };

        TMap<int32_t, FConstInfo> ConstMap;

        /* 第一遍：收集所有常量载入指令的寄存器定义 */
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            if (Instr.Opcode == EIrpOpcode::IrpLdcI4)
            {
                /* IrpLdcI4: Operands[0] = 目标寄存器索引 */
                FConstInfo Info;
                Info.bIsConst = true;
                Info.IntVal = Instr.IntConstant;
                Info.FloatVal = static_cast<double>(Instr.IntConstant);
                Info.StackType = EIrpStackType::I4;
                ConstMap[Instr.Operands[0]] = Info;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdcI8)
            {
                /* IrpLdcI8: Operands[0] = 目标寄存器索引 */
                FConstInfo Info;
                Info.bIsConst = true;
                Info.IntVal = Instr.IntConstant;
                Info.FloatVal = static_cast<double>(Instr.IntConstant);
                Info.StackType = EIrpStackType::I8;
                ConstMap[Instr.Operands[0]] = Info;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdcR4 || Instr.Opcode == EIrpOpcode::IrpLdcR8)
            {
                /* IrpLdcR4/IrpLdcR8: Operands[0] = 目标寄存器索引 */
                FConstInfo Info;
                Info.bIsConst = true;
                Info.IntVal = static_cast<int64_t>(Instr.FloatConstant);
                Info.FloatVal = Instr.FloatConstant;
                Info.StackType = (Instr.Opcode == EIrpOpcode::IrpLdcR4) ? EIrpStackType::R4 : EIrpStackType::R8;
                ConstMap[Instr.Operands[0]] = Info;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdNull)
            {
                /* IrpLdNull: Operands[0] = 目标寄存器索引 */
                FConstInfo Info;
                Info.bIsConst = true;
                Info.IntVal = 0;
                Info.FloatVal = 0.0;
                Info.StackType = EIrpStackType::Obj;
                ConstMap[Instr.Operands[0]] = Info;
            }
        }

        /* 第二遍：查找可折叠的二元操作 */
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            FIrpInstruction& Instr = Instrs[i];
            const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);

            /* 判断是否为二元算术/比较/位运算指令 */
            bool bIsBinaryOp = (OpCodeVal >= 0x0200 && OpCodeVal <= 0x020A)  // 算术
                || (OpCodeVal >= 0x0300 && OpCodeVal <= 0x0306)              // 位运算（含Shl/Shr）
                || (OpCodeVal >= 0x0400 && OpCodeVal <= 0x0409);             // 比较

            if (!bIsBinaryOp)
            {
                continue;
            }

            /* 二元指令格式: Operands[0] = 目标寄存器, Operands[1] = 左操作数寄存器, Operands[2] = 右操作数寄存器 */
            if (Instr.OperandCount < 3)
            {
                continue;
            }

            int32_t LhsReg = Instr.Operands[1];
            int32_t RhsReg = Instr.Operands[2];
            int32_t DestReg = Instr.Operands[0];

            auto ItLhs = ConstMap.find(LhsReg);
            auto ItRhs = ConstMap.find(RhsReg);

            if (ItLhs == ConstMap.end() || ItRhs == ConstMap.end())
            {
                continue;
            }

            const FConstInfo& LhsInfo = ItLhs->second;
            const FConstInfo& RhsInfo = ItRhs->second;

            if (!LhsInfo.bIsConst || !RhsInfo.bIsConst)
            {
                continue;
            }

            /* 判断操作数类型，选择整数或浮点求值 */
            bool bIsFloatOp = (LhsInfo.StackType == EIrpStackType::R4 || LhsInfo.StackType == EIrpStackType::R8
                || RhsInfo.StackType == EIrpStackType::R4 || RhsInfo.StackType == EIrpStackType::R8);

            if (bIsFloatOp)
            {
                /* 浮点常量折叠 */
                double Result = 0.0;
                if (EvaluateBinaryConstFloat(Instr.Opcode, LhsInfo.FloatVal, RhsInfo.FloatVal, Instr.ResultType, Result))
                {
                    /* 将指令替换为常量载入 */
                    Instr.Opcode = (Instr.ResultType == EIrpStackType::R4) ? EIrpOpcode::IrpLdcR4 : EIrpOpcode::IrpLdcR8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = Result;
                    Instr.SwitchTargetCount = -1;
                    Instr.SwitchTargets.clear();

                    /* 更新常量映射 */
                    FConstInfo NewInfo;
                    NewInfo.bIsConst = true;
                    NewInfo.IntVal = static_cast<int64_t>(Result);
                    NewInfo.FloatVal = Result;
                    NewInfo.StackType = Instr.ResultType;
                    ConstMap[DestReg] = NewInfo;

                    ++ConstantFoldCount_;
                    bChanged = true;
                }
            }
            else
            {
                /* 整数常量折叠 */
                int64_t Result = 0;
                if (EvaluateBinaryConst(Instr.Opcode, LhsInfo.IntVal, RhsInfo.IntVal, Instr.ResultType, Result))
                {
                    /* 将指令替换为常量载入 */
                    EIrpStackType ResultType = Instr.ResultType;
                    if (ResultType == EIrpStackType::I4 || ResultType == EIrpStackType::I8)
                    {
                        /* 保持原始类型 */
                    }
                    else
                    {
                        /* 比较运算结果为 I4 */
                        ResultType = EIrpStackType::I4;
                    }

                    if (ResultType == EIrpStackType::I8)
                    {
                        Instr.Opcode = EIrpOpcode::IrpLdcI8;
                    }
                    else
                    {
                        Instr.Opcode = EIrpOpcode::IrpLdcI4;
                    }

                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = Result;
                    Instr.FloatConstant = 0.0;
                    Instr.SwitchTargetCount = -1;
                    Instr.SwitchTargets.clear();

                    /* 更新常量映射 */
                    FConstInfo NewInfo;
                    NewInfo.bIsConst = true;
                    NewInfo.IntVal = Result;
                    NewInfo.FloatVal = static_cast<double>(Result);
                    NewInfo.StackType = ResultType;
                    ConstMap[DestReg] = NewInfo;

                    ++ConstantFoldCount_;
                    bChanged = true;
                }
            }
        }

        /* 第三遍：处理一元运算（取负、按位取反） */
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            FIrpInstruction& Instr = Instrs[i];

            if (Instr.Opcode == EIrpOpcode::IrpNeg)
            {
                /* IrpNeg: Operands[0] = 目标寄存器, Operands[1] = 操作数寄存器 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t SrcReg = Instr.Operands[1];
                int32_t DestReg = Instr.Operands[0];
                auto ItSrc = ConstMap.find(SrcReg);

                if (ItSrc == ConstMap.end() || !ItSrc->second.bIsConst)
                {
                    continue;
                }

                const FConstInfo& SrcInfo = ItSrc->second;
                bool bIsFloat = (SrcInfo.StackType == EIrpStackType::R4 || SrcInfo.StackType == EIrpStackType::R8);

                if (bIsFloat)
                {
                    double Result = -SrcInfo.FloatVal;
                    Instr.Opcode = (SrcInfo.StackType == EIrpStackType::R4) ? EIrpOpcode::IrpLdcR4 : EIrpOpcode::IrpLdcR8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = Result;
                    Instr.SwitchTargetCount = -1;
                    Instr.SwitchTargets.clear();

                    FConstInfo NewInfo;
                    NewInfo.bIsConst = true;
                    NewInfo.IntVal = static_cast<int64_t>(Result);
                    NewInfo.FloatVal = Result;
                    NewInfo.StackType = SrcInfo.StackType;
                    ConstMap[DestReg] = NewInfo;
                }
                else
                {
                    int64_t Result = -SrcInfo.IntVal;
                    EIrpStackType ResultType = SrcInfo.StackType;
                    Instr.Opcode = (ResultType == EIrpStackType::I8) ? EIrpOpcode::IrpLdcI8 : EIrpOpcode::IrpLdcI4;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = Result;
                    Instr.FloatConstant = 0.0;
                    Instr.SwitchTargetCount = -1;
                    Instr.SwitchTargets.clear();

                    FConstInfo NewInfo;
                    NewInfo.bIsConst = true;
                    NewInfo.IntVal = Result;
                    NewInfo.FloatVal = static_cast<double>(Result);
                    NewInfo.StackType = ResultType;
                    ConstMap[DestReg] = NewInfo;
                }

                ++ConstantFoldCount_;
                bChanged = true;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpNot)
            {
                /* IrpNot: Operands[0] = 目标寄存器, Operands[1] = 操作数寄存器 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t SrcReg = Instr.Operands[1];
                int32_t DestReg = Instr.Operands[0];
                auto ItSrc = ConstMap.find(SrcReg);

                if (ItSrc == ConstMap.end() || !ItSrc->second.bIsConst)
                {
                    continue;
                }

                const FConstInfo& SrcInfo = ItSrc->second;

                /* 按位取反仅对整数有意义 */
                if (SrcInfo.StackType == EIrpStackType::R4 || SrcInfo.StackType == EIrpStackType::R8)
                {
                    continue;
                }

                int64_t Result = ~SrcInfo.IntVal;
                EIrpStackType ResultType = SrcInfo.StackType;
                Instr.Opcode = (ResultType == EIrpStackType::I8) ? EIrpOpcode::IrpLdcI8 : EIrpOpcode::IrpLdcI4;
                Instr.OperandCount = 1;
                Instr.Operands[0] = DestReg;
                Instr.Operands[1] = 0;
                Instr.Operands[2] = 0;
                Instr.Operands[3] = 0;
                Instr.IntConstant = Result;
                Instr.FloatConstant = 0.0;
                Instr.SwitchTargetCount = -1;
                Instr.SwitchTargets.clear();

                FConstInfo NewInfo;
                NewInfo.bIsConst = true;
                NewInfo.IntVal = Result;
                NewInfo.FloatVal = static_cast<double>(Result);
                NewInfo.StackType = ResultType;
                ConstMap[DestReg] = NewInfo;

                ++ConstantFoldCount_;
                bChanged = true;
            }
        }

        return bChanged;
    }

    /**
     * 死代码消除：移除结果从未被使用的指令
     * 通过构建 use-def 链判断指令是否可安全移除
     */
    bool FIrOptimizer::DeadCodeElimination(FIrpMethod& Method)
    {
        bool bChanged = false;
        auto& Instrs = Method.Instructions;
        const int32_t InstrCount = static_cast<int32_t>(Instrs.size());

        /* 构建 use-def 链 */
        TMap<int32_t, TArray<int32_t>> DefToUses;
        TMap<int32_t, int32_t> UseToDef;
        BuildUseDefChain(Method, DefToUses, UseToDef);

        /* 收集定义寄存器到指令索引的映射 */
        TMap<int32_t, int32_t> RegToDefInstr;
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            /* 大多数定义寄存器的指令将结果写入 Operands[0] */
            if (Instr.OperandCount > 0)
            {
                bool bDefinesReg = false;

                /* 常量载入、算术、位运算、比较、转换、变量载入等指令定义寄存器 */
                const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);
                if ((OpCodeVal >= 0x0100 && OpCodeVal <= 0x0105)   // 常量载入
                    || (OpCodeVal >= 0x0200 && OpCodeVal <= 0x020A) // 算术
                    || (OpCodeVal >= 0x0300 && OpCodeVal <= 0x0306) // 位运算
                    || (OpCodeVal >= 0x0400 && OpCodeVal <= 0x0409) // 比较
                    || (OpCodeVal >= 0x0500 && OpCodeVal <= 0x0508) // 转换
                    || Instr.Opcode == EIrpOpcode::IrpLdLoc
                    || Instr.Opcode == EIrpOpcode::IrpLdArg
                    || Instr.Opcode == EIrpOpcode::IrpLdStaticField
                    || Instr.Opcode == EIrpOpcode::IrpNewObj
                    || Instr.Opcode == EIrpOpcode::IrpLdFld
                    || Instr.Opcode == EIrpOpcode::IrpLdSFld
                    || Instr.Opcode == EIrpOpcode::IrpLdFlda
                    || Instr.Opcode == EIrpOpcode::IrpCall
                    || Instr.Opcode == EIrpOpcode::IrpCallVirt
                    || Instr.Opcode == EIrpOpcode::IrpNewObjCtor
                    || Instr.Opcode == EIrpOpcode::IrpLdFtn
                    || Instr.Opcode == EIrpOpcode::IrpLdVirtFtn
                    || Instr.Opcode == EIrpOpcode::IrpCallIface
                    || Instr.Opcode == EIrpOpcode::IrpCallGeneric
                    || Instr.Opcode == EIrpOpcode::IrpUeSpawn
                    || Instr.Opcode == EIrpOpcode::IrpIsInst
                    || Instr.Opcode == EIrpOpcode::IrpCastClass
                    || Instr.Opcode == EIrpOpcode::IrpBox
                    || Instr.Opcode == EIrpOpcode::IrpUnbox
                    || Instr.Opcode == EIrpOpcode::IrpSizeof
                    || Instr.Opcode == EIrpOpcode::IrpNewArr
                    || Instr.Opcode == EIrpOpcode::IrpLdElem
                    || Instr.Opcode == EIrpOpcode::IrpLdLen
                    || Instr.Opcode == EIrpOpcode::IrpLdElemAddr
                    || Instr.Opcode == EIrpOpcode::IrpLdInd
                    || Instr.Opcode == EIrpOpcode::IrpLdObj
                    || Instr.Opcode == EIrpOpcode::IrpBeginCatch
                    || Instr.Opcode == EIrpOpcode::IrpUeGetComponent
                    || Instr.Opcode == EIrpOpcode::IrpUeAddComponent
                    || Instr.Opcode == EIrpOpcode::IrpUeSendMessage
                    || Instr.Opcode == EIrpOpcode::IrpUeObjectInstantiate
                    || Instr.Opcode == EIrpOpcode::IrpUeDestroy)
                {
                    bDefinesReg = true;
                }

                if (bDefinesReg)
                {
                    RegToDefInstr[Instr.Operands[0]] = i;
                }
            }
        }

        /* 标记可消除的指令 */
        TSet<int32_t> EliminatedIndices;

        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];

            /* 跳过已标记为消除的指令 */
            if (EliminatedIndices.count(i) > 0)
            {
                continue;
            }

            /* 有副作用的指令不可消除 */
            if (HasSideEffects(Instr))
            {
                continue;
            }

            /* 判断指令是否定义了一个寄存器 */
            bool bDefinesReg = false;
            int32_t DefinedReg = INDEX_NONE;

            const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);
            if ((OpCodeVal >= 0x0100 && OpCodeVal <= 0x0105)
                || (OpCodeVal >= 0x0200 && OpCodeVal <= 0x020A)
                || (OpCodeVal >= 0x0300 && OpCodeVal <= 0x0306)
                || (OpCodeVal >= 0x0400 && OpCodeVal <= 0x0409)
                || (OpCodeVal >= 0x0500 && OpCodeVal <= 0x0508)
                || Instr.Opcode == EIrpOpcode::IrpLdLoc
                || Instr.Opcode == EIrpOpcode::IrpLdArg
                || Instr.Opcode == EIrpOpcode::IrpLdStaticField
                || Instr.Opcode == EIrpOpcode::IrpNewObj
                || Instr.Opcode == EIrpOpcode::IrpLdFld
                || Instr.Opcode == EIrpOpcode::IrpLdSFld
                || Instr.Opcode == EIrpOpcode::IrpLdFlda
                || Instr.Opcode == EIrpOpcode::IrpIsInst
                || Instr.Opcode == EIrpOpcode::IrpCastClass
                || Instr.Opcode == EIrpOpcode::IrpBox
                || Instr.Opcode == EIrpOpcode::IrpUnbox
                || Instr.Opcode == EIrpOpcode::IrpSizeof
                || Instr.Opcode == EIrpOpcode::IrpNewArr
                || Instr.Opcode == EIrpOpcode::IrpLdElem
                || Instr.Opcode == EIrpOpcode::IrpLdLen
                || Instr.Opcode == EIrpOpcode::IrpLdElemAddr
                || Instr.Opcode == EIrpOpcode::IrpLdInd
                || Instr.Opcode == EIrpOpcode::IrpLdObj
                || Instr.Opcode == EIrpOpcode::IrpBeginCatch
                || Instr.Opcode == EIrpOpcode::IrpUeGetComponent
                || Instr.Opcode == EIrpOpcode::IrpUeAddComponent
                || Instr.Opcode == EIrpOpcode::IrpUeSendMessage
                || Instr.Opcode == EIrpOpcode::IrpUeObjectInstantiate
                || Instr.Opcode == EIrpOpcode::IrpUeDestroy)
            {
                bDefinesReg = true;
                DefinedReg = Instr.Operands[0];
            }

            if (!bDefinesReg)
            {
                continue;
            }

            /* 检查该寄存器是否被使用 */
            auto ItUses = DefToUses.find(DefinedReg);
            if (ItUses == DefToUses.end() || ItUses->second.empty())
            {
                /* 寄存器未被使用，标记指令为可消除 */
                EliminatedIndices.insert(i);
                ++DeadCodeEliminateCount_;
                bChanged = true;
            }
        }

        /* 执行消除：从后向前删除，保持索引有效 */
        if (!EliminatedIndices.empty())
        {
            TArray<FIrpInstruction> NewInstrs;
            NewInstrs.reserve(InstrCount - static_cast<int32_t>(EliminatedIndices.size()));
            for (int32_t i = 0; i < InstrCount; ++i)
            {
                if (EliminatedIndices.count(i) == 0)
                {
                    NewInstrs.push_back(Instrs[i]);
                }
            }
            Instrs = std::move(NewInstrs);
        }

        return bChanged;
    }

    /**
     * 常量传播：跟踪常量值在寄存器赋值中的传播
     * 当 IrpLdLoc 加载的寄存器由常量赋值时，将加载替换为常量
     */
    bool FIrOptimizer::ConstantPropagation(FIrpMethod& Method)
    {
        bool bChanged = false;
        auto& Instrs = Method.Instructions;
        const int32_t InstrCount = static_cast<int32_t>(Instrs.size());

        /*
         * 构建 StLoc 到常量值的映射
         * IrpStLoc: Operands[0] = 源寄存器, Operands[1] = 局部变量索引
         * 如果源寄存器是常量，则记录局部变量索引对应的常量值
         */

        /* 先收集寄存器 → 常量值的映射 */
        struct FConstValue
        {
            bool bIsInt = false;     // 是否为整数常量
            bool bIsFloat = false;   // 是否为浮点常量
            int64_t IntVal = 0;      // 整数常量值
            double FloatVal = 0.0;   // 浮点常量值
            EIrpStackType StackType = EIrpStackType::I4; // 栈类型
        };

        TMap<int32_t, FConstValue> RegConstMap;

        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            if (Instr.Opcode == EIrpOpcode::IrpLdcI4)
            {
                FConstValue Val;
                Val.bIsInt = true;
                Val.IntVal = Instr.IntConstant;
                Val.FloatVal = static_cast<double>(Instr.IntConstant);
                Val.StackType = EIrpStackType::I4;
                RegConstMap[Instr.Operands[0]] = Val;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdcI8)
            {
                FConstValue Val;
                Val.bIsInt = true;
                Val.IntVal = Instr.IntConstant;
                Val.FloatVal = static_cast<double>(Instr.IntConstant);
                Val.StackType = EIrpStackType::I8;
                RegConstMap[Instr.Operands[0]] = Val;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdcR4)
            {
                FConstValue Val;
                Val.bIsFloat = true;
                Val.FloatVal = Instr.FloatConstant;
                Val.IntVal = static_cast<int64_t>(Instr.FloatConstant);
                Val.StackType = EIrpStackType::R4;
                RegConstMap[Instr.Operands[0]] = Val;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdcR8)
            {
                FConstValue Val;
                Val.bIsFloat = true;
                Val.FloatVal = Instr.FloatConstant;
                Val.IntVal = static_cast<int64_t>(Instr.FloatConstant);
                Val.StackType = EIrpStackType::R8;
                RegConstMap[Instr.Operands[0]] = Val;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdNull)
            {
                FConstValue Val;
                Val.bIsInt = true;
                Val.IntVal = 0;
                Val.FloatVal = 0.0;
                Val.StackType = EIrpStackType::Obj;
                RegConstMap[Instr.Operands[0]] = Val;
            }
        }

        /* 收集局部变量索引 → 常量值的映射（通过 StLoc 指令传播） */
        TMap<int32_t, FConstValue> LocalConstMap;

        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            if (Instr.Opcode == EIrpOpcode::IrpStLoc)
            {
                /* IrpStLoc: Operands[0] = 源寄存器, Operands[1] = 局部变量索引 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t SrcReg = Instr.Operands[0];
                int32_t LocalIdx = Instr.Operands[1];

                auto It = RegConstMap.find(SrcReg);
                if (It != RegConstMap.end())
                {
                    /* 源寄存器是常量，传播到局部变量 */
                    LocalConstMap[LocalIdx] = It->second;
                }
                else
                {
                    /* 源寄存器非常量，清除该局部变量的常量信息 */
                    LocalConstMap.erase(LocalIdx);
                }
            }
            else if (Instr.Opcode == EIrpOpcode::IrpStArg)
            {
                /* IrpStArg: Operands[0] = 源寄存器, Operands[1] = 参数索引 */
                /* 参数的常量传播与局部变量类似 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t SrcReg = Instr.Operands[0];
                int32_t ArgIdx = Instr.Operands[1];

                auto It = RegConstMap.find(SrcReg);
                if (It != RegConstMap.end())
                {
                    /* 将参数索引映射到负数空间以区分局部变量 */
                    int32_t Key = -(ArgIdx + 1);
                    LocalConstMap[Key] = It->second;
                }
                else
                {
                    int32_t Key = -(ArgIdx + 1);
                    LocalConstMap.erase(Key);
                }
            }
        }

        /* 替换 IrpLdLoc 为常量载入 */
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            FIrpInstruction& Instr = Instrs[i];

            if (Instr.Opcode == EIrpOpcode::IrpLdLoc)
            {
                /* IrpLdLoc: Operands[0] = 目标寄存器, Operands[1] = 局部变量索引 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t LocalIdx = Instr.Operands[1];
                auto It = LocalConstMap.find(LocalIdx);
                if (It == LocalConstMap.end())
                {
                    continue;
                }

                const FConstValue& ConstVal = It->second;
                int32_t DestReg = Instr.Operands[0];

                /* 替换为常量载入指令 */
                if (ConstVal.bIsFloat && (ConstVal.StackType == EIrpStackType::R4 || ConstVal.StackType == EIrpStackType::R8))
                {
                    Instr.Opcode = (ConstVal.StackType == EIrpStackType::R4) ? EIrpOpcode::IrpLdcR4 : EIrpOpcode::IrpLdcR8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = ConstVal.FloatVal;
                }
                else if (ConstVal.StackType == EIrpStackType::I8)
                {
                    Instr.Opcode = EIrpOpcode::IrpLdcI8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = ConstVal.IntVal;
                    Instr.FloatConstant = 0.0;
                }
                else if (ConstVal.StackType == EIrpStackType::Obj)
                {
                    Instr.Opcode = EIrpOpcode::IrpLdNull;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = 0.0;
                }
                else
                {
                    /* 默认为 I4 */
                    Instr.Opcode = EIrpOpcode::IrpLdcI4;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = ConstVal.IntVal;
                    Instr.FloatConstant = 0.0;
                }

                Instr.SwitchTargetCount = -1;
                Instr.SwitchTargets.clear();

                ++ConstantPropagateCount_;
                bChanged = true;
            }
            else if (Instr.Opcode == EIrpOpcode::IrpLdArg)
            {
                /* IrpLdArg: Operands[0] = 目标寄存器, Operands[1] = 参数索引 */
                if (Instr.OperandCount < 2)
                {
                    continue;
                }

                int32_t ArgIdx = Instr.Operands[1];
                int32_t Key = -(ArgIdx + 1);
                auto It = LocalConstMap.find(Key);
                if (It == LocalConstMap.end())
                {
                    continue;
                }

                const FConstValue& ConstVal = It->second;
                int32_t DestReg = Instr.Operands[0];

                /* 替换为常量载入指令 */
                if (ConstVal.bIsFloat && (ConstVal.StackType == EIrpStackType::R4 || ConstVal.StackType == EIrpStackType::R8))
                {
                    Instr.Opcode = (ConstVal.StackType == EIrpStackType::R4) ? EIrpOpcode::IrpLdcR4 : EIrpOpcode::IrpLdcR8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = ConstVal.FloatVal;
                }
                else if (ConstVal.StackType == EIrpStackType::I8)
                {
                    Instr.Opcode = EIrpOpcode::IrpLdcI8;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = ConstVal.IntVal;
                    Instr.FloatConstant = 0.0;
                }
                else if (ConstVal.StackType == EIrpStackType::Obj)
                {
                    Instr.Opcode = EIrpOpcode::IrpLdNull;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = 0;
                    Instr.FloatConstant = 0.0;
                }
                else
                {
                    Instr.Opcode = EIrpOpcode::IrpLdcI4;
                    Instr.OperandCount = 1;
                    Instr.Operands[0] = DestReg;
                    Instr.Operands[1] = 0;
                    Instr.Operands[2] = 0;
                    Instr.Operands[3] = 0;
                    Instr.IntConstant = ConstVal.IntVal;
                    Instr.FloatConstant = 0.0;
                }

                Instr.SwitchTargetCount = -1;
                Instr.SwitchTargets.clear();

                ++ConstantPropagateCount_;
                bChanged = true;
            }
        }

        return bChanged;
    }

    /**
     * 构建 use-def 链
     * 对每个寄存器，记录哪些指令定义它、哪些指令使用它
     */
    void FIrOptimizer::BuildUseDefChain(const FIrpMethod& Method,
        TMap<int32_t, TArray<int32_t>>& DefToUses,
        TMap<int32_t, int32_t>& UseToDef)
    {
        DefToUses.clear();
        UseToDef.clear();

        const auto& Instrs = Method.Instructions;
        const int32_t InstrCount = static_cast<int32_t>(Instrs.size());

        /* 收集每条指令定义的寄存器 */
        TMap<int32_t, int32_t> RegToDefInstr;

        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);

            /* 判断指令是否定义寄存器（结果写入 Operands[0]） */
            bool bDefinesReg = false;

            if ((OpCodeVal >= 0x0100 && OpCodeVal <= 0x0105)   // 常量载入
                || (OpCodeVal >= 0x0200 && OpCodeVal <= 0x020A) // 算术
                || (OpCodeVal >= 0x0300 && OpCodeVal <= 0x0306) // 位运算
                || (OpCodeVal >= 0x0400 && OpCodeVal <= 0x0409) // 比较
                || (OpCodeVal >= 0x0500 && OpCodeVal <= 0x0508) // 转换
                || Instr.Opcode == EIrpOpcode::IrpLdLoc
                || Instr.Opcode == EIrpOpcode::IrpLdArg
                || Instr.Opcode == EIrpOpcode::IrpLdStaticField
                || Instr.Opcode == EIrpOpcode::IrpNewObj
                || Instr.Opcode == EIrpOpcode::IrpLdFld
                || Instr.Opcode == EIrpOpcode::IrpLdSFld
                || Instr.Opcode == EIrpOpcode::IrpLdFlda
                || Instr.Opcode == EIrpOpcode::IrpCall
                || Instr.Opcode == EIrpOpcode::IrpCallVirt
                || Instr.Opcode == EIrpOpcode::IrpNewObjCtor
                || Instr.Opcode == EIrpOpcode::IrpLdFtn
                || Instr.Opcode == EIrpOpcode::IrpLdVirtFtn
                || Instr.Opcode == EIrpOpcode::IrpCallIface
                || Instr.Opcode == EIrpOpcode::IrpUeSpawn
                || Instr.Opcode == EIrpOpcode::IrpIsInst
                || Instr.Opcode == EIrpOpcode::IrpCastClass
                || Instr.Opcode == EIrpOpcode::IrpBox
                || Instr.Opcode == EIrpOpcode::IrpUnbox
                || Instr.Opcode == EIrpOpcode::IrpSizeof
                || Instr.Opcode == EIrpOpcode::IrpNewArr
                || Instr.Opcode == EIrpOpcode::IrpLdElem
                || Instr.Opcode == EIrpOpcode::IrpLdLen
                || Instr.Opcode == EIrpOpcode::IrpLdElemAddr
                || Instr.Opcode == EIrpOpcode::IrpLdInd
                || Instr.Opcode == EIrpOpcode::IrpLdObj
                || Instr.Opcode == EIrpOpcode::IrpBeginCatch
                || Instr.Opcode == EIrpOpcode::IrpUeGetComponent
                || Instr.Opcode == EIrpOpcode::IrpUeAddComponent
                || Instr.Opcode == EIrpOpcode::IrpUeSendMessage
                || Instr.Opcode == EIrpOpcode::IrpUeObjectInstantiate
                || Instr.Opcode == EIrpOpcode::IrpUeDestroy)
            {
                bDefinesReg = true;
            }

            if (bDefinesReg && Instr.OperandCount > 0)
            {
                RegToDefInstr[Instr.Operands[0]] = i;
            }
        }

        /* 收集每条指令使用的寄存器，建立 use-def 关系 */
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            const FIrpInstruction& Instr = Instrs[i];
            const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);

            /* 收集使用的寄存器索引 */
            TArray<int32_t> UsedRegs;

            /* 二元运算: Operands[1] = 左操作数寄存器, Operands[2] = 右操作数寄存器 */
            if ((OpCodeVal >= 0x0200 && OpCodeVal <= 0x020A)    // 算术
                || (OpCodeVal >= 0x0300 && OpCodeVal <= 0x0306)  // 位运算
                || (OpCodeVal >= 0x0400 && OpCodeVal <= 0x0409)) // 比较
            {
                if (Instr.OperandCount >= 3)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                    UsedRegs.push_back(Instr.Operands[2]);
                }
            }
            /* 一元运算: Operands[1] = 操作数寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpNeg
                || Instr.Opcode == EIrpOpcode::IrpNot)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* 类型转换: Operands[1] = 源寄存器 */
            else if (OpCodeVal >= 0x0500 && OpCodeVal <= 0x0508)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* StLoc: Operands[0] = 源寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStLoc)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* StArg: Operands[0] = 源寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStArg)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* StFld: Operands[0] = 对象寄存器, Operands[1] = 值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStFld)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* StSFld: Operands[0] = 值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStSFld
                || Instr.Opcode == EIrpOpcode::IrpStStaticField)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* StElem: Operands[0] = 数组寄存器, Operands[1] = 索引寄存器, Operands[2] = 值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStElem)
            {
                if (Instr.OperandCount >= 3)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                    UsedRegs.push_back(Instr.Operands[1]);
                    UsedRegs.push_back(Instr.Operands[2]);
                }
            }
            /* StInd/StObj: Operands[0] = 地址寄存器, Operands[1] = 值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpStInd
                || Instr.Opcode == EIrpOpcode::IrpStObj)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* 条件跳转: Operands[0] = 条件寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpBrTrue
                || Instr.Opcode == EIrpOpcode::IrpBrFalse)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* Ret: Operands[0] = 返回值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpRet)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* Call/CallVirt: Operands[0] = 目标寄存器, 其余为参数寄存器 */
            else if (IsCallOpcode(Instr.Opcode))
            {
                /* 调用指令的参数寄存器从 Operands[1] 开始 */
                /* 使用GetOperand安全访问，支持超过4个操作数的情况 */
                for (uint16_t j = 1; j < Instr.OperandCount; ++j)
                {
                    UsedRegs.push_back(Instr.GetOperand(j));
                }
            }
            /* LdFld: Operands[1] = 对象寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpLdFld
                || Instr.Opcode == EIrpOpcode::IrpLdFlda)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* LdElem: Operands[0] = 目标寄存器, Operands[1] = 数组寄存器, Operands[2] = 索引寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpLdElem
                || Instr.Opcode == EIrpOpcode::IrpLdElemAddr)
            {
                if (Instr.OperandCount >= 3)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                    UsedRegs.push_back(Instr.Operands[2]);
                }
            }
            /* LdLen: Operands[1] = 数组寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpLdLen)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* LdInd/LdObj: Operands[1] = 地址寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpLdInd
                || Instr.Opcode == EIrpOpcode::IrpLdObj)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* IsInst/CastClass: Operands[1] = 对象寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpIsInst
                || Instr.Opcode == EIrpOpcode::IrpCastClass)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* Box/Unbox: Operands[1] = 值寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpBox
                || Instr.Opcode == EIrpOpcode::IrpUnbox)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* InitObj: Operands[0] = 地址寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpInitObj)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* CopyObj: Operands[0] = 目标地址寄存器, Operands[1] = 源地址寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpCopyObj)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* Throw: Operands[0] = 异常对象寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpThrow
                || Instr.Opcode == EIrpOpcode::IrpRethrow)
            {
                if (Instr.OperandCount >= 1)
                {
                    UsedRegs.push_back(Instr.Operands[0]);
                }
            }
            /* NewArr: Operands[1] = 长度寄存器 */
            else if (Instr.Opcode == EIrpOpcode::IrpNewArr)
            {
                if (Instr.OperandCount >= 2)
                {
                    UsedRegs.push_back(Instr.Operands[1]);
                }
            }
            /* NewObjCtor: 参数寄存器从 Operands[1] 开始 */
            else if (Instr.Opcode == EIrpOpcode::IrpNewObjCtor)
            {
                /* 使用GetOperand安全访问，支持超过4个操作数的情况 */
                for (uint16_t j = 1; j < Instr.OperandCount; ++j)
                {
                    UsedRegs.push_back(Instr.GetOperand(j));
                }
            }

            /* 建立 use-def 关系 */
            for (int32_t UsedReg : UsedRegs)
            {
                auto ItDef = RegToDefInstr.find(UsedReg);
                if (ItDef != RegToDefInstr.end())
                {
                    int32_t DefInstrIdx = ItDef->second;
                    DefToUses[UsedReg].push_back(i);
                    UseToDef[i] = DefInstrIdx;
                }
            }
        }
    }

    /**
     * 判断指令是否有副作用（不可被消除）
     */
    bool FIrOptimizer::HasSideEffects(const FIrpInstruction& Instr) const
    {
        const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);

        /* 存储指令有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpStLoc
            || Instr.Opcode == EIrpOpcode::IrpStArg
            || Instr.Opcode == EIrpOpcode::IrpStFld
            || Instr.Opcode == EIrpOpcode::IrpStSFld
            || Instr.Opcode == EIrpOpcode::IrpStStaticField
            || Instr.Opcode == EIrpOpcode::IrpStElem
            || Instr.Opcode == EIrpOpcode::IrpStInd
            || Instr.Opcode == EIrpOpcode::IrpStObj
            || Instr.Opcode == EIrpOpcode::IrpCopyObj)
        {
            return true;
        }

        /* 调用指令有副作用 */
        if (IsCallOpcode(Instr.Opcode))
        {
            return true;
        }

        /* 异常处理指令有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpThrow
            || Instr.Opcode == EIrpOpcode::IrpRethrow)
        {
            return true;
        }

        /* 分支指令有副作用（控制流） */
        if (IsBranchOpcode(Instr.Opcode))
        {
            return true;
        }

        /* 返回指令有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpRet)
        {
            return true;
        }

        /* Leave/EndFinally/EndCatch/BeginCatch 有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpLeave
            || Instr.Opcode == EIrpOpcode::IrpEndFinally
            || Instr.Opcode == EIrpOpcode::IrpEndCatch
            || Instr.Opcode == EIrpOpcode::IrpBeginCatch)
        {
            return true;
        }

        /* 初始化对象有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpInitObj)
        {
            return true;
        }

        /* Nop 无副作用，但也不定义寄存器，不需要消除 */
        if (Instr.Opcode == EIrpOpcode::IrpNop)
        {
            return true;
        }

        /* Unity特有指令可能有副作用 */
        if (Instr.Opcode == EIrpOpcode::IrpUeSpawn
            || Instr.Opcode == EIrpOpcode::IrpUeDestroy
            || Instr.Opcode == EIrpOpcode::IrpUeAddComponent
            || Instr.Opcode == EIrpOpcode::IrpUeSendMessage
            || Instr.Opcode == EIrpOpcode::IrpUeCoroutineYield
            || Instr.Opcode == EIrpOpcode::IrpUeCoroutineResume
            || Instr.Opcode == EIrpOpcode::IrpUeObjectInstantiate)
        {
            return true;
        }

        return false;
    }

    /**
     * 求值二元整数常量表达式
     */
    bool FIrOptimizer::EvaluateBinaryConst(EIrpOpcode Op, int64_t Lhs, int64_t Rhs, EIrpStackType Type, int64_t& OutResult)
    {
        switch (Op)
        {
        case EIrpOpcode::IrpAdd:
            OutResult = Lhs + Rhs;
            return true;

        case EIrpOpcode::IrpSub:
            OutResult = Lhs - Rhs;
            return true;

        case EIrpOpcode::IrpMul:
            OutResult = Lhs * Rhs;
            return true;

        case EIrpOpcode::IrpDiv:
            /* 有符号除法，检查除零 */
            if (Rhs == 0)
            {
                return false;
            }
            /* 检查 INT_MIN / -1 溢出 */
            if (Lhs == std::numeric_limits<int64_t>::min() && Rhs == -1)
            {
                return false;
            }
            OutResult = Lhs / Rhs;
            return true;

        case EIrpOpcode::IrpDivUn:
            /* 无符号除法，检查除零 */
            if (Rhs == 0)
            {
                return false;
            }
            OutResult = static_cast<int64_t>(static_cast<uint64_t>(Lhs) / static_cast<uint64_t>(Rhs));
            return true;

        case EIrpOpcode::IrpRem:
            /* 有符号取余，检查除零 */
            if (Rhs == 0)
            {
                return false;
            }
            if (Lhs == std::numeric_limits<int64_t>::min() && Rhs == -1)
            {
                OutResult = 0;
                return true;
            }
            OutResult = Lhs % Rhs;
            return true;

        case EIrpOpcode::IrpRemUn:
            /* 无符号取余，检查除零 */
            if (Rhs == 0)
            {
                return false;
            }
            OutResult = static_cast<int64_t>(static_cast<uint64_t>(Lhs) % static_cast<uint64_t>(Rhs));
            return true;

        case EIrpOpcode::IrpAnd:
            OutResult = Lhs & Rhs;
            return true;

        case EIrpOpcode::IrpOr:
            OutResult = Lhs | Rhs;
            return true;

        case EIrpOpcode::IrpXor:
            OutResult = Lhs ^ Rhs;
            return true;

        case EIrpOpcode::IrpShl:
            OutResult = Lhs << (Rhs & 63);
            return true;

        case EIrpOpcode::IrpShr:
            OutResult = Lhs >> (Rhs & 63);
            return true;

        case EIrpOpcode::IrpShrUn:
            OutResult = static_cast<int64_t>(static_cast<uint64_t>(Lhs) >> (Rhs & 63));
            return true;

        case EIrpOpcode::IrpEq:
            OutResult = (Lhs == Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpNe:
            OutResult = (Lhs != Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpGt:
            OutResult = (Lhs > Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpGtUn:
            OutResult = (static_cast<uint64_t>(Lhs) > static_cast<uint64_t>(Rhs)) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpGe:
            OutResult = (Lhs >= Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpGeUn:
            OutResult = (static_cast<uint64_t>(Lhs) >= static_cast<uint64_t>(Rhs)) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpLt:
            OutResult = (Lhs < Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpLtUn:
            OutResult = (static_cast<uint64_t>(Lhs) < static_cast<uint64_t>(Rhs)) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpLe:
            OutResult = (Lhs <= Rhs) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpLeUn:
            OutResult = (static_cast<uint64_t>(Lhs) <= static_cast<uint64_t>(Rhs)) ? 1 : 0;
            return true;

        case EIrpOpcode::IrpAddOvf:
        {
            /* 带溢出检查的加法 */
            int64_t Result = Lhs + Rhs;
            /* 检查溢出：同号相加结果异号则溢出 */
            if ((Lhs > 0 && Rhs > 0 && Result < 0) || (Lhs < 0 && Rhs < 0 && Result >= 0))
            {
                return false;
            }
            OutResult = Result;
            return true;
        }

        case EIrpOpcode::IrpSubOvf:
        {
            /* 带溢出检查的减法 */
            int64_t Result = Lhs - Rhs;
            /* 检查溢出：正减负得负，或负减正得正 */
            if ((Rhs > 0 && Lhs < std::numeric_limits<int64_t>::min() + Rhs)
                || (Rhs < 0 && Lhs > std::numeric_limits<int64_t>::max() + Rhs))
            {
                return false;
            }
            OutResult = Result;
            return true;
        }

        case EIrpOpcode::IrpMulOvf:
        {
            /* 带溢出检查的乘法 */
            if (Lhs > 0)
            {
                if (Rhs > 0)
                {
                    if (Lhs > std::numeric_limits<int64_t>::max() / Rhs)
                    {
                        return false;
                    }
                }
                else
                {
                    if (Rhs < std::numeric_limits<int64_t>::min() / Lhs)
                    {
                        return false;
                    }
                }
            }
            else
            {
                if (Rhs > 0)
                {
                    if (Lhs < std::numeric_limits<int64_t>::min() / Rhs)
                    {
                        return false;
                    }
                }
                else
                {
                    if (Lhs != 0 && Rhs < std::numeric_limits<int64_t>::max() / Lhs)
                    {
                        return false;
                    }
                }
            }
            OutResult = Lhs * Rhs;
            return true;
        }

        default:
            return false;
        }
    }

    /**
     * 求值二元浮点常量表达式
     */
    bool FIrOptimizer::EvaluateBinaryConstFloat(EIrpOpcode Op, double Lhs, double Rhs, EIrpStackType Type, double& OutResult)
    {
        switch (Op)
        {
        case EIrpOpcode::IrpAdd:
            OutResult = Lhs + Rhs;
            return true;

        case EIrpOpcode::IrpSub:
            OutResult = Lhs - Rhs;
            return true;

        case EIrpOpcode::IrpMul:
            OutResult = Lhs * Rhs;
            return true;

        case EIrpOpcode::IrpDiv:
            /* 浮点除法允许除零（产生 inf/nan） */
            OutResult = Lhs / Rhs;
            return true;

        case EIrpOpcode::IrpRem:
            /* 浮点取余 */
            OutResult = std::fmod(Lhs, Rhs);
            return true;

        case EIrpOpcode::IrpEq:
            OutResult = (Lhs == Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpNe:
            OutResult = (Lhs != Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpGt:
            OutResult = (Lhs > Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpGtUn:
            /* 浮点无符号比较退化为有符号比较 */
            OutResult = (Lhs > Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpGe:
            OutResult = (Lhs >= Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpGeUn:
            OutResult = (Lhs >= Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpLt:
            OutResult = (Lhs < Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpLtUn:
            OutResult = (Lhs < Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpLe:
            OutResult = (Lhs <= Rhs) ? 1.0 : 0.0;
            return true;

        case EIrpOpcode::IrpLeUn:
            OutResult = (Lhs <= Rhs) ? 1.0 : 0.0;
            return true;

        default:
            return false;
        }
    }

} // namespace ir2cpp
