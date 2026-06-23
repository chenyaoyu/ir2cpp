#pragma once

#include "IrPlatform.h"
#include "IrOpcodes.h"
#include "IrStackType.h"

namespace ir2cpp_runtime
{

    /**
     * IR 指令结构，表示一条寄存器 IR 指令
     * 枚举值必须与编译器端 IrMethod.h 完全一致
     * Switch指令使用扩展载荷存储跳转目标（见SwitchTargetCount/SwitchTargets）
     * 超过4个操作数的指令（如IrpCallGeneric）使用ExtraOperands存储溢出部分 
     */
    struct FIrpInstruction
    {
        EIrpOpcode Opcode;          // 操作码
        EIrpStackType ResultType;   // 结果栈类型
        uint16_t OperandCount;      // 操作数数量（uint16_t，支持Switch等大量操作数指令）
        int32_t Operands[4];        // 操作数（寄存器索引/常量/引用/跳转目标）
        int64_t IntConstant;        // 整数常量值（用于 LdcI4/LdcI8）
        double FloatConstant;       // 浮点常量值（用于 LdcR4/LdcR8）
        int32_t SwitchTargetCount;  // Switch跳转目标数量（仅IrpSwitch使用，-1表示非Switch）
        TArray<int32_t> SwitchTargets; // Switch跳转目标列表（仅IrpSwitch使用，字节偏移）
        TArray<int32_t> ExtraOperands; // 额外操作数列表（OperandCount>4时存储第5个及之后的操作数） 

        /**
         * 获取指定索引处的操作数
         * 前4个操作数从Operands[4]读取，超过4个从ExtraOperands读取
         * @param Index 操作数索引（0-based）
         * @return 操作数值，索引越界返回0
         */
        int32_t GetOperand(int32_t Index) const
        {
            if (Index < 0)
            {
                return 0;
            }
            if (Index < 4)
            {
                return Operands[Index];
            }
            int32_t ExtraIdx = Index - 4;
            if (ExtraIdx < static_cast<int32_t>(ExtraOperands.size()))
            {
                return ExtraOperands[ExtraIdx];
            }
            return 0;
        }
    };

    /**
     * 异常处理器类型枚举
     * 对应ECMA-335异常处理器的四种类型
     */
    enum class EIrpHandlerKind : uint8_t
    {
        Catch  = 0,  // catch 处理器
        Filter = 1,  // filter 处理器（C#的when子句）
        Finally = 2,  // finally 处理器
        Fault  = 3,  // fault 处理器（C#不直接暴露，IL支持）
    };

    /**
     * 异常处理表项
     * 描述一个try-catch/finally/fault异常处理块
     */
    struct FIrpExHandler
    {
        int32_t TryStart;       // try 块起始偏移（字节偏移）
        int32_t TryEnd;         // try 块结束偏移
        int32_t HandlerStart;   // handler 起始偏移
        int32_t HandlerEnd;     // handler 结束偏移
        int32_t FilterStart;    // filter 起始偏移（-1 表示无 filter）
        int32_t CatchTypeIndex; // catch 类型索引（-1 表示 catch all）
        uint8_t HandlerKind;    // 处理器类型（0=catch, 1=filter, 2=finally, 3=fault）
    };

    /**
     * IR 方法结构，包含完整的寄存器 IR 方法体
     * 对应C#方法的编译后IR表示
     */
    struct FIrpMethod
    {
        int32_t MethodDefIndex;               // 方法定义索引
        TArray<FIrpInstruction> Instructions; // 指令数组
        int32_t LocalCount;                   // 局部变量数
        int32_t ParamCount;                   // 参数数量
        int32_t RegCount;                     // 虚拟寄存器数
        TArray<FIrpExHandler> ExHandlers;     // 异常处理表
        TArray<EIrpStackType> LocalTypes;     // 局部变量类型数组
        TArray<EIrpStackType> ParamTypes;     // 参数类型数组
        EIrpStackType ReturnType;             // 返回值类型
    };

} // namespace ir2cpp_runtime
