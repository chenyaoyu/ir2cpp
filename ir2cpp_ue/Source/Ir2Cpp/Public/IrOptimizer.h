#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"

/**
 * IR 优化器
 * 优化寄存器IR指令序列：常量折叠、死代码消除、泛型共享优化
 */
class IR2CPP_API FIrOptimizer
{
public:
    FIrOptimizer();
    ~FIrOptimizer();

    /** 优化寄存器IR方法 */
    bool Optimize(FIrpMethod& InOutMethod);

    /** 常量折叠：编译期计算常量表达式 */
    bool ConstantFolding(FIrpMethod& InOutMethod);

    /** 死代码消除：移除未使用的赋值 */
    bool DeadCodeElimination(FIrpMethod& InOutMethod);

    /** 泛型共享优化：引用类型参数共享同一份IR（参考 libil2cpp GenericSharing） */
    bool GenericSharingOptimization(FIrpMethod& InOutMethod);

    /** 获取优化错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 判断指令是否为常量载入指令 */
    bool IsConstantLoad(const FIrpInstruction& Inst) const;

    /** 判断寄存器是否在后续被使用 */
    bool IsRegUsedLater(const FIrpMethod& Method, int32_t RegIndex, int32_t FromInstIndex) const;

    /** 错误信息列表 */
    TArray<FString> Errors;
};
