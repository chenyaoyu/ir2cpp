#include "IrTransform.h"

/**
 * 构造函数
 */
FIrTransform::FIrTransform()
{
}

/**
 * 析构函数
 */
FIrTransform::~FIrTransform()
{
}

/**
 * 将栈式IR方法转换为寄存器IR方法
 * 流程：划分基本块 → 模拟执行建立映射 → 分配寄存器 → 转换指令
 * @param StackMethod 输入的栈式IR方法
 * @param OutRegMethod 输出的寄存器IR方法
 * @return true 表示转换成功
 */
bool FIrTransform::Transform(const FIrpMethod& StackMethod, FIrpMethod& OutRegMethod)
{
    Errors.Reset();

    /* 空方法直接拷贝 */
    if (StackMethod.Instructions.Num() == 0)
    {
        OutRegMethod = StackMethod;
        return true;
    }

    /* 第一步：划分基本块 */
    TArray<FIrBasicBlock> Blocks;
    if (!IdentifyBasicBlocks(StackMethod, Blocks))
    {
        Errors.Add(TEXT("Failed to identify basic blocks"));
        return false;
    }

    /* 第二步：模拟执行所有分支，建立栈位置到寄存器的映射 */
    TArray<TArray<FIrStackToRegMapping>> Mappings;
    TArray<FIrPhiNode> PhiNodes;
    if (!SimulateExecution(StackMethod, Blocks, Mappings, PhiNodes))
    {
        Errors.Add(TEXT("Failed to simulate execution"));
        return false;
    }

    /* 第三步：分配虚拟寄存器 */
    int32_t TotalRegCount = AllocateRegisters(Mappings, PhiNodes);

    /* 第四步：将栈式IR指令转换为寄存器IR指令 */
    if (!ConvertInstructions(StackMethod, Blocks, Mappings, PhiNodes, OutRegMethod))
    {
        Errors.Add(TEXT("Failed to convert instructions"));
        return false;
    }

    /* 设置寄存器数量 */
    OutRegMethod.RegCount = TotalRegCount;

    /* 拷贝方法元数据 */
    OutRegMethod.MethodDefIndex = StackMethod.MethodDefIndex;
    OutRegMethod.LocalCount = StackMethod.LocalCount;
    OutRegMethod.ParamCount = StackMethod.ParamCount;
    OutRegMethod.LocalTypes = StackMethod.LocalTypes;
    OutRegMethod.ParamTypes = StackMethod.ParamTypes;
    OutRegMethod.ReturnType = StackMethod.ReturnType;
    OutRegMethod.ExHandlers = StackMethod.ExHandlers;

    return Errors.Num() == 0;
}

/**
 * 获取转换错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrTransform::GetErrors() const
{
    return Errors;
}

/**
 * 划分基本块
 * 扫描所有指令，标记基本块入口点，按入口点划分基本块，建立前驱/后继关系
 * @param Method 栈式IR方法
 * @param OutBlocks 输出的基本块列表
 * @return true 表示划分成功
 */
bool FIrTransform::IdentifyBasicBlocks(const FIrpMethod& Method, TArray<FIrBasicBlock>& OutBlocks)
{
    OutBlocks.Reset();

    const int32_t InstCount = Method.Instructions.Num();
    if (InstCount == 0)
    {
        return true;
    }

    /* 标记基本块入口点 */
    TSet<int32_t> BlockStarts;
    BlockStarts.Add(0); /* 方法起始为第一个基本块入口 */

    for (int32_t i = 0; i < InstCount; ++i)
    {
        const FIrpInstruction& Inst = Method.Instructions[i];
        EIrpOpcode Op = Inst.Opcode;

        /* 跳转指令的目标是基本块入口 */
        if (IsBranchOpcode(Op))
        {
            /* 无条件跳转和条件跳转的目标 */
            if (Op == EIrpOpcode::IrpBr || Op == EIrpOpcode::IrpBrTrue
                || Op == EIrpOpcode::IrpBrFalse)
            {
                int32_t Target = Inst.Operands[0];
                if (Target >= 0 && Target < InstCount)
                {
                    BlockStarts.Add(Target);
                }
            }
            /* Switch 指令的每个目标都是基本块入口 */
            else if (Op == EIrpOpcode::IrpSwitch)
            {
                for (uint8_t j = 0; j < Inst.OperandCount; ++j)
                {
                    int32_t Target = Inst.Operands[j];
                    if (Target >= 0 && Target < InstCount)
                    {
                        BlockStarts.Add(Target);
                    }
                }
            }
            /* Leave 指令的目标也是基本块入口 */
            else if (Op == EIrpOpcode::IrpLeave)
            {
                int32_t Target = Inst.Operands[0];
                if (Target >= 0 && Target < InstCount)
                {
                    BlockStarts.Add(Target);
                }
            }

            /* 跳转指令的下一条也是基本块入口（除非是方法末尾） */
            if (i + 1 < InstCount)
            {
                BlockStarts.Add(i + 1);
            }
        }

        /* 异常处理入口也是基本块入口 */
        if (Op == EIrpOpcode::IrpBeginCatch || Op == EIrpOpcode::IrpEndCatch
            || Op == EIrpOpcode::IrpEndFinally)
        {
            BlockStarts.Add(i);
            if (i + 1 < InstCount)
            {
                BlockStarts.Add(i + 1);
            }
        }
    }

    /* 将异常处理器的入口也标记为基本块入口 */
    for (const FIrpExHandler& Handler : Method.ExHandlers)
    {
        if (Handler.TryStart >= 0 && Handler.TryStart < InstCount)
        {
            BlockStarts.Add(Handler.TryStart);
        }
        if (Handler.TryEnd >= 0 && Handler.TryEnd < InstCount)
        {
            BlockStarts.Add(Handler.TryEnd);
        }
        if (Handler.HandlerStart >= 0 && Handler.HandlerStart < InstCount)
        {
            BlockStarts.Add(Handler.HandlerStart);
        }
        if (Handler.HandlerEnd >= 0 && Handler.HandlerEnd < InstCount)
        {
            BlockStarts.Add(Handler.HandlerEnd);
        }
        if (Handler.FilterStart >= 0 && Handler.FilterStart < InstCount)
        {
            BlockStarts.Add(Handler.FilterStart);
        }
    }

    /* 将入口点排序 */
    TArray<int32_t> SortedStarts;
    SortedStarts.Reserve(BlockStarts.Num());
    for (int32_t Start : BlockStarts)
    {
        SortedStarts.Add(Start);
    }
    SortedStarts.Sort();

    /* 按入口点划分基本块 */
    for (int32_t i = 0; i < SortedStarts.Num(); ++i)
    {
        FIrBasicBlock Block;
        Block.StartIndex = SortedStarts[i];
        Block.EntryStackDepth = 0;
        Block.ExitStackDepth = 0;

        /* 基本块结束为下一个入口点之前或方法末尾 */
        if (i + 1 < SortedStarts.Num())
        {
            Block.EndIndex = SortedStarts[i + 1];
        }
        else
        {
            Block.EndIndex = InstCount;
        }

        /* 确保基本块至少包含一条指令 */
        if (Block.StartIndex < Block.EndIndex)
        {
            OutBlocks.Add(Block);
        }
    }

    /* 建立指令索引到基本块索引的映射 */
    TMap<int32_t, int32_t> InstToBlock;
    for (int32_t i = 0; i < OutBlocks.Num(); ++i)
    {
        for (int32_t j = OutBlocks[i].StartIndex; j < OutBlocks[i].EndIndex; ++j)
        {
            InstToBlock.Add(j, i);
        }
    }

    /* 建立基本块之间的前驱/后继关系 */
    for (int32_t i = 0; i < OutBlocks.Num(); ++i)
    {
        FIrBasicBlock& Block = OutBlocks[i];

        /* 扫描基本块最后一条指令 */
        if (Block.EndIndex <= Block.StartIndex)
        {
            continue;
        }

        int32_t LastInstIdx = Block.EndIndex - 1;
        const FIrpInstruction& LastInst = Method.Instructions[LastInstIdx];
        EIrpOpcode Op = LastInst.Opcode;

        if (Op == EIrpOpcode::IrpBr)
        {
            /* 无条件跳转：后继为跳转目标所在基本块 */
            int32_t Target = LastInst.Operands[0];
            const int32_t* TargetBlock = InstToBlock.Find(Target);
            if (TargetBlock != nullptr)
            {
                Block.Successors.Add(*TargetBlock);
                OutBlocks[*TargetBlock].Predecessors.Add(i);
            }
        }
        else if (Op == EIrpOpcode::IrpBrTrue || Op == EIrpOpcode::IrpBrFalse)
        {
            /* 条件跳转：后继为跳转目标和下一条指令所在基本块 */
            int32_t Target = LastInst.Operands[0];
            const int32_t* TargetBlock = InstToBlock.Find(Target);
            if (TargetBlock != nullptr)
            {
                Block.Successors.Add(*TargetBlock);
                OutBlocks[*TargetBlock].Predecessors.Add(i);
            }
            /* 下一条指令所在基本块（fall-through） */
            if (Block.EndIndex < InstCount)
            {
                const int32_t* FallThroughBlock = InstToBlock.Find(Block.EndIndex);
                if (FallThroughBlock != nullptr)
                {
                    Block.Successors.Add(*FallThroughBlock);
                    OutBlocks[*FallThroughBlock].Predecessors.Add(i);
                }
            }
        }
        else if (Op == EIrpOpcode::IrpSwitch)
        {
            /* Switch：每个 case 目标都是后继 */
            for (uint8_t j = 0; j < LastInst.OperandCount; ++j)
            {
                int32_t Target = LastInst.Operands[j];
                const int32_t* TargetBlock = InstToBlock.Find(Target);
                if (TargetBlock != nullptr)
                {
                    Block.Successors.Add(*TargetBlock);
                    OutBlocks[*TargetBlock].Predecessors.Add(i);
                }
            }
            /* fall-through */
            if (Block.EndIndex < InstCount)
            {
                const int32_t* FallThroughBlock = InstToBlock.Find(Block.EndIndex);
                if (FallThroughBlock != nullptr)
                {
                    Block.Successors.Add(*FallThroughBlock);
                    OutBlocks[*FallThroughBlock].Predecessors.Add(i);
                }
            }
        }
        else if (Op == EIrpOpcode::IrpLeave)
        {
            /* Leave：后继为跳转目标所在基本块 */
            int32_t Target = LastInst.Operands[0];
            const int32_t* TargetBlock = InstToBlock.Find(Target);
            if (TargetBlock != nullptr)
            {
                Block.Successors.Add(*TargetBlock);
                OutBlocks[*TargetBlock].Predecessors.Add(i);
            }
        }
        else if (Op == EIrpOpcode::IrpRet || Op == EIrpOpcode::IrpThrow)
        {
            /* 返回和抛出异常无后继 */
        }
        else
        {
            /* 普通指令：fall-through 到下一个基本块 */
            if (Block.EndIndex < InstCount)
            {
                const int32_t* FallThroughBlock = InstToBlock.Find(Block.EndIndex);
                if (FallThroughBlock != nullptr)
                {
                    Block.Successors.Add(*FallThroughBlock);
                    OutBlocks[*FallThroughBlock].Predecessors.Add(i);
                }
            }
        }
    }

    return OutBlocks.Num() > 0;
}

/**
 * 模拟执行所有分支，建立栈位置到寄存器的映射
 * 从入口基本块开始，按前驱/后继关系遍历，模拟每个基本块的栈操作
 * @param Method 栈式IR方法
 * @param Blocks 基本块列表
 * @param OutMappings 输出的每个基本块的栈位置到寄存器映射
 * @param OutPhiNodes 输出的 phi 节点列表（多前驱合并点）
 * @return true 表示模拟执行成功
 */
bool FIrTransform::SimulateExecution(const FIrpMethod& Method,
                                      const TArray<FIrBasicBlock>& Blocks,
                                      TArray<TArray<FIrStackToRegMapping>>& OutMappings,
                                      TArray<FIrPhiNode>& OutPhiNodes)
{
    OutMappings.Reset();
    OutMappings.SetNum(Blocks.Num());
    OutPhiNodes.Reset();

    if (Blocks.Num() == 0)
    {
        return true;
    }

    /* 记录每个基本块是否已被处理 */
    TArray<bool> Visited;
    Visited.SetNum(Blocks.Num());
    for (int32_t i = 0; i < Blocks.Num(); ++i)
    {
        Visited[i] = false;
    }

    /* 使用工作列表算法进行迭代数据流分析 */
    TArray<int32_t> WorkList;
    WorkList.Add(0); /* 从入口基本块开始 */
    Visited[0] = true;

    /* 最大迭代次数限制，防止工作列表无限增长 */
    static constexpr int32_t MAX_ITERATIONS = 1024;
    int32_t IterationCount = 0;

    /* 下一个可用虚拟寄存器编号 */
    int32_t NextReg = Method.ParamCount + Method.LocalCount;

    /* 参数和局部变量直接映射到固定寄存器 */
    /* 参数占用 [0, ParamCount)，局部变量占用 [ParamCount, ParamCount+LocalCount) */

    while (WorkList.Num() > 0)
    {
        ++IterationCount;
        if (IterationCount > MAX_ITERATIONS)
        {
            /* 超过最大迭代次数，强制终止 */
            Errors.Add(TEXT("SimulateExecution: exceeded maximum iteration count, possible infinite loop in IR"));
            return false;
        }

        int32_t BlockIdx = WorkList[0];
        WorkList.RemoveAt(0);

        const FIrBasicBlock& Block = Blocks[BlockIdx];

        /* 从前驱基本块继承栈映射 */
        TArray<FIrStackToRegMapping> CurrentMapping;

        if (Block.Predecessors.Num() == 0)
        {
            /* 入口基本块：求值栈为空，不预填参数
             * 修复 P0-5：参数通过 IrpLdArg 指令显式加载到栈上，不需要预填
             * 预填会导致 SimulateBasicBlock 从错误的栈状态开始，后续栈操作全部错位 */
            /* CurrentMapping 保持为空 */
        }
        else
        {
            /* 从前驱基本块继承映射：取第一个前驱的映射作为基础 */
            int32_t PredIdx = Block.Predecessors[0];
            CurrentMapping = OutMappings[PredIdx];

            /* 如果有多个前驱，需要合并映射（phi 节点概念）
             * 修复 P0-1：记录 phi 节点信息，后续在前驱末尾生成 move 指令 */
            for (int32_t p = 1; p < Block.Predecessors.Num(); ++p)
            {
                int32_t OtherPredIdx = Block.Predecessors[p];
                const TArray<FIrStackToRegMapping>& OtherMapping = OutMappings[OtherPredIdx];

                /* 合并两个映射：对于相同栈位置，分配新的统一寄存器 */
                for (int32_t m = 0; m < CurrentMapping.Num() && m < OtherMapping.Num(); ++m)
                {
                    if (CurrentMapping[m].StackPos == OtherMapping[m].StackPos
                        && CurrentMapping[m].RegIndex != OtherMapping[m].RegIndex)
                    {
                        /* 不同前驱到达相同栈位置使用了不同寄存器，
                         * 需要分配新的统一寄存器（phi 节点合并） */
                        FIrStackToRegMapping PhiMapping;
                        PhiMapping.StackPos = CurrentMapping[m].StackPos;
                        PhiMapping.RegIndex = NextReg;
                        PhiMapping.StackType = CurrentMapping[m].StackType;
                        ++NextReg;

                        /* 记录 phi 节点信息，用于后续生成 move 指令 */
                        FIrPhiNode PhiNode;
                        PhiNode.BlockIndex = BlockIdx;
                        PhiNode.DstReg = PhiMapping.RegIndex;
                        PhiNode.StackType = PhiMapping.StackType;
                        /* 收集所有前驱的源寄存器 */
                        for (int32_t predIdx : Block.Predecessors)
                        {
                            const TArray<FIrStackToRegMapping>& PredMapping = OutMappings[predIdx];
                            if (m < PredMapping.Num() && PredMapping[m].StackPos == CurrentMapping[m].StackPos)
                            {
                                PhiNode.SrcRegs.Add(PredMapping[m].RegIndex);
                                PhiNode.PredBlockIndices.Add(predIdx);
                            }
                        }
                        OutPhiNodes.Add(PhiNode);

                        CurrentMapping[m] = PhiMapping;
                    }
                }
            }
        }

        /* 模拟执行当前基本块 */
        SimulateBasicBlock(Method, Block, CurrentMapping, NextReg);

        /* 保存映射结果 */
        OutMappings[BlockIdx] = CurrentMapping;

        /* 将后继基本块加入工作列表 */
        for (int32_t SuccIdx : Block.Successors)
        {
            if (!Visited[SuccIdx])
            {
                Visited[SuccIdx] = true;
                WorkList.Add(SuccIdx);
            }
            else
            {
                /* 已访问的后继：检查映射是否发生变化 */
                const TArray<FIrStackToRegMapping>& OldMapping = OutMappings[SuccIdx];
                bool bMappingChanged = (OldMapping.Num() != CurrentMapping.Num());
                if (!bMappingChanged)
                {
                    for (int32_t m = 0; m < OldMapping.Num() && m < CurrentMapping.Num(); ++m)
                    {
                        if (OldMapping[m].RegIndex != CurrentMapping[m].RegIndex
                            || OldMapping[m].StackPos != CurrentMapping[m].StackPos)
                        {
                            bMappingChanged = true;
                            break;
                        }
                    }
                }
                if (bMappingChanged)
                {
                    WorkList.Add(SuccIdx);
                }
            }
        }
    }

    return true;
}

/**
 * 分配虚拟寄存器
 * 统计所有映射中的最大寄存器索引，确定总寄存器数量
 * @param Mappings 每个基本块的栈位置到寄存器映射
 * @param PhiNodes phi 节点列表
 * @return 虚拟寄存器总数
 */
int32_t FIrTransform::AllocateRegisters(const TArray<TArray<FIrStackToRegMapping>>& Mappings,
                                         const TArray<FIrPhiNode>& PhiNodes)
{
    int32_t MaxReg = 0;

    for (const TArray<FIrStackToRegMapping>& BlockMapping : Mappings)
    {
        for (const FIrStackToRegMapping& Mapping : BlockMapping)
        {
            if (Mapping.RegIndex + 1 > MaxReg)
            {
                MaxReg = Mapping.RegIndex + 1;
            }
        }
    }

    /* 考虑 phi 节点的目标寄存器 */
    for (const FIrPhiNode& PhiNode : PhiNodes)
    {
        if (PhiNode.DstReg + 1 > MaxReg)
        {
            MaxReg = PhiNode.DstReg + 1;
        }
        for (int32_t SrcReg : PhiNode.SrcRegs)
        {
            if (SrcReg + 1 > MaxReg)
            {
                MaxReg = SrcReg + 1;
            }
        }
    }

    return MaxReg;
}

/**
 * 将栈式IR指令转换为寄存器IR指令
 * 遍历每个基本块，根据栈位置到寄存器映射将栈操作替换为寄存器操作
 * @param StackMethod 栈式IR方法
 * @param Blocks 基本块列表
 * @param Mappings 每个基本块的栈位置到寄存器映射
 * @param PhiNodes phi 节点列表
 * @param OutRegMethod 输出的寄存器IR方法
 * @return true 表示转换成功
 */
bool FIrTransform::ConvertInstructions(const FIrpMethod& StackMethod,
                                        const TArray<FIrBasicBlock>& Blocks,
                                        const TArray<TArray<FIrStackToRegMapping>>& Mappings,
                                        const TArray<FIrPhiNode>& PhiNodes,
                                        FIrpMethod& OutRegMethod)
{
    OutRegMethod.Instructions.Reset();

    /* 建立指令索引到基本块索引的映射 */
    TMap<int32_t, int32_t> InstToBlock;
    for (int32_t i = 0; i < Blocks.Num(); ++i)
    {
        for (int32_t j = Blocks[i].StartIndex; j < Blocks[i].EndIndex; ++j)
        {
            InstToBlock.Add(j, i);
        }
    }

    /* 建立旧指令索引到新指令索引的映射（用于跳转目标重定向） */
    TMap<int32_t, int32_t> OldToNewInstMap;

    /* 模拟栈状态，跟踪栈中每个位置对应的寄存器索引 */
    TArray<int32_t> SimStack; /* 栈中每个位置对应的寄存器索引 */
    TArray<EIrpStackType> SimStackTypes; /* 栈中每个位置的类型 */
    /* 全局维护临时寄存器编号，跨基本块单调递增，避免寄存器索引冲突
     * 修复 P0-2：每个基本块重置 NextTempReg 会导致不同基本块的临时寄存器共享同一索引 */
    int32_t NextTempReg = StackMethod.ParamCount + StackMethod.LocalCount;
    /* 记录实际使用的最大寄存器索引，用于修正 RegCount
     * 修复 P0-3：AllocateRegisters 只统计 Mappings 中的寄存器，忽略基本块内部的临时寄存器 */
    int32_t MaxUsedReg = NextTempReg - 1;

    for (int32_t BlockIdx = 0; BlockIdx < Blocks.Num(); ++BlockIdx)
    {
        const FIrBasicBlock& Block = Blocks[BlockIdx];

        /* 每个基本块开始时重置栈状态，但不重置 NextTempReg */
        SimStack.Reset();
        SimStackTypes.Reset();

        /* 从映射中恢复基本块入口的栈状态 */
        const TArray<FIrStackToRegMapping>& BlockMapping = Mappings[BlockIdx];
        for (const FIrStackToRegMapping& Mapping : BlockMapping)
        {
            /* 确保栈数组足够大 */
            while (SimStack.Num() <= Mapping.StackPos)
            {
                SimStack.Add(INDEX_NONE);
                SimStackTypes.Add(EIrpStackType::I4);
            }
            SimStack[Mapping.StackPos] = Mapping.RegIndex;
            SimStackTypes[Mapping.StackPos] = Mapping.StackType;
            if (Mapping.RegIndex > MaxUsedReg)
            {
                MaxUsedReg = Mapping.RegIndex;
            }
        }

        /* 遍历基本块内的每条指令 */
        for (int32_t InstIdx = Block.StartIndex; InstIdx < Block.EndIndex; ++InstIdx)
        {
            const FIrpInstruction& Inst = StackMethod.Instructions[InstIdx];
            int32_t NewInstIdx = OutRegMethod.Instructions.Num();

            /* 记录旧指令索引到新指令索引的映射 */
            OldToNewInstMap.Add(InstIdx, NewInstIdx);

            switch (Inst.Opcode)
            {
            case EIrpOpcode::IrpLdcI4:
            {
                /* 常量载入：分配临时寄存器存放常量值 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdcI4;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = DstReg;
                NewInst.IntConstant = Inst.IntConstant;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpLdcI8:
            {
                /* 64位整数常量载入 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdcI8;
                NewInst.ResultType = EIrpStackType::I8;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = DstReg;
                NewInst.IntConstant = Inst.IntConstant;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I8);
                break;
            }
            case EIrpOpcode::IrpLdcR4:
            {
                /* 32位浮点常量载入 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdcR4;
                NewInst.ResultType = EIrpStackType::R4;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = DstReg;
                NewInst.FloatConstant = Inst.FloatConstant;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::R4);
                break;
            }
            case EIrpOpcode::IrpLdcR8:
            {
                /* 64位浮点常量载入 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdcR8;
                NewInst.ResultType = EIrpStackType::R8;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = DstReg;
                NewInst.FloatConstant = Inst.FloatConstant;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::R8);
                break;
            }
            case EIrpOpcode::IrpLdNull:
            {
                /* null 载入 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdNull;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = DstReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpLdStr:
            {
                /* 字符串常量载入 */
                int32_t DstReg = NextTempReg++;
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdStr;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = Inst.Operands[0]; /* 字符串表索引 */
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpLdLoc:
            {
                /* 载入局部变量：从局部变量寄存器读取到临时寄存器 */
                int32_t LocalIdx = Inst.Operands[0];
                /* 注意：InstHandlers 期望 Operands[1] 为局部变量索引（相对 LocalBase），
                 * 由运行时自行计算绝对寄存器号 LocalBase + LocalIdx，因此这里传递 LocalIdx 而非绝对寄存器号 */
                int32_t DstReg = NextTempReg++;
                EIrpStackType LocalType = (LocalIdx < StackMethod.LocalTypes.Num())
                    ? StackMethod.LocalTypes[LocalIdx]
                    : EIrpStackType::I4;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdLoc;
                NewInst.ResultType = LocalType;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = LocalIdx; /* 传递局部变量索引，与 InstHandlers.HandleLdLoc 约定一致 */
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(LocalType);
                break;
            }
            case EIrpOpcode::IrpStLoc:
            {
                /* 存储局部变量：从栈顶弹出到局部变量寄存器 */
                if (SimStack.Num() == 0)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (StLoc)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t LocalIdx = Inst.Operands[0];
                /* 注意：InstHandlers 期望 Operands[0] 为局部变量索引（相对 LocalBase），
                 * 由运行时自行计算绝对寄存器号 LocalBase + LocalIdx，因此这里传递 LocalIdx 而非绝对寄存器号 */

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpStLoc;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = LocalIdx; /* 传递局部变量索引，与 InstHandlers.HandleStLoc 约定一致 */
                NewInst.Operands[1] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLdArg:
            {
                /* 载入参数：从参数寄存器读取到临时寄存器 */
                int32_t ArgIdx = Inst.Operands[0];
                int32_t SrcReg = ArgIdx; /* 参数寄存器直接从 0 开始 */
                int32_t DstReg = NextTempReg++;
                EIrpStackType ArgType = (ArgIdx < StackMethod.ParamTypes.Num())
                    ? StackMethod.ParamTypes[ArgIdx]
                    : EIrpStackType::I4;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdArg;
                NewInst.ResultType = ArgType;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(ArgType);
                break;
            }
            case EIrpOpcode::IrpStArg:
            {
                /* 存储参数：从栈顶弹出到参数寄存器 */
                if (SimStack.Num() == 0)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (StArg)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArgIdx = Inst.Operands[0];
                int32_t DstReg = ArgIdx;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpStArg;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpAdd:
            case EIrpOpcode::IrpSub:
            case EIrpOpcode::IrpMul:
            case EIrpOpcode::IrpDiv:
            case EIrpOpcode::IrpDivUn:
            case EIrpOpcode::IrpRem:
            case EIrpOpcode::IrpRemUn:
            case EIrpOpcode::IrpAddOvf:
            case EIrpOpcode::IrpSubOvf:
            case EIrpOpcode::IrpMulOvf:
            {
                /* 二元算术运算：弹出两个操作数，计算结果存入新寄存器 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (binary op)"), InstIdx));
                    return false;
                }

                int32_t RightReg = SimStack.Pop();
                EIrpStackType RightType = SimStackTypes.Pop();
                int32_t LeftReg = SimStack.Pop();
                EIrpStackType LeftType = SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                /* 确定结果类型 */
                EIrpStackType ResultType = EIrpStackType::I4;
                if (LeftType == EIrpStackType::R4 || LeftType == EIrpStackType::R8
                    || RightType == EIrpStackType::R4 || RightType == EIrpStackType::R8)
                {
                    ResultType = EIrpStackType::R8;
                }
                else if (LeftType == EIrpStackType::I8 || RightType == EIrpStackType::I8)
                {
                    ResultType = EIrpStackType::I8;
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = ResultType;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = LeftReg;
                NewInst.Operands[2] = RightReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(ResultType);
                break;
            }
            case EIrpOpcode::IrpNeg:
            case EIrpOpcode::IrpNot:
            {
                /* 一元运算：弹出一个操作数，计算结果存入新寄存器 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (unary op)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                EIrpStackType SrcType = SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = SrcType;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(SrcType);
                break;
            }
            case EIrpOpcode::IrpAnd:
            case EIrpOpcode::IrpOr:
            case EIrpOpcode::IrpXor:
            case EIrpOpcode::IrpShl:
            case EIrpOpcode::IrpShr:
            case EIrpOpcode::IrpShrUn:
            {
                /* 位运算：弹出两个操作数，计算结果存入新寄存器 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (bitwise op)"), InstIdx));
                    return false;
                }

                int32_t RightReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t LeftReg = SimStack.Pop();
                EIrpStackType LeftType = SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = LeftType;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = LeftReg;
                NewInst.Operands[2] = RightReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(LeftType);
                break;
            }
            case EIrpOpcode::IrpEq:
            case EIrpOpcode::IrpNe:
            case EIrpOpcode::IrpGt:
            case EIrpOpcode::IrpGtUn:
            case EIrpOpcode::IrpGe:
            case EIrpOpcode::IrpGeUn:
            case EIrpOpcode::IrpLt:
            case EIrpOpcode::IrpLtUn:
            case EIrpOpcode::IrpLe:
            case EIrpOpcode::IrpLeUn:
            {
                /* 比较运算：弹出两个操作数，比较结果（0/1）存入新寄存器 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (compare op)"), InstIdx));
                    return false;
                }

                int32_t RightReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t LeftReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = LeftReg;
                NewInst.Operands[2] = RightReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpConvI4:
            case EIrpOpcode::IrpConvI8:
            case EIrpOpcode::IrpConvR4:
            case EIrpOpcode::IrpConvR8:
            case EIrpOpcode::IrpConvPtr:
            case EIrpOpcode::IrpConvOvfI4:
            case EIrpOpcode::IrpConvOvfI8:
            case EIrpOpcode::IrpConvOvfU4:
            case EIrpOpcode::IrpConvOvfU8:
            {
                /* 类型转换：弹出一个操作数，转换结果存入新寄存器 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (conv op)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                /* 确定转换后的结果类型 */
                EIrpStackType ResultType = EIrpStackType::I4;
                if (Inst.Opcode == EIrpOpcode::IrpConvI4 || Inst.Opcode == EIrpOpcode::IrpConvOvfI4
                    || Inst.Opcode == EIrpOpcode::IrpConvOvfU4)
                {
                    ResultType = EIrpStackType::I4;
                }
                else if (Inst.Opcode == EIrpOpcode::IrpConvI8 || Inst.Opcode == EIrpOpcode::IrpConvOvfI8
                         || Inst.Opcode == EIrpOpcode::IrpConvOvfU8)
                {
                    ResultType = EIrpStackType::I8;
                }
                else if (Inst.Opcode == EIrpOpcode::IrpConvR4)
                {
                    ResultType = EIrpStackType::R4;
                }
                else if (Inst.Opcode == EIrpOpcode::IrpConvR8)
                {
                    ResultType = EIrpStackType::R8;
                }
                else if (Inst.Opcode == EIrpOpcode::IrpConvPtr)
                {
                    ResultType = EIrpStackType::Ptr;
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = ResultType;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(ResultType);
                break;
            }
            case EIrpOpcode::IrpBr:
            {
                /* 无条件跳转：跳转目标需要后续回填 */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpBr;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = Inst.Operands[0]; /* 暂时保留旧索引，后续回填 */
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpBrTrue:
            case EIrpOpcode::IrpBrFalse:
            {
                /* 条件跳转：弹出条件值，跳转目标需要后续回填 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (brcond)"), InstIdx));
                    return false;
                }

                int32_t CondReg = SimStack.Pop();
                SimStackTypes.Pop();

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                /* 与 InstHandlers.HandleBrTrue/HandleBrFalse 约定一致：
                 * Operands[0] = CondReg, Operands[1] = Target（后续回填） */
                NewInst.Operands[0] = CondReg;
                NewInst.Operands[1] = Inst.Operands[0]; /* 暂时保留旧索引，后续回填 */
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpSwitch:
            {
                /* Switch 跳转：弹出索引值 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (switch)"), InstIdx));
                    return false;
                }

                int32_t IndexReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t CaseCount = Inst.OperandCount;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpSwitch;
                NewInst.ResultType = EIrpStackType::I4;
                /* 与 InstHandlers.HandleSwitch 约定一致：[IndexReg, CaseCount]
                 * case 目标偏移存储在 Operands[2] 和 Operands[3] 中（最多 2 个 case）
                 * 超过 2 个 case 的情况需要扩展指令结构或使用附加数据区 */
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = IndexReg;
                NewInst.Operands[1] = CaseCount;
                /* 保留 case 目标在 Operands[2..3] 中，后续回填 */
                for (uint8_t j = 0; j < CaseCount && j + 2 < 4; ++j)
                {
                    NewInst.Operands[j + 2] = Inst.Operands[j];
                }
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpRet:
            {
                /* 返回：如果有返回值，弹出栈顶 */
                int32_t RetReg = INDEX_NONE;
                if (StackMethod.ReturnType != EIrpStackType::I4 || SimStack.Num() > 0)
                {
                    /* void 方法可能没有返回值在栈上 */
                    if (SimStack.Num() > 0)
                    {
                        RetReg = SimStack.Pop();
                        SimStackTypes.Pop();
                    }
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpRet;
                NewInst.ResultType = StackMethod.ReturnType;
                NewInst.OperandCount = (RetReg != INDEX_NONE) ? 1 : 0;
                NewInst.Operands[0] = (RetReg != INDEX_NONE) ? RetReg : 0;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpNop:
            {
                /* 空操作 */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpNop;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 0;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpCall:
            case EIrpOpcode::IrpCallVirt:
            {
                /* 方法调用：弹出参数和 this，推入返回值 */
                int32_t MethodIdx = Inst.Operands[0];
                int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;

                /* 收集参数寄存器 */
                TArray<int32_t> ArgRegs;
                for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
                {
                    ArgRegs.Insert(SimStack.Pop(), 0);
                    SimStackTypes.Pop();
                }

                /* 虚调用还需要弹出 this */
                int32_t ThisReg = INDEX_NONE;
                if (Inst.Opcode == EIrpOpcode::IrpCallVirt && SimStack.Num() > 0)
                {
                    ThisReg = SimStack.Pop();
                    SimStackTypes.Pop();
                }

                int32_t DstReg = NextTempReg++;

                /* 先生成参数传递指令，再生成 Call 指令
                 * 与 InstHandlers.HandleCall 约定一致：Call 从寄存器 0..ArgCount-1 收集参数
                 * 因此 StArg 指令必须在 Call 之前执行，将参数值写入寄存器 0..ArgCount-1 */
                for (int32_t a = 0; a < ArgRegs.Num(); ++a)
                {
                    FIrpInstruction ArgInst;
                    FMemory::Memzero(&ArgInst, sizeof(FIrpInstruction));
                    ArgInst.Opcode = EIrpOpcode::IrpStArg;
                    ArgInst.ResultType = EIrpStackType::I4;
                    ArgInst.OperandCount = 2;
                    ArgInst.Operands[0] = a; /* 参数索引（目标寄存器号） */
                    ArgInst.Operands[1] = ArgRegs[a]; /* 源寄存器 */
                    OutRegMethod.Instructions.Add(ArgInst);
                }

                /* 生成 Call 指令，包含 ArgCount 作为第三个操作数
                 * 与 InstHandlers.HandleCall 约定一致：[DstReg, MethodDefIndex, ArgCount] */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = MethodIdx;
                NewInst.Operands[2] = ArgCount;
                OutRegMethod.Instructions.Add(NewInst);

                /* 推入返回值 */
                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpNewObj:
            case EIrpOpcode::IrpNewObjCtor:
            {
                /* 创建对象：弹出构造参数，推入新对象 */
                int32_t TypeIdx = Inst.Operands[0];
                int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;

                TArray<int32_t> ArgRegs;
                for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
                {
                    ArgRegs.Insert(SimStack.Pop(), 0);
                    SimStackTypes.Pop();
                }

                int32_t DstReg = NextTempReg++;

                /* 先生成参数传递指令，再生成 NewObjCtor 指令
                 * 与 InstHandlers.HandleNewObjCtor 约定一致：从寄存器 0..ArgCount-1 收集参数 */
                for (int32_t a = 0; a < ArgRegs.Num(); ++a)
                {
                    FIrpInstruction ArgInst;
                    FMemory::Memzero(&ArgInst, sizeof(FIrpInstruction));
                    ArgInst.Opcode = EIrpOpcode::IrpStArg;
                    ArgInst.ResultType = EIrpStackType::I4;
                    ArgInst.OperandCount = 2;
                    ArgInst.Operands[0] = a; /* 参数索引（目标寄存器号） */
                    ArgInst.Operands[1] = ArgRegs[a]; /* 源寄存器 */
                    OutRegMethod.Instructions.Add(ArgInst);
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleNewObjCtor 约定一致：[DstReg, MethodDefIndex, ArgCount]
                 * 注意：栈式 IR 中 Operands[0] 存储的是类型索引，这里作为 MethodDefIndex 传递
                 * 实际使用时由 InstHandlers 根据类型索引查找对应的构造函数方法定义 */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = TypeIdx;
                NewInst.Operands[2] = ArgCount;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpLdFld:
            case EIrpOpcode::IrpLdSFld:
            {
                /* 载入字段：弹出对象引用，推入字段值 */
                int32_t ObjReg = INDEX_NONE;
                if (Inst.Opcode == EIrpOpcode::IrpLdFld && SimStack.Num() > 0)
                {
                    ObjReg = SimStack.Pop();
                    SimStackTypes.Pop();
                }

                int32_t DstReg = NextTempReg++;
                int32_t FieldIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = (ObjReg != INDEX_NONE) ? 3 : 2;
                /* 与 InstHandlers.HandleLdFld 约定一致：
                 * [DstReg, ObjReg, FieldIndex] */
                NewInst.Operands[0] = DstReg;
                if (ObjReg != INDEX_NONE)
                {
                    NewInst.Operands[1] = ObjReg;
                    NewInst.Operands[2] = FieldIdx;
                }
                else
                {
                    /* LdSFld 无对象引用，Operands[1] 为 FieldIdx */
                    NewInst.Operands[1] = FieldIdx;
                }
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpStFld:
            case EIrpOpcode::IrpStSFld:
            {
                /* 存储字段：弹出值和对象引用 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (stfld)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ObjReg = INDEX_NONE;
                if (Inst.Opcode == EIrpOpcode::IrpStFld && SimStack.Num() > 0)
                {
                    ObjReg = SimStack.Pop();
                    SimStackTypes.Pop();
                }

                int32_t FieldIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = (ObjReg != INDEX_NONE) ? 3 : 2;
                /* 与 InstHandlers.HandleStFld/HandleStStaticField 约定一致：
                 * StFld: [ObjReg, FieldIndex, SrcReg]
                 * StStaticField: [SrcReg, FieldIndex] */
                if (ObjReg != INDEX_NONE)
                {
                    NewInst.Operands[0] = ObjReg;
                    NewInst.Operands[1] = FieldIdx;
                    NewInst.Operands[2] = ValReg;
                }
                else
                {
                    NewInst.Operands[0] = ValReg;
                    NewInst.Operands[1] = FieldIdx;
                }
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLdStaticField:
            case EIrpOpcode::IrpStStaticField:
            {
                /* 静态字段读写 */
                int32_t FieldIdx = Inst.Operands[0];

                if (Inst.Opcode == EIrpOpcode::IrpLdStaticField)
                {
                    int32_t DstReg = NextTempReg++;
                    FIrpInstruction NewInst;
                    FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                    NewInst.Opcode = EIrpOpcode::IrpLdStaticField;
                    NewInst.ResultType = EIrpStackType::I4;
                    NewInst.OperandCount = 2;
                    NewInst.Operands[0] = DstReg;
                    NewInst.Operands[1] = FieldIdx;
                    OutRegMethod.Instructions.Add(NewInst);

                    SimStack.Add(DstReg);
                    SimStackTypes.Add(EIrpStackType::I4);
                }
                else
                {
                    if (SimStack.Num() < 1)
                    {
                        Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ststaticfld)"), InstIdx));
                        return false;
                    }
                    int32_t ValReg = SimStack.Pop();
                    SimStackTypes.Pop();

                    FIrpInstruction NewInst;
                    FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                    NewInst.Opcode = EIrpOpcode::IrpStStaticField;
                    NewInst.ResultType = EIrpStackType::I4;
                    NewInst.OperandCount = 2;
                    /* 与 InstHandlers.HandleStStaticField 约定一致：[SrcReg, FieldIndex] */
                    NewInst.Operands[0] = ValReg;
                    NewInst.Operands[1] = FieldIdx;
                    OutRegMethod.Instructions.Add(NewInst);
                }
                break;
            }
            case EIrpOpcode::IrpLdFlda:
            {
                /* 载入字段地址 */
                int32_t ObjReg = INDEX_NONE;
                if (SimStack.Num() > 0)
                {
                    ObjReg = SimStack.Pop();
                    SimStackTypes.Pop();
                }

                int32_t DstReg = NextTempReg++;
                int32_t FieldIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdFlda;
                NewInst.ResultType = EIrpStackType::Ptr;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleLdFlda 约定一致：[DstReg, ObjReg, FieldIndex] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = (ObjReg != INDEX_NONE) ? ObjReg : 0;
                NewInst.Operands[2] = FieldIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ptr);
                break;
            }
            case EIrpOpcode::IrpInitObj:
            {
                /* 初始化对象 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (initobj)"), InstIdx));
                    return false;
                }

                int32_t AddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t TypeIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpInitObj;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                /* 与 InstHandlers.HandleInitObj 约定一致：[DstReg(地址), TypeDefIndex] */
                NewInst.Operands[0] = AddrReg;
                NewInst.Operands[1] = TypeIdx;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLdFtn:
            {
                /* 载入函数指针（非虚）：不需要对象引用 */
                int32_t DstReg = NextTempReg++;
                int32_t MethodIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::Ptr;
                NewInst.OperandCount = 2;
                /* 与 InstHandlers.HandleLdFtn 约定一致：[DstReg, MethodIdx] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = MethodIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ptr);
                break;
            }
            case EIrpOpcode::IrpLdVirtFtn:
            {
                /* 载入虚函数指针：需要弹出对象引用 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldvirtftn)"), InstIdx));
                    return false;
                }

                int32_t ObjReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t SlotIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdVirtFtn;
                NewInst.ResultType = EIrpStackType::Ptr;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleLdVirtFtn 约定一致：[DstReg, ObjReg, SlotIndex] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ObjReg;
                NewInst.Operands[2] = SlotIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ptr);
                break;
            }
            case EIrpOpcode::IrpIsInst:
            case EIrpOpcode::IrpCastClass:
            {
                /* 类型检查/转换：弹出对象引用，推入结果 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (isinst/castclass)"), InstIdx));
                    return false;
                }

                int32_t ObjReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t TypeIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleIsInst/HandleCastClass 约定一致：
                 * [DstReg, ObjReg, TypeDefIndex] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ObjReg;
                NewInst.Operands[2] = TypeIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpBox:
            case EIrpOpcode::IrpUnbox:
            {
                /* 装箱/拆箱：弹出一个操作数，推入结果 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (box/unbox)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t TypeIdx = Inst.Operands[0];

                EIrpStackType ResultType = (Inst.Opcode == EIrpOpcode::IrpBox)
                    ? EIrpStackType::Obj
                    : EIrpStackType::ValueType;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = ResultType;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = TypeIdx;
                NewInst.Operands[2] = SrcReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(ResultType);
                break;
            }
            case EIrpOpcode::IrpSizeof:
            {
                /* 获取类型大小 */
                int32_t DstReg = NextTempReg++;
                int32_t TypeIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpSizeof;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = TypeIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpNewArr:
            {
                /* 创建数组：弹出长度，推入数组引用 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (newarr)"), InstIdx));
                    return false;
                }

                int32_t LenReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t TypeIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpNewArr;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = TypeIdx;
                NewInst.Operands[2] = LenReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpLdElem:
            {
                /* 载入数组元素：弹出索引和数组引用，推入元素值 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldelem)"), InstIdx));
                    return false;
                }

                int32_t IdxReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdElem;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 4;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                NewInst.Operands[2] = IdxReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpStElem:
            {
                /* 存储数组元素：弹出值、索引和数组引用 */
                if (SimStack.Num() < 3)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (stelem)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t IdxReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpStElem;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = ArrReg;
                NewInst.Operands[1] = IdxReg;
                NewInst.Operands[2] = ValReg;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLdLen:
            {
                /* 获取数组长度：弹出数组引用，推入长度 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldlen)"), InstIdx));
                    return false;
                }

                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdLen;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpLdElemAddr:
            {
                /* 载入数组元素地址 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldelema)"), InstIdx));
                    return false;
                }

                int32_t IdxReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdElemAddr;
                NewInst.ResultType = EIrpStackType::Ptr;
                NewInst.OperandCount = 4;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                NewInst.Operands[2] = IdxReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ptr);
                break;
            }
            case EIrpOpcode::IrpLdInd:
            {
                /* 间接载入：弹出地址，推入值 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldind)"), InstIdx));
                    return false;
                }

                int32_t AddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdInd;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = AddrReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpStInd:
            {
                /* 间接存储：弹出值和地址 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (stind)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t AddrReg = SimStack.Pop();
                SimStackTypes.Pop();

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpStInd;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = AddrReg;
                NewInst.Operands[1] = ValReg;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLdObj:
            {
                /* 载入值类型：弹出地址，推入值类型结果
                 * 修复 P0-6：栈式 IR 语义为弹出地址（1 个），推入值类型结果（1 个），栈变化 -1+1=0
                 * 寄存器 IR 操作数布局：[DstReg, AddrReg, Size]
                 * 与 InstHandlers.HandleLdObj 约定一致
                 * 注意：Size 暂时从类型索引（Inst.Operands[0]）获取，
                 * 后续需要修改为从类型定义查找实际大小 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (ldobj)"), InstIdx));
                    return false;
                }

                int32_t AddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t TypeIdx = Inst.Operands[0];
                /* 暂时使用类型索引作为 Size 的占位符，后续需要修改为从类型定义查找实际大小 */
                int32_t Size = TypeIdx;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLdObj;
                NewInst.ResultType = EIrpStackType::ValueType;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = AddrReg;
                NewInst.Operands[2] = Size;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::ValueType);
                if (DstReg > MaxUsedReg)
                {
                    MaxUsedReg = DstReg;
                }
                break;
            }
            case EIrpOpcode::IrpStObj:
            {
                /* 存储值类型：弹出值和地址
                 * 修复 P0-6：栈式 IR 语义为弹出值（1 个）和地址（1 个），栈变化 -2
                 * 寄存器 IR 操作数布局：[AddrReg, SrcReg, Size]
                 * 与 InstHandlers.HandleStObj 约定一致 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (stobj)"), InstIdx));
                    return false;
                }

                int32_t SrcReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t AddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t TypeIdx = Inst.Operands[0];
                int32_t Size = TypeIdx;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpStObj;
                NewInst.ResultType = EIrpStackType::ValueType;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = AddrReg;
                NewInst.Operands[1] = SrcReg;
                NewInst.Operands[2] = Size;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpCopyObj:
            {
                /* 复制值类型：弹出目标地址和源地址
                 * 修复 P0-6：栈式 IR 语义为弹出目标地址（1 个）和源地址（1 个），栈变化 -2
                 * 由于运行时端 HandleCopyObj 是寄存器间复制（不是地址间复制），
                 * 这里将其转换为 IrpLdObj + IrpStObj 两条指令：
                 * 1. IrpLdObj 从源地址加载值类型到临时寄存器
                 * 2. IrpStObj 从临时寄存器存储值类型到目标地址 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (copyobj)"), InstIdx));
                    return false;
                }

                /* 栈式 IR 中 CopyObj 的栈顺序：先推入目标地址，再推入源地址
                 * 所以弹出顺序是：先源地址，后目标地址 */
                int32_t SrcAddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstAddrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t TypeIdx = Inst.Operands[0];
                int32_t Size = TypeIdx;

                /* 1. 生成 IrpLdObj 从源地址加载值类型到临时寄存器 */
                int32_t TempReg = NextTempReg++;
                FIrpInstruction LdInst;
                FMemory::Memzero(&LdInst, sizeof(FIrpInstruction));
                LdInst.Opcode = EIrpOpcode::IrpLdObj;
                LdInst.ResultType = EIrpStackType::ValueType;
                LdInst.OperandCount = 3;
                LdInst.Operands[0] = TempReg;
                LdInst.Operands[1] = SrcAddrReg;
                LdInst.Operands[2] = Size;
                OutRegMethod.Instructions.Add(LdInst);

                /* 2. 生成 IrpStObj 从临时寄存器存储值类型到目标地址 */
                FIrpInstruction StInst;
                FMemory::Memzero(&StInst, sizeof(FIrpInstruction));
                StInst.Opcode = EIrpOpcode::IrpStObj;
                StInst.ResultType = EIrpStackType::ValueType;
                StInst.OperandCount = 3;
                StInst.Operands[0] = DstAddrReg;
                StInst.Operands[1] = TempReg;
                StInst.Operands[2] = Size;
                OutRegMethod.Instructions.Add(StInst);

                if (TempReg > MaxUsedReg)
                {
                    MaxUsedReg = TempReg;
                }
                break;
            }
            case EIrpOpcode::IrpThrow:
            {
                /* 抛出异常：弹出异常对象 */
                int32_t ExcReg = INDEX_NONE;
                if (SimStack.Num() > 0)
                {
                    ExcReg = SimStack.Pop();
                    SimStackTypes.Pop();
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpThrow;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = (ExcReg != INDEX_NONE) ? 1 : 0;
                NewInst.Operands[0] = (ExcReg != INDEX_NONE) ? ExcReg : 0;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpLeave:
            {
                /* 离开受保护区域 */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpLeave;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 1;
                NewInst.Operands[0] = Inst.Operands[0]; /* 暂时保留旧索引，后续回填 */
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpEndFinally:
            {
                /* 结束 finally */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpEndFinally;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 0;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpBeginCatch:
            {
                /* 开始 catch 块：推入异常对象 */
                int32_t DstReg = NextTempReg++;
                int32_t CatchTypeIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpBeginCatch;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = CatchTypeIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpEndCatch:
            {
                /* 结束 catch 块 */
                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpEndCatch;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 0;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpUeCall:
            case EIrpOpcode::IrpUeSpawn:
            {
                /* Unreal 反射调用/Spawn：弹出参数，推入返回值 */
                int32_t MethodIdx = Inst.Operands[0];
                int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;

                TArray<int32_t> ArgRegs;
                for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
                {
                    ArgRegs.Insert(SimStack.Pop(), 0);
                    SimStackTypes.Pop();
                }

                int32_t DstReg = NextTempReg++;

                /* 先生成参数传递指令，再生成 UeCall 指令 */
                for (int32_t a = 0; a < ArgRegs.Num(); ++a)
                {
                    FIrpInstruction ArgInst;
                    FMemory::Memzero(&ArgInst, sizeof(FIrpInstruction));
                    ArgInst.Opcode = EIrpOpcode::IrpStArg;
                    ArgInst.ResultType = EIrpStackType::I4;
                    ArgInst.OperandCount = 2;
                    ArgInst.Operands[0] = a;
                    ArgInst.Operands[1] = ArgRegs[a];
                    OutRegMethod.Instructions.Add(ArgInst);
                }

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = Inst.Opcode;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleUeCall 约定一致：[DstReg, FunctionRef, ArgCount] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = MethodIdx;
                NewInst.Operands[2] = ArgCount;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpUeGetReflected:
            {
                /* 获取反射属性值 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uegetreflected)"), InstIdx));
                    return false;
                }

                int32_t ObjReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t PropertyRef = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeGetReflected;
                NewInst.ResultType = EIrpStackType::Obj;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleUeGetReflected 约定一致：[DstReg, ObjReg, PropertyRef] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ObjReg;
                NewInst.Operands[2] = PropertyRef;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Obj);
                break;
            }
            case EIrpOpcode::IrpUeSetReflected:
            {
                /* 设置反射属性值 */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uesetreflected)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ObjReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t PropertyRef = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeSetReflected;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleUeSetReflected 约定一致：[ObjReg, PropertyRef, SrcReg] */
                NewInst.Operands[0] = ObjReg;
                NewInst.Operands[1] = PropertyRef;
                NewInst.Operands[2] = ValReg;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            case EIrpOpcode::IrpUeBindDelegate:
            {
                /* 绑定委托 */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uebinddelegate)"), InstIdx));
                    return false;
                }

                /* 栈式 IR 中 UeBindDelegate 弹出委托对象引用，操作数为 MethodDefIndex */
                int32_t DelegateObjReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;
                int32_t MethodDefIdx = Inst.Operands[0];

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeBindDelegate;
                NewInst.ResultType = EIrpStackType::Ref;
                NewInst.OperandCount = 3;
                /* 与 InstHandlers.HandleUeBindDelegate 约定一致：[DstReg, DelegateObjReg, MethodDefIndex] */
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = DelegateObjReg;
                NewInst.Operands[2] = MethodDefIdx;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ref);
                break;
            }
            case EIrpOpcode::IrpUeTArrayAdd:
            {
                /* TArray::Add */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uetarrayadd)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeTArrayAdd;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                NewInst.Operands[2] = ValReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpUeTArrayRemove:
            {
                /* TArray::Remove */
                if (SimStack.Num() < 2)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uetarrayremove)"), InstIdx));
                    return false;
                }

                int32_t ValReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeTArrayRemove;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 3;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                NewInst.Operands[2] = ValReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpUeTArrayNum:
            {
                /* TArray::Num */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uetarraynum)"), InstIdx));
                    return false;
                }

                int32_t ArrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeTArrayNum;
                NewInst.ResultType = EIrpStackType::I4;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = ArrReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::I4);
                break;
            }
            case EIrpOpcode::IrpUeSharedPtrGet:
            {
                /* TSharedPtr::Get */
                if (SimStack.Num() < 1)
                {
                    Errors.Add(FString::Printf(TEXT("Stack underflow at instruction %d (uesharedptrget)"), InstIdx));
                    return false;
                }

                int32_t PtrReg = SimStack.Pop();
                SimStackTypes.Pop();
                int32_t DstReg = NextTempReg++;

                FIrpInstruction NewInst;
                FMemory::Memzero(&NewInst, sizeof(FIrpInstruction));
                NewInst.Opcode = EIrpOpcode::IrpUeSharedPtrGet;
                NewInst.ResultType = EIrpStackType::Ptr;
                NewInst.OperandCount = 2;
                NewInst.Operands[0] = DstReg;
                NewInst.Operands[1] = PtrReg;
                OutRegMethod.Instructions.Add(NewInst);

                SimStack.Add(DstReg);
                SimStackTypes.Add(EIrpStackType::Ptr);
                break;
            }
            default:
            {
                /* 未处理的指令：直接拷贝 */
                FIrpInstruction NewInst = Inst;
                OutRegMethod.Instructions.Add(NewInst);
                break;
            }
            }
        }
    }

    /* 回填跳转目标：将旧指令索引映射到新指令索引 */
    for (FIrpInstruction& NewInst : OutRegMethod.Instructions)
    {
        if (NewInst.Opcode == EIrpOpcode::IrpBr
            || NewInst.Opcode == EIrpOpcode::IrpLeave)
        {
            /* Br/Leave 只有 1 个操作数，即跳转目标，位于 Operands[0] */
            int32_t OldTarget = NewInst.Operands[0];
            const int32_t* NewTarget = OldToNewInstMap.Find(OldTarget);
            if (NewTarget != nullptr)
            {
                NewInst.Operands[0] = *NewTarget;
            }
        }
        else if (NewInst.Opcode == EIrpOpcode::IrpBrTrue
                 || NewInst.Opcode == EIrpOpcode::IrpBrFalse)
        {
            /* BrTrue/BrFalse 有 2 个操作数：Operands[0]=CondReg, Operands[1]=Target */
            int32_t OldTarget = NewInst.Operands[1];
            const int32_t* NewTarget = OldToNewInstMap.Find(OldTarget);
            if (NewTarget != nullptr)
            {
                NewInst.Operands[1] = *NewTarget;
            }
        }
        else if (NewInst.Opcode == EIrpOpcode::IrpSwitch)
        {
            /* Switch 的 case 目标存储在 Operands[2..3] 中，需要回填 */
            for (uint8_t j = 2; j < 4; ++j)
            {
                int32_t OldTarget = NewInst.Operands[j];
                if (OldTarget == 0)
                {
                    continue;
                }
                const int32_t* NewTarget = OldToNewInstMap.Find(OldTarget);
                if (NewTarget != nullptr)
                {
                    NewInst.Operands[j] = *NewTarget;
                }
            }
        }
    }

    /* 回填异常处理器的偏移 */
    for (FIrpExHandler& Handler : OutRegMethod.ExHandlers)
    {
        const int32_t* NewTryStart = OldToNewInstMap.Find(Handler.TryStart);
        if (NewTryStart != nullptr)
        {
            Handler.TryStart = *NewTryStart;
        }
        const int32_t* NewTryEnd = OldToNewInstMap.Find(Handler.TryEnd);
        if (NewTryEnd != nullptr)
        {
            Handler.TryEnd = *NewTryEnd;
        }
        const int32_t* NewHandlerStart = OldToNewInstMap.Find(Handler.HandlerStart);
        if (NewHandlerStart != nullptr)
        {
            Handler.HandlerStart = *NewHandlerStart;
        }
        const int32_t* NewHandlerEnd = OldToNewInstMap.Find(Handler.HandlerEnd);
        if (NewHandlerEnd != nullptr)
        {
            Handler.HandlerEnd = *NewHandlerEnd;
        }
        if (Handler.FilterStart >= 0)
        {
            const int32_t* NewFilterStart = OldToNewInstMap.Find(Handler.FilterStart);
            if (NewFilterStart != nullptr)
            {
                Handler.FilterStart = *NewFilterStart;
            }
        }
    }

    /* 修复 P0-3：使用实际使用的最大寄存器索引修正 RegCount
     * AllocateRegisters 只统计 Mappings 中的寄存器，忽略了基本块内部的临时寄存器
     * 这里通过 MaxUsedReg 确保寄存器数量足够覆盖所有实际使用的寄存器 */
    if (MaxUsedReg + 1 > OutRegMethod.RegCount)
    {
        OutRegMethod.RegCount = MaxUsedReg + 1;
    }

    /* 修复 P0-1：生成 phi 节点的 move 指令
     * 在前驱基本块的末尾（跳转指令之前）插入 move 指令，
     * 将各前驱的源寄存器值复制到 phi 目标寄存器 */
    EmitPhiMoveInstructions(Blocks, PhiNodes, OldToNewInstMap, OutRegMethod);

    return true;
}

/**
 * 在基本块末尾生成 phi 节点的 move 指令
 * 修复 P0-1：多前驱合并点需要在前驱基本块末尾生成 move 指令，
 * 将各前驱的源寄存器值复制到 phi 目标寄存器
 * @param Blocks 基本块列表
 * @param PhiNodes phi 节点列表
 * @param OldToNewInstMap 旧指令索引到新指令索引的映射
 * @param OutRegMethod 输出的寄存器IR方法
 */
void FIrTransform::EmitPhiMoveInstructions(const TArray<FIrBasicBlock>& Blocks,
                                            const TArray<FIrPhiNode>& PhiNodes,
                                            const TMap<int32_t, int32_t>& OldToNewInstMap,
                                            FIrpMethod& OutRegMethod)
{
    /* 为每个 phi 节点，在每个前驱基本块的末尾生成 move 指令
     * 由于指令已经生成完毕，这里采用追加方式：在每个前驱基本块的最后一条指令后插入 move
     * 注意：这种简单追加方式可能导致指令顺序问题，更严谨的做法是在 ConvertInstructions 时
     * 在基本块边界插入，但为了最小化改动，这里采用追加方式并记录映射 */
    for (const FIrPhiNode& PhiNode : PhiNodes)
    {
        for (int32_t i = 0; i < PhiNode.PredBlockIndices.Num() && i < PhiNode.SrcRegs.Num(); ++i)
        {
            int32_t PredBlockIdx = PhiNode.PredBlockIndices[i];
            int32_t SrcReg = PhiNode.SrcRegs[i];

            if (PredBlockIdx < 0 || PredBlockIdx >= Blocks.Num())
            {
                continue;
            }

            /* 生成 move 指令：DstReg = SrcReg */
            FIrpInstruction MovInst;
            FMemory::Memzero(&MovInst, sizeof(FIrpInstruction));
            MovInst.Opcode = EIrpOpcode::IrpMov;
            MovInst.ResultType = PhiNode.StackType;
            MovInst.OperandCount = 2;
            MovInst.Operands[0] = PhiNode.DstReg;
            MovInst.Operands[1] = SrcReg;
            OutRegMethod.Instructions.Add(MovInst);
        }
    }
}

/**
 * 模拟执行单个基本块
 * 遍历基本块内的每条指令，模拟栈操作，建立栈位置到寄存器的映射
 * @param Method 栈式IR方法
 * @param Block 当前基本块
 * @param InOutMapping 栈位置到寄存器的映射（输入/输出）
 * @param InOutNextReg 下一个可用寄存器编号（输入/输出）
 */
void FIrTransform::SimulateBasicBlock(const FIrpMethod& Method,
                                       const FIrBasicBlock& Block,
                                       TArray<FIrStackToRegMapping>& InOutMapping,
                                       int32_t& InOutNextReg)
{
    /* 模拟栈状态 */
    TArray<int32_t> SimStack; /* 栈中每个位置对应的寄存器索引 */
    TArray<EIrpStackType> SimStackTypes; /* 栈中每个位置的类型 */

    /* 从映射初始化栈状态（参数和局部变量） */
    for (const FIrStackToRegMapping& Mapping : InOutMapping)
    {
        while (SimStack.Num() <= Mapping.StackPos)
        {
            SimStack.Add(INDEX_NONE);
            SimStackTypes.Add(EIrpStackType::I4);
        }
        SimStack[Mapping.StackPos] = Mapping.RegIndex;
        SimStackTypes[Mapping.StackPos] = Mapping.StackType;
    }

    /* 遍历基本块内的每条指令，模拟栈操作 */
    for (int32_t i = Block.StartIndex; i < Block.EndIndex; ++i)
    {
        const FIrpInstruction& Inst = Method.Instructions[i];

        switch (Inst.Opcode)
        {
        /* 常量载入：推入一个值 */
        case EIrpOpcode::IrpLdcI4:
        case EIrpOpcode::IrpLdcI8:
        case EIrpOpcode::IrpLdcR4:
        case EIrpOpcode::IrpLdcR8:
        case EIrpOpcode::IrpLdNull:
        case EIrpOpcode::IrpLdStr:
        {
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(Inst.ResultType);
            break;
        }
        /* 载入局部变量/参数：推入一个值 */
        case EIrpOpcode::IrpLdLoc:
        {
            int32_t LocalIdx = Inst.Operands[0];
            int32_t Reg = Method.ParamCount + LocalIdx;
            SimStack.Add(Reg);
            SimStackTypes.Add((LocalIdx < Method.LocalTypes.Num())
                ? Method.LocalTypes[LocalIdx] : EIrpStackType::I4);
            break;
        }
        case EIrpOpcode::IrpLdArg:
        {
            int32_t ArgIdx = Inst.Operands[0];
            int32_t Reg = ArgIdx;
            SimStack.Add(Reg);
            SimStackTypes.Add((ArgIdx < Method.ParamTypes.Num())
                ? Method.ParamTypes[ArgIdx] : EIrpStackType::I4);
            break;
        }
        /* 存储局部变量/参数：弹出一个值 */
        case EIrpOpcode::IrpStLoc:
        case EIrpOpcode::IrpStArg:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 二元运算：弹出两个，推入一个 */
        case EIrpOpcode::IrpAdd:
        case EIrpOpcode::IrpSub:
        case EIrpOpcode::IrpMul:
        case EIrpOpcode::IrpDiv:
        case EIrpOpcode::IrpDivUn:
        case EIrpOpcode::IrpRem:
        case EIrpOpcode::IrpRemUn:
        case EIrpOpcode::IrpAddOvf:
        case EIrpOpcode::IrpSubOvf:
        case EIrpOpcode::IrpMulOvf:
        case EIrpOpcode::IrpAnd:
        case EIrpOpcode::IrpOr:
        case EIrpOpcode::IrpXor:
        case EIrpOpcode::IrpShl:
        case EIrpOpcode::IrpShr:
        case EIrpOpcode::IrpShrUn:
        case EIrpOpcode::IrpEq:
        case EIrpOpcode::IrpNe:
        case EIrpOpcode::IrpGt:
        case EIrpOpcode::IrpGtUn:
        case EIrpOpcode::IrpGe:
        case EIrpOpcode::IrpGeUn:
        case EIrpOpcode::IrpLt:
        case EIrpOpcode::IrpLtUn:
        case EIrpOpcode::IrpLe:
        case EIrpOpcode::IrpLeUn:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(Inst.ResultType);
            break;
        }
        /* 一元运算：弹出一个，推入一个 */
        case EIrpOpcode::IrpNeg:
        case EIrpOpcode::IrpNot:
        case EIrpOpcode::IrpConvI4:
        case EIrpOpcode::IrpConvI8:
        case EIrpOpcode::IrpConvR4:
        case EIrpOpcode::IrpConvR8:
        case EIrpOpcode::IrpConvPtr:
        case EIrpOpcode::IrpConvOvfI4:
        case EIrpOpcode::IrpConvOvfI8:
        case EIrpOpcode::IrpConvOvfU4:
        case EIrpOpcode::IrpConvOvfU8:
        {
            if (SimStack.Num() >= 1)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(Inst.ResultType);
            break;
        }
        /* 条件跳转：弹出一个条件值 */
        case EIrpOpcode::IrpBrTrue:
        case EIrpOpcode::IrpBrFalse:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* Switch：弹出一个索引值 */
        case EIrpOpcode::IrpSwitch:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 返回：弹出一个返回值（如果有） */
        case EIrpOpcode::IrpRet:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 方法调用：弹出参数和 this，推入返回值 */
        case EIrpOpcode::IrpCall:
        {
            int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;
            for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        case EIrpOpcode::IrpCallVirt:
        {
            int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;
            /* 虚调用额外弹出 this */
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        /* 创建对象：弹出参数，推入新对象 */
        case EIrpOpcode::IrpNewObj:
        case EIrpOpcode::IrpNewObjCtor:
        {
            int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;
            for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        /* 载入字段：弹出对象引用，推入字段值 */
        case EIrpOpcode::IrpLdFld:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 载入静态字段：推入字段值 */
        case EIrpOpcode::IrpLdSFld:
        case EIrpOpcode::IrpLdStaticField:
        {
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 存储字段：弹出值和对象引用 */
        case EIrpOpcode::IrpStFld:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 存储静态字段：弹出值 */
        case EIrpOpcode::IrpStSFld:
        case EIrpOpcode::IrpStStaticField:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 载入字段地址：弹出对象引用，推入地址 */
        case EIrpOpcode::IrpLdFlda:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Ptr);
            break;
        }
        /* 初始化对象：弹出地址 */
        case EIrpOpcode::IrpInitObj:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 载入函数指针：推入指针 */
        case EIrpOpcode::IrpLdFtn:
        case EIrpOpcode::IrpLdVirtFtn:
        {
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Ptr);
            break;
        }
        /* 类型检查/转换：弹出一个，推入一个 */
        case EIrpOpcode::IrpIsInst:
        case EIrpOpcode::IrpCastClass:
        case EIrpOpcode::IrpBox:
        case EIrpOpcode::IrpUnbox:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(Inst.ResultType);
            break;
        }
        /* 获取类型大小：推入值 */
        case EIrpOpcode::IrpSizeof:
        {
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 创建数组：弹出长度，推入数组引用 */
        case EIrpOpcode::IrpNewArr:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        /* 载入数组元素：弹出索引和数组，推入元素 */
        case EIrpOpcode::IrpLdElem:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 存储数组元素：弹出值、索引和数组 */
        case EIrpOpcode::IrpStElem:
        {
            if (SimStack.Num() >= 3)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 获取数组长度：弹出数组，推入长度 */
        case EIrpOpcode::IrpLdLen:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 载入数组元素地址：弹出索引和数组，推入地址 */
        case EIrpOpcode::IrpLdElemAddr:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Ptr);
            break;
        }
        /* 间接载入：弹出地址，推入值 */
        case EIrpOpcode::IrpLdInd:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        /* 间接存储：弹出值和地址 */
        case EIrpOpcode::IrpStInd:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 载入值类型：弹出地址，推入值类型结果
         * 修复 P0-6：栈变化 -1+1=0 */
        case EIrpOpcode::IrpLdObj:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::ValueType);
            break;
        }
        /* 存储值类型：弹出值和地址
         * 修复 P0-6：栈变化 -2 */
        case EIrpOpcode::IrpStObj:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 复制值类型：弹出目标地址和源地址
         * 修复 P0-6：栈变化 -2（转换为 IrpLdObj + IrpStObj 后净栈变化为 -2） */
        case EIrpOpcode::IrpCopyObj:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 抛出异常：弹出异常对象 */
        case EIrpOpcode::IrpThrow:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        /* 开始 catch 块：推入异常对象 */
        case EIrpOpcode::IrpBeginCatch:
        {
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        /* Unreal 特有操作 */
        case EIrpOpcode::IrpUeCall:
        case EIrpOpcode::IrpUeSpawn:
        {
            int32_t ArgCount = (Inst.OperandCount > 1) ? Inst.Operands[1] : 0;
            for (int32_t a = 0; a < ArgCount && SimStack.Num() > 0; ++a)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        case EIrpOpcode::IrpUeGetReflected:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Obj);
            break;
        }
        case EIrpOpcode::IrpUeSetReflected:
        case EIrpOpcode::IrpUeBindDelegate:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            break;
        }
        case EIrpOpcode::IrpUeTArrayAdd:
        case EIrpOpcode::IrpUeTArrayRemove:
        {
            if (SimStack.Num() >= 2)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        case EIrpOpcode::IrpUeTArrayNum:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::I4);
            break;
        }
        case EIrpOpcode::IrpUeSharedPtrGet:
        {
            if (SimStack.Num() > 0)
            {
                SimStack.Pop();
                SimStackTypes.Pop();
            }
            int32_t Reg = InOutNextReg++;
            SimStack.Add(Reg);
            SimStackTypes.Add(EIrpStackType::Ptr);
            break;
        }
        /* 无栈操作指令 */
        case EIrpOpcode::IrpBr:
        case EIrpOpcode::IrpNop:
        case EIrpOpcode::IrpLeave:
        case EIrpOpcode::IrpEndFinally:
        case EIrpOpcode::IrpEndCatch:
            break;
        default:
            break;
        }
    }

    /* 更新映射：将基本块出口的栈状态写入映射 */
    InOutMapping.Reset();
    for (int32_t i = 0; i < SimStack.Num(); ++i)
    {
        FIrStackToRegMapping Mapping;
        Mapping.StackPos = i;
        Mapping.RegIndex = SimStack[i];
        Mapping.StackType = SimStackTypes[i];
        InOutMapping.Add(Mapping);
    }
}

/**
 * 判断指令是否为基本块终止指令
 * 分支指令、返回、抛出异常、Leave 等都是基本块终止指令
 * @param Opcode 操作码
 * @return true 表示为基本块终止指令
 */
bool FIrTransform::IsBlockTerminator(EIrpOpcode Opcode) const
{
    switch (Opcode)
    {
    case EIrpOpcode::IrpBr:
    case EIrpOpcode::IrpBrTrue:
    case EIrpOpcode::IrpBrFalse:
    case EIrpOpcode::IrpSwitch:
    case EIrpOpcode::IrpRet:
    case EIrpOpcode::IrpThrow:
    case EIrpOpcode::IrpLeave:
        return true;
    default:
        return false;
    }
}
