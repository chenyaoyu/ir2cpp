#pragma once

#include "IrPlatform.h"
#include "IrOpcodes.h"
#include "IrMethod.h"
#include "StackFrame.h"

namespace ir2cpp_runtime
{

    /**
     * IR 指令处理器集合
     * 提供按操作码类别分组的静态处理方法，
     * 每个方法从栈帧中读取操作数、执行运算、写回结果
     */
    class FIrInstHandlers
    {
    public:
        /**
         * 处理常量载入指令
         * 支持 IrpLdcI4/I8/R4/R8, IrpLdNull, IrpLdStr
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleConstantLoad(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理算术运算指令
         * 支持 IrpAdd/Sub/Mul/Div/Rem/Neg + 溢出变体
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleArithmetic(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理位运算指令
         * 支持 IrpAnd/Or/Xor/Not/Shl/Shr/ShrUn
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleBitwise(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理比较运算指令
         * 支持 IrpEq/Ne/Gt/Ge/Lt/Le + 无符号变体
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleComparison(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理类型转换指令
         * 支持 IrpConvI4/I8/R4/R8/Ptr + 溢出变体
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleConversion(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理变量读写指令
         * 支持 IrpLdLoc/StLoc/LdArg/StArg/LdStaticField/StStaticField
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleVariableAccess(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理对象操作指令
         * 支持 IrpNewObj/LdFld/StFld/LdSFld/StSFld/LdFlda/InitObj
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleObjectOp(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理方法调用指令
         * 支持 IrpCall/CallVirt/NewObjCtor/LdFtn/LdVirtFtn/CallIface/UeSpawn
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleMethodCall(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理控制流指令
         * 支持 IrpBr/BrTrue/BrFalse/Switch/Ret/Nop
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数（分支指令返回0，不自动推进PC）
         */
        static int32_t HandleControlFlow(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理类型操作指令
         * 支持 IrpIsInst/CastClass/Box/Unbox/Sizeof
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleTypeOp(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理数组操作指令
         * 支持 IrpNewArr/LdElem/StElem/LdLen/LdElemAddr
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleArrayOp(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理间接访问指令
         * 支持 IrpLdInd/StInd/LdObj/StObj/CopyObj
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleIndirect(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理异常处理指令
         * 支持 IrpThrow/Leave/EndFinally/BeginCatch/EndCatch/Rethrow
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleException(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /**
         * 处理 Unity 特有指令
         * 支持 IrpUeGetComponent/AddComponent/SendMessage/CoroutineYield/CoroutineResume/ObjectInstantiate/Destroy
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        static int32_t HandleUnity(FIrStackFrame& Frame, const FIrpInstruction& Instr);

    private:
        /**
         * 检查整数加法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @param Result 运算结果
         * @return true 表示发生溢出
         */
        static bool CheckAddOverflowI4(int32_t A, int32_t B, int32_t Result);

        /**
         * 检查整数减法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @param Result 运算结果
         * @return true 表示发生溢出
         */
        static bool CheckSubOverflowI4(int32_t A, int32_t B, int32_t Result);

        /**
         * 检查整数乘法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @return true 表示发生溢出
         */
        static bool CheckMulOverflowI4(int32_t A, int32_t B);

        /**
         * 检查64位整数加法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @param Result 运算结果
         * @return true 表示发生溢出
         */
        static bool CheckAddOverflowI8(int64_t A, int64_t B, int64_t Result);

        /**
         * 检查64位整数减法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @param Result 运算结果
         * @return true 表示发生溢出
         */
        static bool CheckSubOverflowI8(int64_t A, int64_t B, int64_t Result);

        /**
         * 检查64位整数乘法溢出
         * @param A 左操作数
         * @param B 右操作数
         * @return true 表示发生溢出
         */
        static bool CheckMulOverflowI8(int64_t A, int64_t B);

        /**
         * 检查转换到I4的溢出
         * @param Value 原始64位值
         * @return true 表示发生溢出
         */
        static bool CheckConvOvfI4(int64_t Value);

        /**
         * 检查转换到I8的溢出
         * @param Value 原始值指针
         * @param FromType 源栈类型
         * @return true 表示发生溢出
         */
        static bool CheckConvOvfI8(const FIrRuntimeValue& Value, EIrpStackType FromType);

        /**
         * 抛出溢出异常
         * @param Frame 当前栈帧
         */
        static void ThrowOverflowException(FIrStackFrame& Frame);

        /**
         * 抛出除零异常
         * @param Frame 当前栈帧
         */
        static void ThrowDivideByZeroException(FIrStackFrame& Frame);

        /**
         * 抛出空引用异常
         * @param Frame 当前栈帧
         */
        static void ThrowNullReferenceException(FIrStackFrame& Frame);

        /**
         * 抛出索引越界异常
         * @param Frame 当前栈帧
         */
        static void ThrowIndexOutOfRangeException(FIrStackFrame& Frame);

        /**
         * 抛出类型转换异常
         * @param Frame 当前栈帧
         */
        static void ThrowInvalidCastException(FIrStackFrame& Frame);

        /**
         * 从运行时值读取I4
         * @param Val 运行时值
         * @param Type 栈类型
         * @return 32位整数值
         */
        static int32_t ReadAsI4(const FIrRuntimeValue& Val, EIrpStackType Type);

        /**
         * 从运行时值读取I8
         * @param Val 运行时值
         * @param Type 栈类型
         * @return 64位整数值
         */
        static int64_t ReadAsI8(const FIrRuntimeValue& Val, EIrpStackType Type);

        /**
         * 从运行时值读取R4
         * @param Val 运行时值
         * @param Type 栈类型
         * @return 32位浮点值
         */
        static float ReadAsR4(const FIrRuntimeValue& Val, EIrpStackType Type);

        /**
         * 从运行时值读取R8
         * @param Val 运行时值
         * @param Type 栈类型
         * @return 64位浮点值
         */
        static double ReadAsR8(const FIrRuntimeValue& Val, EIrpStackType Type);
    };

} // namespace ir2cpp_runtime
