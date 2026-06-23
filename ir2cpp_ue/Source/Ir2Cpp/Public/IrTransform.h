#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"
#include "IrStackType.h"
#include "IrOpcodes.h"

/**
 * 基本块，包含连续的指令序列（无内部分支）
 */
struct FIrBasicBlock
{
    /** 基本块起始指令索引 */
    int32_t StartIndex;
    /** 基本块结束指令索引（不含） */
    int32_t EndIndex;
    /** 后继基本块索引列表 */
    TArray<int32_t> Successors;
    /** 前驱基本块索引列表 */
    TArray<int32_t> Predecessors;
    /** 基本块入口栈深度 */
    int32_t EntryStackDepth;
    /** 基本块出口栈深度 */
    int32_t ExitStackDepth;
};

/**
 * 栈位置到寄存器映射项
 */
struct FIrStackToRegMapping
{
    /** 栈深度位置 */
    int32_t StackPos;
    /** 分配的虚拟寄存器索引 */
    int32_t RegIndex;
    /** 栈类型 */
    EIrpStackType StackType;
};

/**
 * Phi 节点信息，记录多前驱合并点的寄存器来源
 * 修复 P0-1：多前驱 phi 节点合并需要在前驱基本块末尾生成 move 指令
 */
struct FIrPhiNode
{
    /** 合并点所在的基本块索引 */
    int32_t BlockIndex;
    /** Phi 合并后的目标寄存器索引 */
    int32_t DstReg;
    /** 各前驱基本块中对应的源寄存器索引 */
    TArray<int32_t> SrcRegs;
    /** 各前驱基本块索引 */
    TArray<int32_t> PredBlockIndices;
    /** 栈类型 */
    EIrpStackType StackType;
};

/**
 * 寄存器IR转换结果
 */
struct FIrTransformResult
{
    /** 转换后的寄存器IR方法 */
    FIrpMethod Method;
    /** 基本块列表 */
    TArray<FIrBasicBlock> BasicBlocks;
    /** 虚拟寄存器数量 */
    int32_t TotalRegCount;
};

/**
 * 栈IR→寄存器IR转换器
 * 参考 HybridCLR HiTransform：基本块划分 + 模拟执行所有分支 + 消除栈操作分配虚拟寄存器
 */
class IR2CPP_API FIrTransform
{
public:
    FIrTransform();
    ~FIrTransform();

    /** 将栈式IR方法转换为寄存器IR方法 */
    bool Transform(const FIrpMethod& StackMethod, FIrpMethod& OutRegMethod);

    /** 获取转换错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 划分基本块 */
    bool IdentifyBasicBlocks(const FIrpMethod& Method, TArray<FIrBasicBlock>& OutBlocks);

    /** 模拟执行所有分支，建立栈位置到寄存器的映射 */
    bool SimulateExecution(const FIrpMethod& Method, const TArray<FIrBasicBlock>& Blocks,
                           TArray<TArray<FIrStackToRegMapping>>& OutMappings,
                           TArray<FIrPhiNode>& OutPhiNodes);

    /** 分配虚拟寄存器 */
    int32_t AllocateRegisters(const TArray<TArray<FIrStackToRegMapping>>& Mappings,
                              const TArray<FIrPhiNode>& PhiNodes);

    /** 将栈式IR指令转换为寄存器IR指令 */
    bool ConvertInstructions(const FIrpMethod& StackMethod,
                             const TArray<FIrBasicBlock>& Blocks,
                             const TArray<TArray<FIrStackToRegMapping>>& Mappings,
                             const TArray<FIrPhiNode>& PhiNodes,
                             FIrpMethod& OutRegMethod);

    /** 在基本块末尾生成 phi 节点的 move 指令
     * 修复 P0-1：多前驱合并点需要在前驱基本块末尾生成 move 指令，
     * 将各前驱的源寄存器值复制到 phi 目标寄存器 */
    void EmitPhiMoveInstructions(const TArray<FIrBasicBlock>& Blocks,
                                 const TArray<FIrPhiNode>& PhiNodes,
                                 const TMap<int32_t, int32_t>& OldToNewInstMap,
                                 FIrpMethod& OutRegMethod);

    /** 模拟执行单个基本块 */
    void SimulateBasicBlock(const FIrpMethod& Method, const FIrBasicBlock& Block,
                            TArray<FIrStackToRegMapping>& InOutMapping,
                            int32_t& InOutNextReg);

    /** 判断指令是否为基本块终止指令 */
    bool IsBlockTerminator(EIrpOpcode Opcode) const;

    /** 错误信息列表 */
    TArray<FString> Errors;
};
