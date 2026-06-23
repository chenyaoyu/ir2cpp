#include "ir2cpp_runtime/InstHandlers.h"
#include "ir2cpp_runtime/CallDispatcher.h"
#include "ir2cpp_runtime/ObjectAllocator.h"
#include "ir2cpp_runtime/TypeRegistry.h"
#include "ir2cpp_runtime/StaticFieldStorage.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/UnityInterop.h"
#include <limits>
#include <type_traits>

namespace ir2cpp_runtime
{

    // ===== 辅助方法实现 =====

    int32_t FIrInstHandlers::ReadAsI4(const FIrRuntimeValue& Val, EIrpStackType Type)
    {
        switch (Type)
        {
        case EIrpStackType::I4:  return Val.I4;
        case EIrpStackType::I8:  return static_cast<int32_t>(Val.I8);
        case EIrpStackType::R4:  return static_cast<int32_t>(Val.R4);
        case EIrpStackType::R8:  return static_cast<int32_t>(Val.R8);
        case EIrpStackType::Ptr: return static_cast<int32_t>(reinterpret_cast<intptr_t>(Val.Ptr));
        default:                 return Val.I4;
        }
    }

    int64_t FIrInstHandlers::ReadAsI8(const FIrRuntimeValue& Val, EIrpStackType Type)
    {
        switch (Type)
        {
        case EIrpStackType::I4:  return static_cast<int64_t>(Val.I4);
        case EIrpStackType::I8:  return Val.I8;
        case EIrpStackType::R4:  return static_cast<int64_t>(Val.R4);
        case EIrpStackType::R8:  return static_cast<int64_t>(Val.R8);
        case EIrpStackType::Ptr: return static_cast<int64_t>(reinterpret_cast<intptr_t>(Val.Ptr));
        default:                 return Val.I8;
        }
    }

    float FIrInstHandlers::ReadAsR4(const FIrRuntimeValue& Val, EIrpStackType Type)
    {
        switch (Type)
        {
        case EIrpStackType::I4:  return static_cast<float>(Val.I4);
        case EIrpStackType::I8:  return static_cast<float>(Val.I8);
        case EIrpStackType::R4:  return Val.R4;
        case EIrpStackType::R8:  return static_cast<float>(Val.R8);
        default:                 return Val.R4;
        }
    }

    double FIrInstHandlers::ReadAsR8(const FIrRuntimeValue& Val, EIrpStackType Type)
    {
        switch (Type)
        {
        case EIrpStackType::I4:  return static_cast<double>(Val.I4);
        case EIrpStackType::I8:  return static_cast<double>(Val.I8);
        case EIrpStackType::R4:  return static_cast<double>(Val.R4);
        case EIrpStackType::R8:  return Val.R8;
        default:                 return Val.R8;
        }
    }

    bool FIrInstHandlers::CheckAddOverflowI4(int32_t A, int32_t B, int32_t Result)
    {
        return (B > 0 && A > std::numeric_limits<int32_t>::max() - B)
            || (B < 0 && A < std::numeric_limits<int32_t>::min() - B);
    }

    bool FIrInstHandlers::CheckSubOverflowI4(int32_t A, int32_t B, int32_t Result)
    {
        return (B < 0 && A > std::numeric_limits<int32_t>::max() + B)
            || (B > 0 && A < std::numeric_limits<int32_t>::min() + B);
    }

    bool FIrInstHandlers::CheckMulOverflowI4(int32_t A, int32_t B)
    {
        if (A == 0 || B == 0) return false;
        if (A == -1) return B == std::numeric_limits<int32_t>::min();
        if (B == -1) return A == std::numeric_limits<int32_t>::min();
        int64_t Result64 = static_cast<int64_t>(A) * static_cast<int64_t>(B);
        return Result64 > std::numeric_limits<int32_t>::max()
            || Result64 < std::numeric_limits<int32_t>::min();
    }

    bool FIrInstHandlers::CheckAddOverflowI8(int64_t A, int64_t B, int64_t Result)
    {
        return (B > 0 && A > std::numeric_limits<int64_t>::max() - B)
            || (B < 0 && A < std::numeric_limits<int64_t>::min() - B);
    }

    bool FIrInstHandlers::CheckSubOverflowI8(int64_t A, int64_t B, int64_t Result)
    {
        return (B < 0 && A > std::numeric_limits<int64_t>::max() + B)
            || (B > 0 && A < std::numeric_limits<int64_t>::min() + B);
    }

    bool FIrInstHandlers::CheckMulOverflowI8(int64_t A, int64_t B)
    {
        if (A == 0 || B == 0) return false;
        if (A == -1) return B == std::numeric_limits<int64_t>::min();
        if (B == -1) return A == std::numeric_limits<int64_t>::min();
        if (A > 0)
        {
            if (B > 0)
                return A > std::numeric_limits<int64_t>::max() / B;
            else
                return B < std::numeric_limits<int64_t>::min() / A;
        }
        else
        {
            if (B > 0)
                return A < std::numeric_limits<int64_t>::min() / B;
            else
                return A < std::numeric_limits<int64_t>::max() / B;
        }
    }

    bool FIrInstHandlers::CheckConvOvfI4(int64_t Value)
    {
        return Value > std::numeric_limits<int32_t>::max()
            || Value < std::numeric_limits<int32_t>::min();
    }

    bool FIrInstHandlers::CheckConvOvfI8(const FIrRuntimeValue& Value, EIrpStackType FromType)
    {
        // I8到I8不会溢出，浮点到I8需要检查范围
        if (FromType == EIrpStackType::R4 || FromType == EIrpStackType::R8)
        {
            double D = (FromType == EIrpStackType::R4) ? static_cast<double>(Value.R4) : Value.R8;
            if (D != D // NaN
                || D > static_cast<double>(std::numeric_limits<int64_t>::max())
                || D < static_cast<double>(std::numeric_limits<int64_t>::min()))
            {
                return true;
            }
        }
        return false;
    }

    /**
     * 内部辅助：通过类型全限定名分配异常对象并设置到帧的 CurrentException
     * @param Frame 当前栈帧
     * @param ExceptionTypeName 异常类型的全限定名（如 "System.OverflowException"）
     * @param Message 异常消息字符串（可为空）
     */
    static void AllocateAndThrowException(FIrStackFrame& Frame, const char* ExceptionTypeName, const FString& Message = FString())
    {
        // 通过类型注册表查找异常类型索引
        FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
        int32_t TypeIdx = -1;
        int32_t InstanceSize = 0;
        void* VTablePtr = nullptr;
        if (TypeReg != nullptr)
        {
            TypeIdx = TypeReg->FindByName(ExceptionTypeName);
            if (TypeIdx >= 0)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    InstanceSize = TypeInfo->InstanceSize;
                    VTablePtr = TypeInfo->VTablePtr;
                }
            }
        }

        // 如果未找到特定异常类型，回退到 System.Exception
        if (TypeIdx < 0 && TypeReg != nullptr)
        {
            TypeIdx = TypeReg->FindByName("System.Exception");
            if (TypeIdx >= 0)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    InstanceSize = TypeInfo->InstanceSize;
                    VTablePtr = TypeInfo->VTablePtr;
                }
            }
        }

        // 分配异常对象
        void* ExObj = FIrObjectAllocator::Get().Allocate(TypeIdx, InstanceSize);
        if (ExObj != nullptr)
        {
            // 初始化对象头
            FIrRuntimeObjectHeader* Header = FIrObjectAllocator::GetObjectHeader(ExObj);
            Header->TypeDefIndex = TypeIdx;
            Header->VTablePtr = VTablePtr;
            Header->MonitorLock = 0;
            Header->RefCount = 0;

            // 如果有异常消息，尝试设置到异常对象的第一个字段（_message 字段）
            if (!Message.empty() && InstanceSize >= static_cast<int32_t>(sizeof(void*)))
            {
                // 分配消息字符串对象
                void* MsgStrObj = FIrObjectAllocator::Get().AllocateString(Message);
                // 将字符串对象指针写入异常对象的第一个字段（偏移0，跳过Header后）
                std::memcpy(ExObj, &MsgStrObj, sizeof(void*));
            }
        }

        Frame.CurrentException = ExObj;
        // 重置异常类型索引缓存，强制主循环重新计算
        Frame.ExTypeIndex = -1;
    }

    void FIrInstHandlers::ThrowOverflowException(FIrStackFrame& Frame)
    {
        // 分配 System.OverflowException 异常对象
        AllocateAndThrowException(Frame, "System.OverflowException");
    }

    void FIrInstHandlers::ThrowDivideByZeroException(FIrStackFrame& Frame)
    {
        // 分配 System.DivideByZeroException 异常对象
        AllocateAndThrowException(Frame, "System.DivideByZeroException");
    }

    void FIrInstHandlers::ThrowNullReferenceException(FIrStackFrame& Frame)
    {
        // 分配 System.NullReferenceException 异常对象
        AllocateAndThrowException(Frame, "System.NullReferenceException");
    }

    void FIrInstHandlers::ThrowIndexOutOfRangeException(FIrStackFrame& Frame)
    {
        // 分配 System.IndexOutOfRangeException 异常对象
        AllocateAndThrowException(Frame, "System.IndexOutOfRangeException");
    }

    void FIrInstHandlers::ThrowInvalidCastException(FIrStackFrame& Frame)
    {
        // 分配 System.InvalidCastException 异常对象
        AllocateAndThrowException(Frame, "System.InvalidCastException");
    }

    // ===== 常量载入指令 =====

    int32_t FIrInstHandlers::HandleConstantLoad(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        // Operands[0] = 目标寄存器索引
        int32_t DestReg = Instr.Operands[0];
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpLdcI4:
            Result.I4 = static_cast<int32_t>(Instr.IntConstant);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpLdcI8:
            Result.I8 = Instr.IntConstant;
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpLdcR4:
            Result.R4 = static_cast<float>(Instr.FloatConstant);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpLdcR8:
            Result.R8 = Instr.FloatConstant;
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpLdNull:
            Result.Ptr = nullptr;
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpLdStr:
            // Operands[0] = 目标寄存器，Operands[1] = 字符串表索引
            // 通过字符串表索引查找或创建托管字符串对象
            {
                int32_t StringIndex = Instr.Operands[1];
                // 从全局字符串表中查找字符串内容，然后分配托管字符串对象
                FString Str = FIrInterpreter::FindStringGlobal(StringIndex);
                void* StrObjPtr = FIrObjectAllocator::Get().AllocateString(Str);
                Result.Obj = StrObjPtr;
                Frame.SetReg(DestReg, Result);
            }
            break;

        default:
            break;
        }

        return 0; // 消耗字节数由解释器根据指令格式计算
    }

    // ===== 算术运算指令 =====

    int32_t FIrInstHandlers::HandleArithmetic(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        // 二元运算: Operands[0] = 结果寄存器, Operands[1] = 左操作数寄存器, Operands[2] = 右操作数寄存器
        // 一元运算: Operands[0] = 结果寄存器, Operands[1] = 操作数寄存器
        int32_t DestReg = Instr.Operands[0];
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpAdd:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 + Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 + Right.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                Result.R4 = ReadAsR4(Left, EIrpStackType::R4) + ReadAsR4(Right, EIrpStackType::R4);
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                Result.R8 = ReadAsR8(Left, EIrpStackType::R8) + ReadAsR8(Right, EIrpStackType::R8);
            }
            else
            {
                // 指针加法：指针 + 偏移
                Result.Ptr = reinterpret_cast<void*>(
                    reinterpret_cast<intptr_t>(Left.Ptr) + Right.I4);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpSub:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 - Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 - Right.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                Result.R4 = ReadAsR4(Left, EIrpStackType::R4) - ReadAsR4(Right, EIrpStackType::R4);
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                Result.R8 = ReadAsR8(Left, EIrpStackType::R8) - ReadAsR8(Right, EIrpStackType::R8);
            }
            else
            {
                // 指针减法
                Result.Ptr = reinterpret_cast<void*>(
                    reinterpret_cast<intptr_t>(Left.Ptr) - Right.I4);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpMul:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 * Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 * Right.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                Result.R4 = ReadAsR4(Left, EIrpStackType::R4) * ReadAsR4(Right, EIrpStackType::R4);
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                Result.R8 = ReadAsR8(Left, EIrpStackType::R8) * ReadAsR8(Right, EIrpStackType::R8);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpDiv:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                if (Right.I4 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                if (Left.I4 == std::numeric_limits<int32_t>::min() && Right.I4 == -1)
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I4 = Left.I4 / Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                if (Right.I8 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                if (Left.I8 == std::numeric_limits<int64_t>::min() && Right.I8 == -1)
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I8 = Left.I8 / Right.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                float L = ReadAsR4(Left, EIrpStackType::R4);
                float R = ReadAsR4(Right, EIrpStackType::R4);
                Result.R4 = L / R;
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                double L = ReadAsR8(Left, EIrpStackType::R8);
                double R = ReadAsR8(Right, EIrpStackType::R8);
                Result.R8 = L / R;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpDivUn:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                if (Right.I4 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I4 = static_cast<int32_t>(
                    static_cast<uint32_t>(Left.I4) / static_cast<uint32_t>(Right.I4));
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                if (Right.I8 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I8 = static_cast<int64_t>(
                    static_cast<uint64_t>(Left.I8) / static_cast<uint64_t>(Right.I8));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpRem:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                if (Right.I4 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I4 = Left.I4 % Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                if (Right.I8 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I8 = Left.I8 % Right.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                float L = ReadAsR4(Left, EIrpStackType::R4);
                float R = ReadAsR4(Right, EIrpStackType::R4);
                Result.R4 = std::fmod(L, R);
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                double L = ReadAsR8(Left, EIrpStackType::R8);
                double R = ReadAsR8(Right, EIrpStackType::R8);
                Result.R8 = std::fmod(L, R);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpRemUn:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                if (Right.I4 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I4 = static_cast<int32_t>(
                    static_cast<uint32_t>(Left.I4) % static_cast<uint32_t>(Right.I4));
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                if (Right.I8 == 0) { ThrowDivideByZeroException(Frame); return 0; }
                Result.I8 = static_cast<int64_t>(
                    static_cast<uint64_t>(Left.I8) % static_cast<uint64_t>(Right.I8));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpNeg:
        {
            FIrRuntimeValue& Val = Frame.GetReg(Instr.Operands[1]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = -Val.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = -Val.I8;
            }
            else if (Instr.ResultType == EIrpStackType::R4)
            {
                Result.R4 = -Val.R4;
            }
            else if (Instr.ResultType == EIrpStackType::R8)
            {
                Result.R8 = -Val.R8;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpAddOvf:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                int32_t Res = Left.I4 + Right.I4;
                if (CheckAddOverflowI4(Left.I4, Right.I4, Res))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I4 = Res;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                int64_t Res = Left.I8 + Right.I8;
                if (CheckAddOverflowI8(Left.I8, Right.I8, Res))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I8 = Res;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpSubOvf:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                int32_t Res = Left.I4 - Right.I4;
                if (CheckSubOverflowI4(Left.I4, Right.I4, Res))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I4 = Res;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                int64_t Res = Left.I8 - Right.I8;
                if (CheckSubOverflowI8(Left.I8, Right.I8, Res))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I8 = Res;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpMulOvf:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                if (CheckMulOverflowI4(Left.I4, Right.I4))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I4 = Left.I4 * Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                if (CheckMulOverflowI8(Left.I8, Right.I8))
                {
                    ThrowOverflowException(Frame); return 0;
                }
                Result.I8 = Left.I8 * Right.I8;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 位运算指令 =====

    int32_t FIrInstHandlers::HandleBitwise(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        int32_t DestReg = Instr.Operands[0];
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpAnd:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 & Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 & Right.I8;
            }
            else
            {
                Result.Ptr = reinterpret_cast<void*>(
                    reinterpret_cast<uintptr_t>(Left.Ptr) & reinterpret_cast<uintptr_t>(Right.Ptr));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpOr:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 | Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 | Right.I8;
            }
            else
            {
                Result.Ptr = reinterpret_cast<void*>(
                    reinterpret_cast<uintptr_t>(Left.Ptr) | reinterpret_cast<uintptr_t>(Right.Ptr));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpXor:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 ^ Right.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 ^ Right.I8;
            }
            else
            {
                Result.Ptr = reinterpret_cast<void*>(
                    reinterpret_cast<uintptr_t>(Left.Ptr) ^ reinterpret_cast<uintptr_t>(Right.Ptr));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpNot:
        {
            FIrRuntimeValue& Val = Frame.GetReg(Instr.Operands[1]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = ~Val.I4;
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = ~Val.I8;
            }
            else
            {
                Result.Ptr = reinterpret_cast<void*>(~reinterpret_cast<uintptr_t>(Val.Ptr));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpShl:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 << (Right.I4 & 0x1F);
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 << (Right.I4 & 0x3F);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpShr:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = Left.I4 >> (Right.I4 & 0x1F);
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = Left.I8 >> (Right.I4 & 0x3F);
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpShrUn:
        {
            FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
            FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
            if (Instr.ResultType == EIrpStackType::I4)
            {
                Result.I4 = static_cast<int32_t>(
                    static_cast<uint32_t>(Left.I4) >> (Right.I4 & 0x1F));
            }
            else if (Instr.ResultType == EIrpStackType::I8)
            {
                Result.I8 = static_cast<int64_t>(
                    static_cast<uint64_t>(Left.I8) >> (Right.I4 & 0x3F));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 比较运算指令 =====

    int32_t FIrInstHandlers::HandleComparison(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        // Operands[0] = 结果寄存器, Operands[1] = 左操作数寄存器, Operands[2] = 右操作数寄存器
        int32_t DestReg = Instr.Operands[0];
        FIrRuntimeValue& Left = Frame.GetReg(Instr.Operands[1]);
        FIrRuntimeValue& Right = Frame.GetReg(Instr.Operands[2]);
        FIrRuntimeValue Result;
        Result.I4 = 0;

        bool CmpResult = false;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpEq:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 == Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 == Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 == Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 == Right.R8);
            else
                CmpResult = (Left.Ptr == Right.Ptr);
            break;
        }

        case EIrpOpcode::IrpNe:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 != Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 != Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 != Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 != Right.R8);
            else
                CmpResult = (Left.Ptr != Right.Ptr);
            break;
        }

        case EIrpOpcode::IrpGt:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 > Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 > Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 > Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 > Right.R8);
            break;
        }

        case EIrpOpcode::IrpGtUn:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (static_cast<uint32_t>(Left.I4) > static_cast<uint32_t>(Right.I4));
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (static_cast<uint64_t>(Left.I8) > static_cast<uint64_t>(Right.I8));
            else
                CmpResult = (reinterpret_cast<uintptr_t>(Left.Ptr) > reinterpret_cast<uintptr_t>(Right.Ptr));
            break;
        }

        case EIrpOpcode::IrpGe:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 >= Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 >= Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 >= Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 >= Right.R8);
            break;
        }

        case EIrpOpcode::IrpGeUn:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (static_cast<uint32_t>(Left.I4) >= static_cast<uint32_t>(Right.I4));
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (static_cast<uint64_t>(Left.I8) >= static_cast<uint64_t>(Right.I8));
            else
                CmpResult = (reinterpret_cast<uintptr_t>(Left.Ptr) >= reinterpret_cast<uintptr_t>(Right.Ptr));
            break;
        }

        case EIrpOpcode::IrpLt:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 < Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 < Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 < Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 < Right.R8);
            break;
        }

        case EIrpOpcode::IrpLtUn:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (static_cast<uint32_t>(Left.I4) < static_cast<uint32_t>(Right.I4));
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (static_cast<uint64_t>(Left.I8) < static_cast<uint64_t>(Right.I8));
            else
                CmpResult = (reinterpret_cast<uintptr_t>(Left.Ptr) < reinterpret_cast<uintptr_t>(Right.Ptr));
            break;
        }

        case EIrpOpcode::IrpLe:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (Left.I4 <= Right.I4);
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (Left.I8 <= Right.I8);
            else if (Instr.ResultType == EIrpStackType::R4)
                CmpResult = (Left.R4 <= Right.R4);
            else if (Instr.ResultType == EIrpStackType::R8)
                CmpResult = (Left.R8 <= Right.R8);
            break;
        }

        case EIrpOpcode::IrpLeUn:
        {
            if (Instr.ResultType == EIrpStackType::I4)
                CmpResult = (static_cast<uint32_t>(Left.I4) <= static_cast<uint32_t>(Right.I4));
            else if (Instr.ResultType == EIrpStackType::I8)
                CmpResult = (static_cast<uint64_t>(Left.I8) <= static_cast<uint64_t>(Right.I8));
            else
                CmpResult = (reinterpret_cast<uintptr_t>(Left.Ptr) <= reinterpret_cast<uintptr_t>(Right.Ptr));
            break;
        }

        default:
            break;
        }

        Result.I4 = CmpResult ? 1 : 0;
        Frame.SetReg(DestReg, Result);
        return 0;
    }

    // ===== 类型转换指令 =====

    int32_t FIrInstHandlers::HandleConversion(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        // Operands[0] = 结果寄存器, Operands[1] = 源操作数寄存器
        int32_t DestReg = Instr.Operands[0];
        FIrRuntimeValue& Src = Frame.GetReg(Instr.Operands[1]);
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpConvI4:
            Result.I4 = ReadAsI4(Src, Instr.ResultType);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpConvI8:
            Result.I8 = ReadAsI8(Src, Instr.ResultType);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpConvR4:
            Result.R4 = ReadAsR4(Src, Instr.ResultType);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpConvR8:
            Result.R8 = ReadAsR8(Src, Instr.ResultType);
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpConvPtr:
            Result.Ptr = reinterpret_cast<void*>(ReadAsI8(Src, Instr.ResultType));
            Frame.SetReg(DestReg, Result);
            break;

        case EIrpOpcode::IrpConvOvfI4:
        {
            int64_t Val = ReadAsI8(Src, Instr.ResultType);
            if (CheckConvOvfI4(Val))
            {
                ThrowOverflowException(Frame); return 0;
            }
            Result.I4 = static_cast<int32_t>(Val);
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpConvOvfI8:
        {
            if (CheckConvOvfI8(Src, Instr.ResultType))
            {
                ThrowOverflowException(Frame); return 0;
            }
            Result.I8 = ReadAsI8(Src, Instr.ResultType);
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpConvOvfU4:
        {
            int64_t Val = ReadAsI8(Src, Instr.ResultType);
            if (Val < 0 || Val > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
            {
                ThrowOverflowException(Frame); return 0;
            }
            Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Val));
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpConvOvfU8:
        {
            int64_t Val = ReadAsI8(Src, Instr.ResultType);
            if (Val < 0)
            {
                ThrowOverflowException(Frame); return 0;
            }
            Result.I8 = Val;
            Frame.SetReg(DestReg, Result);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 变量读写指令 =====

    int32_t FIrInstHandlers::HandleVariableAccess(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpLdLoc:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 局部变量索引
            int32_t DestReg = Instr.Operands[0];
            int32_t LocalIdx = Instr.Operands[1];
            Frame.SetReg(DestReg, Frame.GetLocal(LocalIdx));
            break;
        }

        case EIrpOpcode::IrpStLoc:
        {
            // Operands[0] = 局部变量索引, Operands[1] = 源寄存器
            int32_t LocalIdx = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            Frame.SetLocal(LocalIdx, Frame.GetReg(SrcReg));
            break;
        }

        case EIrpOpcode::IrpLdArg:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 参数索引
            int32_t DestReg = Instr.Operands[0];
            int32_t ArgIdx = Instr.Operands[1];
            Frame.SetReg(DestReg, Frame.GetArg(ArgIdx));
            break;
        }

        case EIrpOpcode::IrpStArg:
        {
            // Operands[0] = 参数索引, Operands[1] = 源寄存器
            int32_t ArgIdx = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            Frame.SetArg(ArgIdx, Frame.GetReg(SrcReg));
            break;
        }

        case EIrpOpcode::IrpLdStaticField:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 静态字段索引
            int32_t DestReg = Instr.Operands[0];
            int32_t FieldIdx = Instr.Operands[1];
            // 从全局静态字段存储中读取字段值
            Result = FIrStaticFieldStorage::Get().GetFieldValue(FieldIdx);
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStStaticField:
        {
            // Operands[0] = 静态字段索引, Operands[1] = 源寄存器
            int32_t FieldIdx = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            // 写入全局静态字段存储
            FIrStaticFieldStorage::Get().SetFieldValue(FieldIdx, Frame.GetReg(SrcReg));
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 对象操作指令 =====

    int32_t FIrInstHandlers::HandleObjectOp(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpNewObj:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t TypeIdx = Instr.Operands[1];
            // 从类型注册表获取类型大小，分配内存，初始化对象头
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            int32_t InstanceSize = 0;
            void* VTablePtr = nullptr;
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    InstanceSize = TypeInfo->InstanceSize;
                    VTablePtr = TypeInfo->VTablePtr;
                }
            }
            // 分配对象（返回数据区域指针，Header已由Allocate初始化）
            void* ObjPtr = FIrObjectAllocator::Get().Allocate(TypeIdx, InstanceSize);
            if (ObjPtr != nullptr)
            {
                // 初始化对象头
                FIrRuntimeObjectHeader* Header = FIrObjectAllocator::GetObjectHeader(ObjPtr);
                Header->TypeDefIndex = TypeIdx;
                Header->VTablePtr = VTablePtr;
                Header->MonitorLock = 0;
                Header->RefCount = 0;
            }
            Result.Obj = ObjPtr;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpLdFld:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 对象寄存器, Operands[2] = 字段偏移
            int32_t DestReg = Instr.Operands[0];
            int32_t ObjReg = Instr.Operands[1];
            int32_t FieldOffset = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 跳过对象头，加上字段偏移读取字段值
            uint8_t* FieldPtr = static_cast<uint8_t*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader) + FieldOffset;
            std::memcpy(&Result, FieldPtr, sizeof(FIrRuntimeValue));
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStFld:
        {
            // Operands[0] = 对象寄存器, Operands[1] = 字段偏移, Operands[2] = 源寄存器
            int32_t ObjReg = Instr.Operands[0];
            int32_t FieldOffset = Instr.Operands[1];
            int32_t SrcReg = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            FIrRuntimeValue& SrcVal = Frame.GetReg(SrcReg);
            uint8_t* FieldPtr = static_cast<uint8_t*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader) + FieldOffset;
            std::memcpy(FieldPtr, &SrcVal, sizeof(FIrRuntimeValue));
            break;
        }

        case EIrpOpcode::IrpLdSFld:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 静态字段索引
            int32_t DestReg = Instr.Operands[0];
            int32_t FieldIdx = Instr.Operands[1];
            // 从全局静态字段存储中读取
            Result = FIrStaticFieldStorage::Get().GetFieldValue(FieldIdx);
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStSFld:
        {
            // Operands[0] = 静态字段索引, Operands[1] = 源寄存器
            int32_t FieldIdx = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            // 写入全局静态字段存储
            FIrStaticFieldStorage::Get().SetFieldValue(FieldIdx, Frame.GetReg(SrcReg));
            break;
        }

        case EIrpOpcode::IrpLdFlda:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 对象寄存器, Operands[2] = 字段偏移
            int32_t DestReg = Instr.Operands[0];
            int32_t ObjReg = Instr.Operands[1];
            int32_t FieldOffset = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            Result.Ptr = static_cast<uint8_t*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader) + FieldOffset;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpInitObj:
        {
            // Operands[0] = 目标地址寄存器, Operands[1] = 大小
            int32_t AddrReg = Instr.Operands[0];
            int32_t Size = Instr.Operands[1];
            FIrRuntimeValue& AddrVal = Frame.GetReg(AddrReg);
            if (AddrVal.Ptr != nullptr)
            {
                std::memset(AddrVal.Ptr, 0, Size);
            }
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 方法调用指令 =====

    /**
     * 检查对象是否为委托类型
     * 通过对象头获取类型定义索引，再查找类型条目检查bIsDelegate标志
     * @param ObjPtr 对象指针（指向对象头之后的数据）
     * @return true表示是委托对象
     */
    static bool IsDelegateObject(void* ObjPtr)
    {
        if (ObjPtr == nullptr)
        {
            return false;
        }
        // 获取对象头（数据指针前一个Header位置）
        FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjPtr) - 1;
        int32_t TypeDefIndex = Header->TypeDefIndex;
        // 通过解释器查找类型条目，检查bIsDelegate标志
        FIrInterpreter* Interpreter = FIrCallDispatcher::GetInterpreter();
        if (Interpreter == nullptr)
        {
            return false;
        }
        FIrTypeEntry* TypeEntry = Interpreter->FindTypeEntry(TypeDefIndex);
        if (TypeEntry == nullptr)
        {
            return false;
        }
        return TypeEntry->Flags.bIsDelegate != 0;
    }

    /**
     * 获取委托对象的内部数据指针
     * 委托数据紧跟在对象头之后，ObjPtr已经指向数据区起始
     * @param ObjPtr 对象指针（指向对象头之后的数据）
     * @return 委托数据指针
     */
    static FIrDelegateData* GetDelegateData(void* ObjPtr)
    {
        // 委托数据紧跟在对象头之后，ObjPtr已经指向数据区
        return reinterpret_cast<FIrDelegateData*>(ObjPtr);
    }

    /**
     * 执行委托调用
     * 遍历多播委托链，依次调用每个委托的目标方法
     * @param DelegateObj 委托对象指针
     * @param Args 参数数组（不包含this，因为委托的Target会成为this）
     * @param ArgCount 参数数量
     * @param OutResult 输出返回值
     * @return 0表示正常返回，-2表示异常
     */
    static int32_t InvokeDelegate(void* DelegateObj, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        if (DelegateObj == nullptr)
        {
            OutResult.I4 = 0;
            return -1;
        }

        FIrDelegateData* DelegData = GetDelegateData(DelegateObj);
        if (DelegData == nullptr)
        {
            OutResult.I4 = 0;
            return -1;
        }

        // 遍历多播委托链
        FIrDelegateData* Current = DelegData;
        int32_t LastResult = 0;
        while (Current != nullptr)
        {
            // 构造调用参数
            TArray<FIrRuntimeValue> CallArgs;

            // 实例方法：TargetObj作为this指针前置；静态方法：TargetObj为nullptr，不前置
            if (Current->TargetObj != nullptr)
            {
                FIrRuntimeValue ThisArg;
                ThisArg.Obj = Current->TargetObj;
                CallArgs.push_back(ThisArg);
            }

            // 添加实际参数
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                if (Args != nullptr)
                {
                    CallArgs.push_back(Args[i]);
                }
            }

            FIrRuntimeValue DelegateResult;
            DelegateResult.I4 = 0;

            int32_t CallRet = 0;
            if (Current->AotFuncPtr != nullptr)
            {
                // AOT方法：直接调用函数指针
                FIrAotFunctionPtr FuncPtr = reinterpret_cast<FIrAotFunctionPtr>(Current->AotFuncPtr);
                CallRet = FuncPtr(CallArgs.data(), static_cast<int32_t>(CallArgs.size()), DelegateResult);
            }
            else
            {
                // IR方法：通过DispatchCall调用
                CallRet = FIrCallDispatcher::DispatchCall(Current->MethodIndex, CallArgs.data(), static_cast<int32_t>(CallArgs.size()), DelegateResult);
            }

            // 异常传播：被调用方返回-2表示未处理异常
            if (CallRet == -2)
            {
                OutResult = DelegateResult;
                return -2;
            }

            // 多播委托：保留最后一个委托的返回值
            OutResult = DelegateResult;
            LastResult = CallRet;
            Current = Current->Next;
        }

        return LastResult;
    }

    /**
     * 执行 Delegate.Combine 操作，构建多播委托链
     * 语义对应 C# 的 Delegate.Combine(a, b)：
     *  - a 为空时返回 b
     *  - b 为空时返回 a
     *  - a、b 同一对象时返回 a（避免链表成环）
     *  - 否则将 b 追加到 a 链尾，返回 a
     * @param A 第一个委托（链头）
     * @param B 第二个委托（待追加）
     * @return 合并后的委托链头
     */
    static FIrRuntimeValue DelegateCombine(FIrRuntimeValue& A, FIrRuntimeValue& B)
    {
        FIrRuntimeValue Result;
        Result.Obj = nullptr;

        // a 为空，直接返回 b 
        if (A.Obj == nullptr)
        {
            Result.Obj = B.Obj;
            return Result;
        }
        // b 为空，直接返回 a 
        if (B.Obj == nullptr)
        {
            Result.Obj = A.Obj;
            return Result;
        }
        // a、b 同一对象时返回 a，避免链表成环 
        if (A.Obj == B.Obj)
        {
            Result.Obj = A.Obj;
            return Result;
        }

        FIrDelegateData* DataA = GetDelegateData(A.Obj);
        FIrDelegateData* DataB = GetDelegateData(B.Obj);
        if (DataA == nullptr || DataB == nullptr)
        {
            Result.Obj = A.Obj;
            return Result;
        }

        // 遍历到 a 链尾 
        FIrDelegateData* Current = DataA;
        int32_t Guard = 0; // 防止循环链表导致死循环 
        // 同时检查 b 是否已存在于 a 链中，防止追加导致循环链表 
        bool bBInAChain = false;
        // 检查链头是否为 b 
        if (Current == DataB)
        {
            bBInAChain = true;
        }
        while (!bBInAChain && Current->Next != nullptr && Guard < 1024)
        {
            Current = Current->Next;
            ++Guard;
            // 检查当前节点是否为 b 
            if (Current == DataB)
            {
                bBInAChain = true;
            }
        }

        // 若 b 已存在于 a 链中，直接返回 a，避免追加导致循环链表 
        // TODO: 正确的实现应当克隆 b 的链表后再追加，以保留所有委托节点 
        if (bBInAChain)
        {
            Result.Obj = A.Obj;
            return Result;
        }

        // 将 b 追加到 a 链尾 
        Current->Next = DataB;

        Result.Obj = A.Obj;
        return Result;
    }

    /**
     * 执行 Delegate.Remove 操作，从多播委托链中移除最后一个匹配节点
     * 语义对应 C# 的 Delegate.Remove(source, value)：
     *  - source 或 value 为空时返回 source
     *  - 遍历 source 链，找到最后一个与 value 匹配的节点（MethodIndex 和 TargetObj 均相同）
     *  - 从链中移除该节点
     *  - 若被移除的是链头，则返回新的链头（可能为空）
     *  - 否则返回 source
     * @param Source 源委托链
     * @param Value 要移除的委托
     * @return 移除后的委托链头
     */
    static FIrRuntimeValue DelegateRemove(FIrRuntimeValue& Source, FIrRuntimeValue& Value)
    {
        FIrRuntimeValue Result;
        Result.Obj = Source.Obj;

        // source 或 value 为空时直接返回 source 
        if (Source.Obj == nullptr || Value.Obj == nullptr)
        {
            return Result;
        }

        FIrDelegateData* SourceData = GetDelegateData(Source.Obj);
        FIrDelegateData* ValueData = GetDelegateData(Value.Obj);
        if (SourceData == nullptr || ValueData == nullptr)
        {
            return Result;
        }

        // 遍历链表，记录最后一个匹配节点的前驱 
        FIrDelegateData* PrevMatch = nullptr; // 最后一个匹配节点的前驱 
        FIrDelegateData* Prev = nullptr;      // 当前迭代节点的前驱 
        FIrDelegateData* Current = SourceData;
        int32_t Guard = 0; // 防止循环链表导致死循环 
        while (Current != nullptr && Guard < 1024)
        {
            if (Current->MethodIndex == ValueData->MethodIndex &&
                Current->TargetObj == ValueData->TargetObj)
            {
                PrevMatch = Prev; // 更新为当前匹配节点的前驱 
            }
            Prev = Current;
            Current = Current->Next;
            ++Guard;
        }

        // 移除最后一个匹配节点 
        if (PrevMatch != nullptr)
        {
            // 匹配节点不是链头，从链中摘除 
            FIrDelegateData* ToRemove = PrevMatch->Next;
            PrevMatch->Next = ToRemove->Next;
            ToRemove->Next = nullptr;
            // 链头不变，返回 source 
            Result.Obj = Source.Obj;
            return Result;
        }
        else
        {
            // 检查链头本身是否为最后一个匹配节点 
            if (SourceData->MethodIndex == ValueData->MethodIndex &&
                SourceData->TargetObj == ValueData->TargetObj)
            {
                // 链头匹配，新链头为原链头的下一个节点 
                FIrDelegateData* NewHead = SourceData->Next;
                SourceData->Next = nullptr;
                // FIrDelegateData 紧跟在对象头之后，其地址即为对象数据指针 
                Result.Obj = NewHead; // NewHead 为 nullptr 时表示链已空 
                return Result;
            }
            // 未找到匹配节点，返回 source 不变 
            Result.Obj = Source.Obj;
            return Result;
        }
    }

    int32_t FIrInstHandlers::HandleMethodCall(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;
        Result.I4 = 0;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpCall:
        {
            // Operands[0] = 结果寄存器, Operands[1] = 方法定义索引, Operands[2] = 参数数量
            int32_t DestReg = Instr.Operands[0];
            int32_t MethodIdx = Instr.Operands[1];
            int32_t ArgCount = Instr.Operands[2];
            // 从寄存器中收集参数（参数在连续寄存器中，从Operands[3]开始）
            TArray<FIrRuntimeValue> Args(ArgCount);
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                Args[i] = Frame.GetReg(Instr.Operands[3 + i]);
            }

            // Delegate.Combine 拦截：构建多播委托链 
            // C# 的 delegate1 += delegate2 编译为 Delegate.Combine(a, b) 静态调用， 
            // 此处在分发前拦截，直接操作 FIrDelegateData 的 Next 指针构建链表 
            if (ArgCount == 2 && FIrCallDispatcher::IsDelegateCombine(MethodIdx))
            {
                Result = DelegateCombine(Args[0], Args[1]);
                Frame.SetReg(DestReg, Result);
                break;
            }

            // Delegate.Remove 拦截：拆解多播委托链 
            // C# 的 delegate1 -= delegate2 编译为 Delegate.Remove(source, value) 静态调用， 
            // 此处在分发前拦截，从链表中移除最后一个匹配节点 
            if (ArgCount == 2 && FIrCallDispatcher::IsDelegateRemove(MethodIdx))
            {
                Result = DelegateRemove(Args[0], Args[1]);
                Frame.SetReg(DestReg, Result);
                break;
            }

            // IrpCall 用于非虚方法调用，委托 Invoke 始终为虚调用（callvirt）， 
            // 因此此处不做委托检测，避免误将首个参数为委托对象的普通调用重定向到 InvokeDelegate 
            int32_t CallResult = FIrCallDispatcher::DispatchCall(MethodIdx, Args.data(), ArgCount, Result);
            // 跨方法异常传播：被调用方返回 -2 表示未处理异常
            if (CallResult == -2)
            {
                // 异常已由 ExecuteMethod 提升到当前帧的 CurrentException
                // 重置异常类型索引缓存，主循环下一轮会检测到异常
                Frame.ExTypeIndex = -1;
                return 0; // 不推进 PC，主循环下一轮处理异常
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpCallVirt:
        {
            // Operands[0] = 结果寄存器, Operands[1] = 类型索引, Operands[2] = 虚表槽位
            // Operands[3] = 参数数量
            int32_t DestReg = Instr.Operands[0];
            int32_t TypeIdx = Instr.Operands[1];
            int32_t Slot = Instr.Operands[2];
            int32_t ArgCount = Instr.Operands[3];
            TArray<FIrRuntimeValue> Args(ArgCount);
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                Args[i] = Frame.GetReg(Instr.Operands[4 + i]);
            }
            // 委托虚方法调用检测：仅当 Slot == 0 且 Args[0] 为委托对象时，重定向到 InvokeDelegate 
            // 委托类型的 Invoke 方法位于虚表槽位 0（System.Delegate/MulticastDelegate 的第一个虚方法） 
            // 这样可避免对委托对象的 GetHashCode、ToString 等非 Invoke 虚调用被误重定向 
            int32_t CallResult = 0;
            if (Slot == 0 && ArgCount > 0 && Args[0].Obj != nullptr && IsDelegateObject(Args[0].Obj))
            {
                // 委托 Invoke 调用：Args[0]是委托对象，Args[1..N]是目标方法参数
                FIrRuntimeValue* DelegateArgs = (ArgCount > 1) ? &Args[1] : nullptr;
                CallResult = InvokeDelegate(Args[0].Obj, DelegateArgs, ArgCount - 1, Result);
            }
            else
            {
                CallResult = FIrCallDispatcher::DispatchVirtualCall(TypeIdx, Slot, Args.data(), ArgCount, Result);
            }
            // 跨方法异常传播
            if (CallResult == -2)
            {
                Frame.ExTypeIndex = -1;
                return 0;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpNewObjCtor:
        {
            // Operands[0] = 结果寄存器, Operands[1] = 构造函数方法索引, Operands[2] = 参数数量
            int32_t DestReg = Instr.Operands[0];
            int32_t CtorMethodIdx = Instr.Operands[1];
            int32_t ArgCount = Instr.Operands[2];
            TArray<FIrRuntimeValue> Args(ArgCount + 1);
            // Args[0] 预留给 this 指针，由 DispatchCall 内部创建对象后填充
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                Args[i + 1] = Frame.GetReg(Instr.Operands[3 + i]);
            }
            int32_t CallResult = FIrCallDispatcher::DispatchCall(CtorMethodIdx, Args.data(), ArgCount + 1, Result);
            // 跨方法异常传播
            if (CallResult == -2)
            {
                Frame.ExTypeIndex = -1;
                return 0;
            }
            // 委托构造初始化：若构造的对象为委托类型，手动初始化 FIrDelegateData 字段 
            // C# 委托构造函数参数布局：Args[0]=this, Args[1]=target(静态方法为null), Args[2]=函数指针(现为MethodIdx) 
            // stfld 处理器不感知 FIrDelegateData 布局，因此在此统一初始化委托内部数据 
            if (Result.Obj != nullptr && IsDelegateObject(Result.Obj) && ArgCount >= 2)
            {
                FIrDelegateData* DelegData = GetDelegateData(Result.Obj);
                if (DelegData != nullptr)
                {
                    // 目标对象：实例方法为 this 指针，静态方法为 nullptr 
                    DelegData->TargetObj = Args[1].Obj;
                    // 方法定义索引：由 IrpLdFtn 存储在 I4 字段 
                    int32_t DelegateMethodIdx = Args[2].I4;
                    DelegData->MethodIndex = DelegateMethodIdx;
                    // AOT 方法查找函数指针，IR 方法保持 nullptr（InvokeDelegate 会走 DispatchCall） 
                    if (FIrCallDispatcher::IsAotMethod(DelegateMethodIdx))
                    {
                        DelegData->AotFuncPtr = reinterpret_cast<void*>(FIrCallDispatcher::GetAotFunction(DelegateMethodIdx));
                    }
                    else
                    {
                        DelegData->AotFuncPtr = nullptr;
                    }
                    // Invoke 方法定义索引：暂设为 -1，后续调用时再解析 
                    DelegData->InvokeMethodIndex = -1;
                    // 单播委托：链表下一节点为空 
                    DelegData->Next = nullptr;
                }
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpLdFtn:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 方法定义索引
            int32_t DestReg = Instr.Operands[0];
            int32_t MethodIdx = Instr.Operands[1];
            // 仅存储方法索引到 I4 字段，避免联合体字段覆盖 
            // 委托构造时通过 MethodIdx 查找 AOT 函数指针或 IR 方法入口 
            Result.I4 = MethodIdx;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpLdVirtFtn:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 对象寄存器, Operands[2] = 虚表槽位
            int32_t DestReg = Instr.Operands[0];
            int32_t ObjReg = Instr.Operands[1];
            int32_t Slot = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 从对象头获取虚表指针，查找槽位
            FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj) - 1;
            if (Header->VTablePtr != nullptr)
            {
                void** VTable = static_cast<void**>(Header->VTablePtr);
                Result.Ptr = VTable[Slot];
            }
            else
            {
                Result.Ptr = nullptr;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpCallIface:
        {
            // Operands[0] = 结果寄存器, Operands[1] = 类型索引, Operands[2] = 接口方法索引
            // Operands[3] = 参数数量
            int32_t DestReg = Instr.Operands[0];
            int32_t TypeIdx = Instr.Operands[1];
            int32_t IfaceMethodIdx = Instr.Operands[2];
            int32_t ArgCount = Instr.Operands[3];
            TArray<FIrRuntimeValue> Args(ArgCount);
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                Args[i] = Frame.GetReg(Instr.Operands[4 + i]);
            }
            int32_t CallResult = FIrCallDispatcher::DispatchInterfaceCall(TypeIdx, IfaceMethodIdx, Args.data(), ArgCount, Result);
            // 跨方法异常传播
            if (CallResult == -2)
            {
                Frame.ExTypeIndex = -1;
                return 0;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpUeSpawn:
        {
            // Operands[0] = 结果寄存器, Operands[1] = 预制体类型索引, Operands[2] = 实例化数量
            int32_t DestReg = Instr.Operands[0];
            int32_t PrefabTypeIdx = Instr.Operands[1];
            int32_t Count = Instr.Operands[2];
            // 通过Unity互操作桥接器调用Spawn接口实例化预制体
            FUnityNativeHandle SpawnedHandle = FUnityInterop::Get().Spawn(PrefabTypeIdx, Count);
            Result.Ptr = SpawnedHandle;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpCallGeneric:
        {
            // 操作数布局: [DestReg, OriginalMethodIdx, bIsMemberRef, TypeArgCount, TypeArg1..., ArgCount, Arg1...]
            // 使用GetOperand安全访问，支持超过4个操作数的情况 
            int32_t DestReg = Instr.GetOperand(0);
            int32_t OriginalMethodIdx = Instr.GetOperand(1);
            // 读取bIsMemberRef标志：区分OriginalMethodIdx是MethodDef索引还是MemberRef索引 
            int32_t bIsMemberRef = Instr.GetOperand(2);
            int32_t TypeArgCount = Instr.GetOperand(3);

            // 提取类型参数数组
            TArray<int32_t> TypeArgs;
            TypeArgs.reserve(TypeArgCount);
            for (int32_t i = 0; i < TypeArgCount; ++i)
            {
                TypeArgs.push_back(Instr.GetOperand(4 + i));
            }

            // 提取方法参数：参数数量紧跟在类型参数之后
            int32_t ArgBaseIdx = 4 + TypeArgCount;
            int32_t ArgCount = Instr.GetOperand(ArgBaseIdx);

            // 收集参数值（参数寄存器索引从 ArgBaseIdx + 1 开始）
            TArray<FIrRuntimeValue> Args;
            Args.reserve(ArgCount);
            for (int32_t i = 0; i < ArgCount; ++i)
            {
                int32_t ArgReg = Instr.GetOperand(ArgBaseIdx + 1 + i);
                Args.push_back(Frame.GetReg(ArgReg));
            }

            // 调用泛型方法分发：通过泛型方法缓存查找或创建实例化方法后执行
            // 传递bIsMemberRef标志，使分发器能够区分MethodDef和MemberRef索引 
            int32_t CallResult = FIrCallDispatcher::DispatchGenericCall(
                OriginalMethodIdx,
                bIsMemberRef != 0,
                TypeArgs.data(),
                TypeArgCount,
                Args.data(),
                ArgCount,
                Result);

            // 跨方法异常传播：被调用方返回 -2 表示未处理异常
            if (CallResult == -2)
            {
                // 异常已由 ExecuteMethod 提升到当前帧的 CurrentException
                // 重置异常类型索引缓存，主循环下一轮会检测到异常
                Frame.ExTypeIndex = -1;
                return 0; // 不推进 PC，主循环下一轮处理异常
            }

            // 存储返回值（DestReg >= 0 表示有返回值寄存器，-1 表示 void 方法）
            if (DestReg >= 0)
            {
                Frame.SetReg(DestReg, Result);
            }
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 控制流指令 =====

    int32_t FIrInstHandlers::HandleControlFlow(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpBr:
        {
            // Operands[0] = 跳转目标偏移
            int32_t Target = Instr.Operands[0];
            Frame.SetPC(Target);
            return 0; // 分支指令不自动推进PC
        }

        case EIrpOpcode::IrpBrTrue:
        {
            // Operands[0] = 条件寄存器, Operands[1] = 跳转目标偏移
            int32_t CondReg = Instr.Operands[0];
            int32_t Target = Instr.Operands[1];
            FIrRuntimeValue& CondVal = Frame.GetReg(CondReg);
            bool bIsTrue = (CondVal.I4 != 0) || (CondVal.Ptr != nullptr);
            if (bIsTrue)
            {
                Frame.SetPC(Target);
                return 0;
            }
            break;
        }

        case EIrpOpcode::IrpBrFalse:
        {
            // Operands[0] = 条件寄存器, Operands[1] = 跳转目标偏移
            int32_t CondReg = Instr.Operands[0];
            int32_t Target = Instr.Operands[1];
            FIrRuntimeValue& CondVal = Frame.GetReg(CondReg);
            bool bIsFalse = (CondVal.I4 == 0) && (CondVal.Ptr == nullptr);
            if (bIsFalse)
            {
                Frame.SetPC(Target);
                return 0;
            }
            break;
        }

        case EIrpOpcode::IrpSwitch:
        {
            // Operands[0] = 值寄存器, Operands[1] = case数量N
            // 后续Operands[2..2+N-1]为各case的跳转目标
            int32_t ValueReg = Instr.Operands[0];
            int32_t CaseCount = Instr.Operands[1];
            FIrRuntimeValue& SwitchVal = Frame.GetReg(ValueReg);
            int32_t Index = SwitchVal.I4;
            if (Index >= 0 && Index < CaseCount)
            {
                int32_t Target = Instr.Operands[2 + Index];
                Frame.SetPC(Target);
                return 0;
            }
            // 越界则fall through（default case）
            break;
        }

        case EIrpOpcode::IrpRet:
        {
            // 返回指令，由解释器主循环检测处理
            // Operands[0] = 返回值寄存器（-1表示void）
            return 0;
        }

        case EIrpOpcode::IrpNop:
        {
            // 空操作
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 类型操作指令 =====

    // 判断对象运行时类型是否与目标类型兼容（含继承链与接口继承）
    static bool IsTypeCompatible(int32_t ObjTypeIdx, int32_t TargetTypeIdx, int32_t Depth = 0)
    {
        // 递归深度限制，防止循环接口继承导致栈溢出 
        if (Depth > 64)
        {
            return false;
        }

        // 精确匹配
        if (ObjTypeIdx == TargetTypeIdx)
        {
            return true;
        }
        if (ObjTypeIdx < 0 || TargetTypeIdx < 0)
        {
            return false;
        }

        // 获取解释器实例以访问类型注册表
        FIrInterpreter* Interpreter = FIrCallDispatcher::GetInterpreter();
        if (Interpreter == nullptr)
        {
            return false;
        }

        // 沿继承链向上查找
        int32_t Current = ObjTypeIdx;
        int32_t Guard = 0; // 防止循环继承导致死循环
        while (Current >= 0 && Guard < 1024)
        {
            if (Current == TargetTypeIdx)
            {
                return true;
            }
            FIrTypeEntry* Entry = Interpreter->FindTypeEntry(Current);
            if (Entry == nullptr)
            {
                break;
            }
            // 检查接口实现（含接口继承，递归检查每个接口的兼容性）
            for (int32_t IfaceIdx : Entry->InterfaceIndices)
            {
                if (IsTypeCompatible(IfaceIdx, TargetTypeIdx, Depth + 1))
                {
                    return true;
                }
            }
            Current = Entry->ParentTypeIndex;
            ++Guard;
        }

        return false;
    }

    int32_t FIrInstHandlers::HandleTypeOp(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;
        Result.I4 = 0;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpIsInst:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 对象寄存器, Operands[2] = 目标类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t ObjReg = Instr.Operands[1];
            int32_t TargetTypeIdx = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                Result.Obj = nullptr;
            }
            else
            {
                // 检查对象的运行时类型是否兼容目标类型
                FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj) - 1;
                // TODO: 完整的类型兼容性检查（含继承链和接口）
                if (IsTypeCompatible(Header->TypeDefIndex, TargetTypeIdx))
                {
                    Result.Obj = ObjVal.Obj;
                }
                else
                {
                    Result.Obj = nullptr;
                }
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpCastClass:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 对象寄存器, Operands[2] = 目标类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t ObjReg = Instr.Operands[1];
            int32_t TargetTypeIdx = Instr.Operands[2];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            if (ObjVal.Obj == nullptr)
            {
                Result.Obj = nullptr;
            }
            else
            {
                FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj) - 1;
                // TODO: 完整的类型兼容性检查
                if (IsTypeCompatible(Header->TypeDefIndex, TargetTypeIdx))
                {
                    Result.Obj = ObjVal.Obj;
                }
                else
                {
                    ThrowInvalidCastException(Frame);
                    return 0;
                }
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpBox:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 源寄存器, Operands[2] = 类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            int32_t TypeIdx = Instr.Operands[2];
            FIrRuntimeValue& SrcVal = Frame.GetReg(SrcReg);
            // 在堆上分配装箱对象，复制值类型数据
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            int32_t ValueSize = sizeof(FIrRuntimeValue);
            void* VTablePtr = nullptr;
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    ValueSize = TypeInfo->InstanceSize;
                    VTablePtr = TypeInfo->VTablePtr;
                }
            }
            // 分配装箱对象
            void* BoxPtr = FIrObjectAllocator::Get().Allocate(TypeIdx, ValueSize);
            if (BoxPtr != nullptr)
            {
                // 初始化对象头
                FIrRuntimeObjectHeader* Header = FIrObjectAllocator::GetObjectHeader(BoxPtr);
                Header->TypeDefIndex = TypeIdx;
                Header->VTablePtr = VTablePtr;
                Header->MonitorLock = 0;
                Header->RefCount = 0;
                // 复制值类型数据到装箱对象的数据区域
                std::memcpy(BoxPtr, &SrcVal, ValueSize);
            }
            Result.Obj = BoxPtr;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpUnbox:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 源寄存器, Operands[2] = 类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            int32_t TypeIdx = Instr.Operands[2];
            FIrRuntimeValue& SrcVal = Frame.GetReg(SrcReg);
            if (SrcVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 从装箱对象中提取值类型数据
            // 装箱对象的数据区域（Header之后）即为值类型数据
            // Unbox返回指向箱内值类型数据的指针（用于后续ldobj操作）
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            int32_t ValueSize = sizeof(FIrRuntimeValue);
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    ValueSize = TypeInfo->InstanceSize;
                }
            }
            // 复制值类型数据从装箱对象的数据区域到结果寄存器
            std::memcpy(&Result, SrcVal.Obj, ValueSize);
            Frame.SetReg(DestReg, Result);
            (void)TypeIdx;
            break;
        }

        case EIrpOpcode::IrpSizeof:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t TypeIdx = Instr.Operands[1];
            // 从类型注册表获取类型大小
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            int32_t InstanceSize = 0;
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(TypeIdx);
                if (TypeInfo != nullptr)
                {
                    InstanceSize = TypeInfo->InstanceSize;
                }
            }
            Result.I4 = InstanceSize;
            Frame.SetReg(DestReg, Result);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 数组操作指令 =====

    int32_t FIrInstHandlers::HandleArrayOp(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;
        Result.I4 = 0;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpNewArr:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 元素类型索引, Operands[2] = 长度寄存器
            int32_t DestReg = Instr.Operands[0];
            int32_t ElemTypeIdx = Instr.Operands[1];
            int32_t LenReg = Instr.Operands[2];
            FIrRuntimeValue& LenVal = Frame.GetReg(LenReg);
            int32_t Length = LenVal.I4;
            if (Length < 0)
            {
                ThrowOverflowException(Frame);
                return 0;
            }
            // 分配托管数组对象（包含对象头 + 长度 + 元素数据）
            void* ArrPtr = FIrObjectAllocator::Get().AllocateArray(ElemTypeIdx, Length);
            Result.Obj = ArrPtr;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpLdElem:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 数组寄存器, Operands[2] = 索引寄存器
            int32_t DestReg = Instr.Operands[0];
            int32_t ArrReg = Instr.Operands[1];
            int32_t IdxReg = Instr.Operands[2];
            FIrRuntimeValue& ArrVal = Frame.GetReg(ArrReg);
            FIrRuntimeValue& IdxVal = Frame.GetReg(IdxReg);
            if (ArrVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            int32_t Index = IdxVal.I4;
            // 获取数组长度并检查索引越界
            int32_t ArrLength = FIrObjectAllocator::GetArrayLength(ArrVal.Obj);
            if (Index < 0 || Index >= ArrLength)
            {
                ThrowIndexOutOfRangeException(Frame);
                return 0;
            }
            // 根据元素类型大小计算偏移
            // 数组数据区布局: [Length:int32][Elements...]
            FIrRuntimeObjectHeader* ArrHeader = FIrObjectAllocator::GetObjectHeader(ArrVal.Obj);
            int32_t ElemTypeIdx = ArrHeader->TypeDefIndex;
            int32_t ElemSize = static_cast<int32_t>(sizeof(void*)); // 引用类型默认指针大小
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(ElemTypeIdx);
                if (TypeInfo != nullptr && TypeInfo->Flags.bIsValueType)
                {
                    ElemSize = TypeInfo->InstanceSize;
                }
            }
            uint8_t* DataStart = static_cast<uint8_t*>(FIrObjectAllocator::GetArrayElements(ArrVal.Obj));
            std::memcpy(&Result, DataStart + Index * ElemSize, ElemSize);
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStElem:
        {
            // Operands[0] = 数组寄存器, Operands[1] = 索引寄存器, Operands[2] = 值寄存器
            int32_t ArrReg = Instr.Operands[0];
            int32_t IdxReg = Instr.Operands[1];
            int32_t ValReg = Instr.Operands[2];
            FIrRuntimeValue& ArrVal = Frame.GetReg(ArrReg);
            FIrRuntimeValue& IdxVal = Frame.GetReg(IdxReg);
            FIrRuntimeValue& ValVal = Frame.GetReg(ValReg);
            if (ArrVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            int32_t Index = IdxVal.I4;
            // 检查索引越界
            int32_t ArrLength = FIrObjectAllocator::GetArrayLength(ArrVal.Obj);
            if (Index < 0 || Index >= ArrLength)
            {
                ThrowIndexOutOfRangeException(Frame);
                return 0;
            }
            // 根据元素类型大小计算偏移
            FIrRuntimeObjectHeader* ArrHeader = FIrObjectAllocator::GetObjectHeader(ArrVal.Obj);
            int32_t ElemTypeIdx = ArrHeader->TypeDefIndex;
            int32_t ElemSize = static_cast<int32_t>(sizeof(void*)); // 引用类型默认指针大小
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(ElemTypeIdx);
                if (TypeInfo != nullptr && TypeInfo->Flags.bIsValueType)
                {
                    ElemSize = TypeInfo->InstanceSize;
                }
            }
            uint8_t* DataStart = static_cast<uint8_t*>(FIrObjectAllocator::GetArrayElements(ArrVal.Obj));
            std::memcpy(DataStart + Index * ElemSize, &ValVal, ElemSize);
            break;
        }

        case EIrpOpcode::IrpLdLen:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 数组寄存器
            int32_t DestReg = Instr.Operands[0];
            int32_t ArrReg = Instr.Operands[1];
            FIrRuntimeValue& ArrVal = Frame.GetReg(ArrReg);
            if (ArrVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 通过ObjectAllocator获取数组长度
            int32_t Length = FIrObjectAllocator::GetArrayLength(ArrVal.Obj);
            Result.I4 = Length;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpLdElemAddr:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 数组寄存器, Operands[2] = 索引寄存器
            int32_t DestReg = Instr.Operands[0];
            int32_t ArrReg = Instr.Operands[1];
            int32_t IdxReg = Instr.Operands[2];
            FIrRuntimeValue& ArrVal = Frame.GetReg(ArrReg);
            FIrRuntimeValue& IdxVal = Frame.GetReg(IdxReg);
            if (ArrVal.Obj == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            int32_t Index = IdxVal.I4;
            // 检查索引越界
            int32_t ArrLength = FIrObjectAllocator::GetArrayLength(ArrVal.Obj);
            if (Index < 0 || Index >= ArrLength)
            {
                ThrowIndexOutOfRangeException(Frame);
                return 0;
            }
            // 根据元素类型大小计算偏移
            FIrRuntimeObjectHeader* ArrHeader = FIrObjectAllocator::GetObjectHeader(ArrVal.Obj);
            int32_t ElemTypeIdx = ArrHeader->TypeDefIndex;
            int32_t ElemSize = static_cast<int32_t>(sizeof(void*)); // 引用类型默认指针大小
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            if (TypeReg != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(ElemTypeIdx);
                if (TypeInfo != nullptr && TypeInfo->Flags.bIsValueType)
                {
                    ElemSize = TypeInfo->InstanceSize;
                }
            }
            uint8_t* DataStart = static_cast<uint8_t*>(FIrObjectAllocator::GetArrayElements(ArrVal.Obj));
            Result.Ptr = DataStart + Index * ElemSize;
            Frame.SetReg(DestReg, Result);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 间接访问指令 =====

    int32_t FIrInstHandlers::HandleIndirect(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;
        Result.I4 = 0;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpLdInd:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 地址寄存器
            int32_t DestReg = Instr.Operands[0];
            int32_t AddrReg = Instr.Operands[1];
            FIrRuntimeValue& AddrVal = Frame.GetReg(AddrReg);
            if (AddrVal.Ptr == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 根据结果类型决定读取大小
            switch (Instr.ResultType)
            {
            case EIrpStackType::I4:
                std::memcpy(&Result.I4, AddrVal.Ptr, sizeof(int32_t));
                break;
            case EIrpStackType::I8:
                std::memcpy(&Result.I8, AddrVal.Ptr, sizeof(int64_t));
                break;
            case EIrpStackType::R4:
                std::memcpy(&Result.R4, AddrVal.Ptr, sizeof(float));
                break;
            case EIrpStackType::R8:
                std::memcpy(&Result.R8, AddrVal.Ptr, sizeof(double));
                break;
            case EIrpStackType::Ptr:
            case EIrpStackType::Ref:
                std::memcpy(&Result.Ptr, AddrVal.Ptr, sizeof(void*));
                break;
            default:
                std::memcpy(&Result, AddrVal.Ptr, sizeof(FIrRuntimeValue));
                break;
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStInd:
        {
            // Operands[0] = 地址寄存器, Operands[1] = 值寄存器
            int32_t AddrReg = Instr.Operands[0];
            int32_t ValReg = Instr.Operands[1];
            FIrRuntimeValue& AddrVal = Frame.GetReg(AddrReg);
            FIrRuntimeValue& ValVal = Frame.GetReg(ValReg);
            if (AddrVal.Ptr == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            switch (Instr.ResultType)
            {
            case EIrpStackType::I4:
                std::memcpy(AddrVal.Ptr, &ValVal.I4, sizeof(int32_t));
                break;
            case EIrpStackType::I8:
                std::memcpy(AddrVal.Ptr, &ValVal.I8, sizeof(int64_t));
                break;
            case EIrpStackType::R4:
                std::memcpy(AddrVal.Ptr, &ValVal.R4, sizeof(float));
                break;
            case EIrpStackType::R8:
                std::memcpy(AddrVal.Ptr, &ValVal.R8, sizeof(double));
                break;
            case EIrpStackType::Ptr:
            case EIrpStackType::Ref:
                std::memcpy(AddrVal.Ptr, &ValVal.Ptr, sizeof(void*));
                break;
            default:
                std::memcpy(AddrVal.Ptr, &ValVal, sizeof(FIrRuntimeValue));
                break;
            }
            break;
        }

        case EIrpOpcode::IrpLdObj:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 地址寄存器, Operands[2] = 大小
            int32_t DestReg = Instr.Operands[0];
            int32_t AddrReg = Instr.Operands[1];
            int32_t Size = Instr.Operands[2];
            FIrRuntimeValue& AddrVal = Frame.GetReg(AddrReg);
            if (AddrVal.Ptr == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            // 值类型按大小复制
            if (Size <= static_cast<int32_t>(sizeof(FIrRuntimeValue)))
            {
                std::memcpy(&Result, AddrVal.Ptr, Size);
            }
            else
            {
                // 大值类型只复制前8字节
                std::memcpy(&Result, AddrVal.Ptr, sizeof(FIrRuntimeValue));
            }
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpStObj:
        {
            // Operands[0] = 地址寄存器, Operands[1] = 值寄存器, Operands[2] = 大小
            int32_t AddrReg = Instr.Operands[0];
            int32_t ValReg = Instr.Operands[1];
            int32_t Size = Instr.Operands[2];
            FIrRuntimeValue& AddrVal = Frame.GetReg(AddrReg);
            FIrRuntimeValue& ValVal = Frame.GetReg(ValReg);
            if (AddrVal.Ptr == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            if (Size <= static_cast<int32_t>(sizeof(FIrRuntimeValue)))
            {
                std::memcpy(AddrVal.Ptr, &ValVal, Size);
            }
            else
            {
                std::memcpy(AddrVal.Ptr, &ValVal, sizeof(FIrRuntimeValue));
            }
            break;
        }

        case EIrpOpcode::IrpCopyObj:
        {
            // Operands[0] = 目标地址寄存器, Operands[1] = 源地址寄存器, Operands[2] = 大小
            int32_t DstReg = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            int32_t Size = Instr.Operands[2];
            FIrRuntimeValue& DstVal = Frame.GetReg(DstReg);
            FIrRuntimeValue& SrcVal = Frame.GetReg(SrcReg);
            if (DstVal.Ptr == nullptr || SrcVal.Ptr == nullptr)
            {
                ThrowNullReferenceException(Frame);
                return 0;
            }
            std::memcpy(DstVal.Ptr, SrcVal.Ptr, Size);
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== 异常处理指令 =====

    int32_t FIrInstHandlers::HandleException(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpThrow:
        {
            // Operands[0] = 异常对象寄存器
            int32_t ExReg = Instr.Operands[0];
            FIrRuntimeValue& ExVal = Frame.GetReg(ExReg);

            if (ExVal.Obj != nullptr)
            {
                // 异常对象已存在，直接设置到 CurrentException
                Frame.CurrentException = ExVal.Obj;
            }
            else
            {
                // 异常对象为空，分配一个 System.NullReferenceException 作为替代
                // CIL 规范中 throw null 等价于抛出 NullReferenceException
                AllocateAndThrowException(Frame, "System.NullReferenceException");
            }
            // 重置异常类型索引缓存，强制主循环重新计算
            Frame.ExTypeIndex = -1;
            // 异常由解释器主循环检测并查找处理器
            break;
        }

        case EIrpOpcode::IrpLeave:
        {
            // Operands[0] = 离开目标偏移
            int32_t Target = Instr.Operands[0];
            Frame.bInFinally = false;
            Frame.PendingLeaveTarget = Target;

            // 查找包含当前 PC 的最内层 finally 处理器
            // Leave 跳出 try 块时需先执行路径上所有的 finally 块
            const FIrpSerializedExHandler* PendingFinally = nullptr;
            if (Frame.ExHandlers != nullptr && Frame.ExHandlerCount > 0)
            {
                for (int32_t i = 0; i < Frame.ExHandlerCount; ++i)
                {
                    const FIrpSerializedExHandler& Handler = Frame.ExHandlers[i];
                    // 仅匹配 Finally 类型（Fault 不在 Leave 路径上执行）
                    if (Frame.PC >= Handler.TryStart && Frame.PC < Handler.TryEnd
                        && Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Finally))
                    {
                        // 异常处理表按 ECMA-335 规范排列：内层先声明
                        // 取第一个匹配的即为最内层 finally
                        PendingFinally = &Handler;
                        break;
                    }
                }
            }

            if (PendingFinally != nullptr)
            {
                // 有 finally 需要先执行：保存 Leave 最终目标，跳转到 finally 块
                Frame.FinallyReturnPC = Target;
                Frame.bInFinally = true;
                Frame.SetPC(PendingFinally->HandlerStart);
            }
            else
            {
                // 无 finally：直接跳转到 Leave 目标
                Frame.PendingLeaveTarget = -1;
                Frame.SetPC(Target);
            }
            return 0; // 分支指令不自动推进PC
        }

        case EIrpOpcode::IrpEndFinally:
        {
            // 结束 finally 块，根据进入路径决定恢复行为
            Frame.bInFinally = false;

            if (Frame.bInFault)
            {
                // fault 块结束：fault 仅在异常时执行，结束后继续向上抛出异常
                // 不跳转 FinallyReturnPC，让主循环重新检测 CurrentException 并查找处理器
                Frame.bInFault = false;
                // CurrentException 保持不变，主循环下一轮会检测到
            }
            else if (Frame.CurrentException != nullptr)
            {
                // 异常路径下的 finally 结束：继续向上查找处理器
                // 不跳 FinallyReturnPC，让主循环重新分发异常
                // CurrentException 保持不变
            }
            else
            {
                // 正常路径下的 finally 结束：跳回 Leave 保存的目标
                if (Frame.FinallyReturnPC >= 0)
                {
                    int32_t ReturnPC = Frame.FinallyReturnPC;
                    Frame.FinallyReturnPC = -1;
                    Frame.SetPC(ReturnPC);

                    // 多层 finally 级联检查：跳转目标可能还在外层 finally 的 try 块内
                    // 需要继续执行外层的 finally 块
                    // 注意：Leave 的目标 PC 不会在刚执行完的 finally 的 try 块内（否则会无限循环）
                    // 所以无需排除刚执行完的 finally
                    if (Frame.ExHandlers != nullptr && Frame.ExHandlerCount > 0)
                    {
                        for (int32_t i = 0; i < Frame.ExHandlerCount; ++i)
                        {
                            const FIrpSerializedExHandler& Handler = Frame.ExHandlers[i];
                            if (ReturnPC >= Handler.TryStart && ReturnPC < Handler.TryEnd
                                && Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Finally))
                            {
                                // 发现外层 finally：保存最终目标，跳转到外层 finally
                                Frame.FinallyReturnPC = Frame.PendingLeaveTarget;
                                Frame.bInFinally = true;
                                Frame.SetPC(Handler.HandlerStart);
                                return 0; // 已手动设置PC
                            }
                        }
                    }

                    // 无更多外层 finally：清除 pending leave 标记
                    Frame.PendingLeaveTarget = -1;
                    return 0; // 已手动设置PC
                }
                // FinallyReturnPC 无效，让主循环处理
            }
            break;
        }

        case EIrpOpcode::IrpBeginCatch:
        {
            // Operands[0] = 异常对象目标寄存器, Operands[1] = catch类型索引
            int32_t DestReg = Instr.Operands[0];
            FIrRuntimeValue Result;
            Result.Obj = Frame.CurrentException;
            Frame.SetReg(DestReg, Result);
            Frame.CurrentException = nullptr;
            Frame.ExTypeIndex = -1;
            Frame.ActiveFilterHandlerIdx = -1; // 清除 filter 标记
            break;
        }

        case EIrpOpcode::IrpEndCatch:
        {
            // 结束 catch 块
            Frame.CurrentException = nullptr;
            Frame.ExTypeIndex = -1;
            break;
        }

        case EIrpOpcode::IrpRethrow:
        {
            // 重新抛出当前异常
            if (Frame.CurrentException != nullptr)
            {
                // CurrentException 保持不变，由解释器主循环检测
                // 重置异常类型索引缓存，强制主循环重新计算
                Frame.ExTypeIndex = -1;
            }
            else
            {
                // 当前没有异常却执行 rethrow，分配 System.InvalidOperationException
                AllocateAndThrowException(Frame, "System.InvalidOperationException");
            }
            break;
        }

        case EIrpOpcode::IrpBeginFilter:
        {
            // 进入 filter 块：将当前异常对象压入求值栈（存入目标寄存器）
            // Operands[0] = 异常对象目标寄存器
            int32_t DestReg = Instr.Operands[0];
            FIrRuntimeValue Result;
            Result.Obj = Frame.CurrentException;
            Frame.SetReg(DestReg, Result);
            // 注意：filter 执行期间 CurrentException 必须保留
            // 因为 filter 失败后还要继续匹配其他处理器
            // filter 成功进入 catch 时 IrpBeginCatch 会从 CurrentException 取异常
            break;
        }

        case EIrpOpcode::IrpEndFilter:
        {
            // 结束 filter 块：根据栈顶值决定进入 catch 或继续查找
            // Operands[0] = filter 结果寄存器（非零表示匹配成功）
            int32_t ResultReg = Instr.Operands[0];
            FIrRuntimeValue& FilterResult = Frame.GetReg(ResultReg);

            if (FilterResult.I4 != 0)
            {
                // filter 返回 true：设置 bFilterMatched 标志
                // 主循环检测到 bFilterMatched 后会跳转到对应 catch 块的 HandlerStart
                // ActiveFilterHandlerIdx 保持不变，记录是哪个 filter 成功了
                Frame.bFilterMatched = true;
                // CurrentException 保持不变（catch 块的 BeginCatch 会取走异常）
            }
            else
            {
                // filter 返回 false：保留 ActiveFilterHandlerIdx
                // 主循环下一轮会从 ActiveFilterHandlerIdx + 1 继续查找下一个处理器
                // CurrentException 必须保留（filter 不消费异常）
                // bFilterMatched 保持 false
            }
            break;
        }

        default:
            break;
        }

        return 0;
    }

    // ===== Unity 特有指令 =====

    int32_t FIrInstHandlers::HandleUnity(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        FIrRuntimeValue Result;
        Result.I4 = 0;

        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpUeGetComponent:
        {
            // Operands[0] = 目标寄存器, Operands[1] = GameObject寄存器, Operands[2] = 组件类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t GoReg = Instr.Operands[1];
            int32_t TypeIdx = Instr.Operands[2];
            FIrRuntimeValue& GoVal = Frame.GetReg(GoReg);
            // 从运行时值获取Unity原生对象句柄
            FUnityNativeHandle GoHandle = GoVal.Ptr;
            // 通过Unity互操作桥接器调用GetComponent接口
            FUnityNativeHandle ComponentHandle = FUnityInterop::Get().GetComponent(GoHandle, TypeIdx);
            Result.Ptr = ComponentHandle;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpUeAddComponent:
        {
            // Operands[0] = 目标寄存器, Operands[1] = GameObject寄存器, Operands[2] = 组件类型索引
            int32_t DestReg = Instr.Operands[0];
            int32_t GoReg = Instr.Operands[1];
            int32_t TypeIdx = Instr.Operands[2];
            FIrRuntimeValue& GoVal = Frame.GetReg(GoReg);
            // 从运行时值获取Unity原生对象句柄
            FUnityNativeHandle GoHandle = GoVal.Ptr;
            // 通过Unity互操作桥接器调用AddComponent接口
            FUnityNativeHandle ComponentHandle = FUnityInterop::Get().AddComponent(GoHandle, TypeIdx);
            Result.Ptr = ComponentHandle;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpUeSendMessage:
        {
            // Operands[0] = GameObject寄存器, Operands[1] = 方法名字符串索引, Operands[2] = 参数字符串索引
            int32_t GoReg = Instr.Operands[0];
            int32_t MethodNameStrIdx = Instr.Operands[1];
            int32_t ParamStrIdx = Instr.Operands[2];
            FIrRuntimeValue& GoVal = Frame.GetReg(GoReg);
            // 从运行时值获取Unity原生对象句柄
            FUnityNativeHandle GoHandle = GoVal.Ptr;
            // 从全局字符串表查找方法名和参数字符串
            FString MethodName = FIrInterpreter::FindStringGlobal(MethodNameStrIdx);
            FString Param = FIrInterpreter::FindStringGlobal(ParamStrIdx);
            // 通过Unity互操作桥接器调用SendMessage接口
            FUnityInterop::Get().SendMessage(GoHandle, MethodName.c_str(), Param.c_str());
            break;
        }

        case EIrpOpcode::IrpUeCoroutineYield:
        {
            // Operands[0] = yield值寄存器
            int32_t ValReg = Instr.Operands[0];
            FIrRuntimeValue& ValVal = Frame.GetReg(ValReg);
            // TODO: 协程yield实现，需要序列化当前帧状态以便后续恢复
            // 当前为空操作实现，输出警告日志提示未实现
            std::fprintf(stderr, "[ir2cpp] Warning: IrpUeCoroutineYield is not implemented, yield operation is no-op.\n");
            (void)ValVal;
            break;
        }

        case EIrpOpcode::IrpUeCoroutineResume:
        {
            // Operands[0] = 协程句柄寄存器
            int32_t HandleReg = Instr.Operands[0];
            FIrRuntimeValue& HandleVal = Frame.GetReg(HandleReg);
            // TODO: 协程恢复执行，需要反序列化之前保存的帧状态
            // 当前为空操作实现，输出警告日志提示未实现
            std::fprintf(stderr, "[ir2cpp] Warning: IrpUeCoroutineResume is not implemented, resume operation is no-op.\n");
            (void)HandleVal;
            break;
        }

        case EIrpOpcode::IrpUeObjectInstantiate:
        {
            // Operands[0] = 目标寄存器, Operands[1] = 源对象寄存器, Operands[2] = 实例化数量
            int32_t DestReg = Instr.Operands[0];
            int32_t SrcReg = Instr.Operands[1];
            int32_t Count = Instr.Operands[2];
            FIrRuntimeValue& SrcVal = Frame.GetReg(SrcReg);
            // 从运行时值获取Unity原生对象句柄
            FUnityNativeHandle SrcHandle = SrcVal.Ptr;
            // 通过Unity互操作桥接器调用Instantiate接口
            FUnityNativeHandle InstancedHandle = FUnityInterop::Get().Instantiate(SrcHandle, Count);
            Result.Ptr = InstancedHandle;
            Frame.SetReg(DestReg, Result);
            break;
        }

        case EIrpOpcode::IrpUeDestroy:
        {
            // Operands[0] = 对象寄存器, Operands[1] = 延迟时间寄存器
            int32_t ObjReg = Instr.Operands[0];
            int32_t DelayReg = Instr.Operands[1];
            FIrRuntimeValue& ObjVal = Frame.GetReg(ObjReg);
            FIrRuntimeValue& DelayVal = Frame.GetReg(DelayReg);
            // 从运行时值获取Unity原生对象句柄
            FUnityNativeHandle ObjHandle = ObjVal.Ptr;
            // 从运行时值读取延迟时间（浮点秒数）
            float Delay = DelayVal.R4;
            // 通过Unity互操作桥接器调用Destroy接口
            FUnityInterop::Get().Destroy(ObjHandle, Delay);
            break;
        }

        default:
            break;
        }

        return 0;
    }

} // namespace ir2cpp_runtime
