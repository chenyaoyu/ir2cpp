#pragma once

#include "CoreMinimal.h"
#include "IrOpcodes.h"
#include "IrStackType.h"

/**
 * IR 指令结构，表示一条寄存器 IR 指令
 * 此文件为运行时端副本，与编译器端 ir2cpp/Public/IrMethod.h 保持同步
 */
struct FIrpInstruction
{
    EIrpOpcode Opcode;          // 操作码
    EIrpStackType ResultType;   // 结果栈类型
    uint8_t OperandCount;       // 操作数数量
    int32_t Operands[4];        // 操作数（寄存器索引/常量/引用/跳转目标）
    int64_t IntConstant;        // 整数常量值（用于 LdcI4/LdcI8）
    double FloatConstant;       // 浮点常量值（用于 LdcR4/LdcR8）
};

/**
 * 异常处理器类型枚举
 */
enum class EIrpHandlerKind : uint8_t
{
    Catch  = 0,  // catch 处理器
    Filter = 1,  // filter 处理器
    Finally = 2,  // finally 处理器
    Fault  = 3,  // fault 处理器
};

/**
 * 异常处理器类型枚举（运行时使用，与 EIrpHandlerKind 等价）
 */
enum class EIrExHandlerKind : uint8_t
{
    Catch  = 0,  // catch 处理器
    Filter = 1,  // filter 处理器
    Finally = 2,  // finally 处理器
    Fault  = 3,  // fault 处理器
};

/**
 * 异常处理表项
 */
struct FIrpExHandler
{
    int32_t TryStart;       // try 块起始偏移
    int32_t TryEnd;         // try 块结束偏移
    int32_t HandlerStart;   // handler 起始偏移
    int32_t HandlerEnd;     // handler 结束偏移
    int32_t FilterStart;    // filter 起始偏移（-1 表示无 filter）
    int32_t CatchTypeIndex; // catch 类型索引（-1 表示 catch all）
    uint8_t HandlerKind;    // 处理器类型（0=catch, 1=filter, 2=finally, 3=fault）
};

/**
 * IR 方法结构，包含完整的寄存器 IR 方法体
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
