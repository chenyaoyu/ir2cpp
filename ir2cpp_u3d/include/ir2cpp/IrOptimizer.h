#pragma once

#include "IrPlatform.h"
#include "IrMethod.h"

namespace ir2cpp
{

    /**
     * IR 优化器
     * 对 FIrpMethod 执行后转换优化，包括常量折叠、死代码消除和常量传播
     * 优化在原位修改 IR 方法体，减少冗余指令，提升解释执行效率
     */
    class FIrOptimizer
    {
    public:
        /** 构造函数 */
        FIrOptimizer();

        /** 析构函数 */
        ~FIrOptimizer();

        /**
         * 优化 IR 方法（原位修改）
         * 按序执行常量传播、常量折叠、死代码消除，迭代至收敛
         * @param Method 待优化的 IR 方法
         * @return true 表示至少执行了一轮优化
         */
        bool Optimize(FIrpMethod& Method);

        /**
         * 获取常量折叠次数
         * @return 常量折叠优化次数
         */
        int32_t GetConstantFoldCount() const;

        /**
         * 获取死代码消除次数
         * @return 死代码消除优化次数
         */
        int32_t GetDeadCodeEliminateCount() const;

        /**
         * 获取常量传播次数
         * @return 常量传播优化次数
         */
        int32_t GetConstantPropagateCount() const;

    private:
        /**
         * 常量折叠：在编译期求值常量表达式
         * 例如 IrpLdcI4 10 + IrpLdcI4 20 + IrpAdd → IrpLdcI4 30
         * 跟踪哪些寄存器持有常量值，当算术/比较操作的两个操作数均为常量时折叠
         * @param Method IR 方法
         * @return true 表示本次有折叠发生
         */
        bool ConstantFolding(FIrpMethod& Method);

        /**
         * 死代码消除：移除结果从未被使用的指令
         * 通过构建 use-def 链判断指令是否可安全移除
         * 有副作用的指令（存储、调用、抛出、分支等）不可消除
         * @param Method IR 方法
         * @return true 表示本次有消除发生
         */
        bool DeadCodeElimination(FIrpMethod& Method);

        /**
         * 常量传播：跟踪常量值在寄存器赋值中的传播
         * 当 IrpLdLoc 加载的寄存器由常量赋值时，将加载替换为常量
         * 迭代至无更多变化
         * @param Method IR 方法
         * @return true 表示本次有传播发生
         */
        bool ConstantPropagation(FIrpMethod& Method);

        /**
         * 构建 use-def 链：对每个寄存器，记录哪些指令定义它、哪些指令使用它
         * @param Method IR 方法
         * @param DefToUses 输出：定义指令索引 → 使用该定义的指令索引列表
         * @param UseToDef 输出：使用指令索引 → 定义指令索引
         */
        void BuildUseDefChain(const FIrpMethod& Method,
            TMap<int32_t, TArray<int32_t>>& DefToUses,
            TMap<int32_t, int32_t>& UseToDef);

        /**
         * 判断指令是否有副作用（不可被消除）
         * 有副作用的指令包括：存储、调用、抛出、分支（Nop除外）
         * @param Instr IR 指令
         * @return true 表示有副作用
         */
        bool HasSideEffects(const FIrpInstruction& Instr) const;

        /**
         * 求值二元整数常量表达式
         * @param Op 操作码
         * @param Lhs 左操作数
         * @param Rhs 右操作数
         * @param Type 栈类型
         * @param OutResult 输出计算结果
         * @return true 表示求值成功
         */
        bool EvaluateBinaryConst(EIrpOpcode Op, int64_t Lhs, int64_t Rhs, EIrpStackType Type, int64_t& OutResult);

        /**
         * 求值二元浮点常量表达式
         * @param Op 操作码
         * @param Lhs 左操作数
         * @param Rhs 右操作数
         * @param Type 栈类型
         * @param OutResult 输出计算结果
         * @return true 表示求值成功
         */
        bool EvaluateBinaryConstFloat(EIrpOpcode Op, double Lhs, double Rhs, EIrpStackType Type, double& OutResult);

        /** 常量折叠次数 */
        int32_t ConstantFoldCount_;

        /** 死代码消除次数 */
        int32_t DeadCodeEliminateCount_;

        /** 常量传播次数 */
        int32_t ConstantPropagateCount_;
    };

} // namespace ir2cpp
