#include "Interpreter/ThreadedInterpreter.h"
#include "Interpreter/StackFrame.h"
#include "Interpreter/CallDispatcher.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/InlineCacheManager.h"
#include "Metadata/MetadataTypes.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrMethod.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/TextProperty.h"
#include "UObject/ScriptArray.h"
#include "UObject/ScriptDelegates.h"

// ===== 辅助函数（与 InstHandlers.cpp 保持一致） =====

/**
 * 将 EIrTypeKind 转换为 EIrpStackType，用于参数类型分派读取寄存器
 */
static EIrpStackType ThreadedIrTypeKindToStackType(EIrTypeKind Kind)
{
    switch (Kind)
    {
    case EIrTypeKind::I4:   return EIrpStackType::I4;
    case EIrTypeKind::I8:   return EIrpStackType::I8;
    case EIrTypeKind::R4:   return EIrpStackType::R4;
    case EIrTypeKind::R8:   return EIrpStackType::R8;
    case EIrTypeKind::Ptr:  return EIrpStackType::Ptr;
    case EIrTypeKind::ByRef:
    case EIrTypeKind::Ref:  return EIrpStackType::Ref;
    case EIrTypeKind::ValueType: return EIrpStackType::ValueType;
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::FnPtr:
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return EIrpStackType::Obj;
    default:
        return EIrpStackType::Ref;
    }
}

/**
 * 根据参数类型从正确的寄存器中读取参数值，存入 void* 数组
 */
static void ThreadedReadArgFromReg(FIrStackFrame& Frame, int32_t RegIndex, EIrpStackType ParamType,
                                    void*& OutArg, double& FloatBuf)
{
    switch (ParamType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        OutArg = reinterpret_cast<void*>(Frame.GetIntReg(RegIndex));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        FloatBuf = Frame.GetFloatReg(RegIndex);
        OutArg = &FloatBuf;
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
    default:
        OutArg = Frame.GetRefReg(RegIndex);
        break;
    }
}

/**
 * 根据方法定义的 ParamTypes 收集所有参数到 void* 数组
 */
static void ThreadedCollectArgsByType(FIrStackFrame& Frame, FIrMethodDef* MethodDef,
                                       int32_t ArgCount, void** OutArgs, double* FloatBufs)
{
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        EIrpStackType ParamType = EIrpStackType::Ref;
        if (MethodDef && i < MethodDef->ParamTypes.Num())
        {
            ParamType = ThreadedIrTypeKindToStackType(MethodDef->ParamTypes[i]);
        }
        ThreadedReadArgFromReg(Frame, i, ParamType, OutArgs[i], FloatBufs[i]);
    }
}

// ===== Threaded 指令处理函数 =====
// 每个处理函数签名：void Handler(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
// 处理函数内直接操作 Frame 的寄存器，函数返回后 Ip 已更新到下一条指令

/** 载入 32 位整数常量（快速路径） */
static void HandleLdcI4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = FIrThreadedInterpreter::ReadInt64(IrCode, Ip);
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 载入 64 位整数常量 */
static void HandleLdcI8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = FIrThreadedInterpreter::ReadInt64(IrCode, Ip);
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
}

/** 载入 32 位浮点常量 */
static void HandleLdcR4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    float FVal = FIrThreadedInterpreter::ReadFloat(IrCode, Ip);
    Frame.SetFloatReg(DstReg, static_cast<double>(FVal));
    Frame.SetRegType(DstReg, EIrpStackType::R4);
}

/** 载入 64 位浮点常量 */
static void HandleLdcR8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    double DVal = FIrThreadedInterpreter::ReadDouble(IrCode, Ip);
    Frame.SetFloatReg(DstReg, DVal);
    Frame.SetRegType(DstReg, EIrpStackType::R8);
}

/** 载入 null 引用（快速路径） */
static void HandleLdNull(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetRefReg(DstReg, nullptr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** 载入字符串常量 */
static void HandleLdStr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t StringRef = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (Ctx)
    {
        FString StrValue = Ctx->GetString(StringRef);
        int32_t StrIndex = Frame.OwnedStrings.Add(MoveTemp(StrValue));
        Frame.SetRefReg(DstReg, &Frame.OwnedStrings[StrIndex]);
    }
    else
    {
        Frame.SetRefReg(DstReg, nullptr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** 加法（快速路径） */
static void HandleAdd(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 + V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        /* 整数快速路径：直接读取寄存器缓存 */
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        Frame.SetIntReg(DstReg, V1 + V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
}

/** 减法 */
static void HandleSub(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 - V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        Frame.SetIntReg(DstReg, V1 - V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
}

/** 乘法 */
static void HandleMul(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 * V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        Frame.SetIntReg(DstReg, V1 * V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
}

/** 有符号除法 */
static void HandleDiv(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        if (V2 == 0.0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
        Frame.SetFloatReg(DstReg, V1 / V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        if (V2 == 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
        Frame.SetIntReg(DstReg, V1 / V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
}

/** 无符号除法 */
static void HandleDivUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    if (V2 == 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(static_cast<uint64_t>(V1) / static_cast<uint64_t>(V2)));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 有符号取余 */
static void HandleRem(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        if (V2 == 0.0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
        Frame.SetFloatReg(DstReg, FMath::Fmod(V1, V2));
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        if (V2 == 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
        Frame.SetIntReg(DstReg, V1 % V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
}

/** 无符号取余 */
static void HandleRemUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    if (V2 == 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(static_cast<uint64_t>(V1) % static_cast<uint64_t>(V2)));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 取负 */
static void HandleNeg(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type = Frame.GetRegType(SrcReg);
    if (Type == EIrpStackType::R4 || Type == EIrpStackType::R8)
    {
        Frame.SetFloatReg(DstReg, -Frame.GetFloatReg(SrcReg));
        Frame.SetRegType(DstReg, Type);
    }
    else
    {
        Frame.SetIntReg(DstReg, -Frame.GetIntReg(SrcReg));
        Frame.SetRegType(DstReg, Type);
    }
}

/** 按位与 */
static void HandleAnd(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) & Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 按位或 */
static void HandleOr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) | Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 按位异或 */
static void HandleXor(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) ^ Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 按位取反 */
static void HandleNot(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, ~Frame.GetIntReg(SrcReg));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 左移 */
static void HandleShl(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) << (Frame.GetIntReg(SrcReg2) & 63));
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
}

/** 有符号右移 */
static void HandleShr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) >> (Frame.GetIntReg(SrcReg2) & 63));
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
}

/** 无符号右移 */
static void HandleShrUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, static_cast<int64_t>(static_cast<uint64_t>(Frame.GetIntReg(SrcReg1)) >> (Frame.GetIntReg(SrcReg2) & 63)));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 相等比较 */
static void HandleEq(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 == V2) ? 1 : 0;
    }
    else if (Type1 == EIrpStackType::Ref || Type1 == EIrpStackType::Obj || Type1 == EIrpStackType::Ptr
          || Type2 == EIrpStackType::Ref || Type2 == EIrpStackType::Obj || Type2 == EIrpStackType::Ptr)
    {
        Result = (Frame.GetRefReg(SrcReg1) == Frame.GetRefReg(SrcReg2)) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) == Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 不等比较 */
static void HandleNe(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 != V2) ? 1 : 0;
    }
    else if (Type1 == EIrpStackType::Ref || Type1 == EIrpStackType::Obj || Type1 == EIrpStackType::Ptr
          || Type2 == EIrpStackType::Ref || Type2 == EIrpStackType::Obj || Type2 == EIrpStackType::Ptr)
    {
        Result = (Frame.GetRefReg(SrcReg1) != Frame.GetRefReg(SrcReg2)) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) != Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 有符号大于比较 */
static void HandleGt(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 > V2) ? 1 : 0;
    }
    else { Result = (Frame.GetIntReg(SrcReg1) > Frame.GetIntReg(SrcReg2)) ? 1 : 0; }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 无符号大于比较 */
static void HandleGtUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, (static_cast<uint64_t>(Frame.GetIntReg(SrcReg1)) > static_cast<uint64_t>(Frame.GetIntReg(SrcReg2))) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 有符号大于等于比较 */
static void HandleGe(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 >= V2) ? 1 : 0;
    }
    else { Result = (Frame.GetIntReg(SrcReg1) >= Frame.GetIntReg(SrcReg2)) ? 1 : 0; }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 无符号大于等于比较 */
static void HandleGeUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, (static_cast<uint64_t>(Frame.GetIntReg(SrcReg1)) >= static_cast<uint64_t>(Frame.GetIntReg(SrcReg2))) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 有符号小于比较 */
static void HandleLt(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 < V2) ? 1 : 0;
    }
    else { Result = (Frame.GetIntReg(SrcReg1) < Frame.GetIntReg(SrcReg2)) ? 1 : 0; }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 无符号小于比较 */
static void HandleLtUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, (static_cast<uint64_t>(Frame.GetIntReg(SrcReg1)) < static_cast<uint64_t>(Frame.GetIntReg(SrcReg2))) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 有符号小于等于比较 */
static void HandleLe(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);
    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8 || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8) ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 <= V2) ? 1 : 0;
    }
    else { Result = (Frame.GetIntReg(SrcReg1) <= Frame.GetIntReg(SrcReg2)) ? 1 : 0; }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 无符号小于等于比较 */
static void HandleLeUn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Frame.SetIntReg(DstReg, (static_cast<uint64_t>(Frame.GetIntReg(SrcReg1)) <= static_cast<uint64_t>(Frame.GetIntReg(SrcReg2))) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 转换为 I4 */
static void HandleConvI4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    int32_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
        Value = static_cast<int32_t>(Frame.GetFloatReg(SrcReg));
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
        Value = static_cast<int32_t>(reinterpret_cast<intptr_t>(Frame.GetRefReg(SrcReg)));
    else
        Value = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
    Frame.SetIntReg(DstReg, static_cast<int64_t>(Value));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 转换为 I8 */
static void HandleConvI8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    int64_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
        Value = static_cast<int64_t>(Frame.GetFloatReg(SrcReg));
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
        Value = reinterpret_cast<int64_t>(Frame.GetRefReg(SrcReg));
    else
        Value = Frame.GetIntReg(SrcReg);
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
}

/** 转换为 R4 */
static void HandleConvR4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    double Value = (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
                   ? Frame.GetFloatReg(SrcReg) : static_cast<double>(Frame.GetIntReg(SrcReg));
    Frame.SetFloatReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::R4);
}

/** 转换为 R8 */
static void HandleConvR8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    double Value = (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
                   ? Frame.GetFloatReg(SrcReg) : static_cast<double>(Frame.GetIntReg(SrcReg));
    Frame.SetFloatReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::R8);
}

/** 转换为 Ptr */
static void HandleConvPtr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    if (SrcType == EIrpStackType::I4 || SrcType == EIrpStackType::I8)
        Frame.SetRefReg(DstReg, reinterpret_cast<void*>(Frame.GetIntReg(SrcReg)));
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj)
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg));
    else
        Frame.SetRefReg(DstReg, nullptr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 转换 I4（溢出检查） */
static void HandleConvOvfI4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = (Frame.GetRegType(SrcReg) == EIrpStackType::R4 || Frame.GetRegType(SrcReg) == EIrpStackType::R8)
                    ? static_cast<int64_t>(Frame.GetFloatReg(SrcReg)) : Frame.GetIntReg(SrcReg);
    if (Value < INT32_MIN || Value > INT32_MAX) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 转换 I8（溢出检查） */
static void HandleConvOvfI8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = (Frame.GetRegType(SrcReg) == EIrpStackType::R4 || Frame.GetRegType(SrcReg) == EIrpStackType::R8)
                    ? static_cast<int64_t>(Frame.GetFloatReg(SrcReg)) : Frame.GetIntReg(SrcReg);
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
}

/** 溢出检查转换 U4 */
static void HandleConvOvfU4(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = Frame.GetIntReg(SrcReg);
    if (Value < 0 || Value > static_cast<int64_t>(UINT32_MAX)) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 溢出检查转换 U8 */
static void HandleConvOvfU8(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Value = Frame.GetIntReg(SrcReg);
    if (Value < 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
}

/** 载入局部变量（快速路径） */
static void HandleLdLoc(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = Frame.GetParamCount() + SrcIndex;
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4: case EIrpStackType::I8: case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg)); break;
    case EIrpStackType::R4: case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcReg)); break;
    case EIrpStackType::Ref: case EIrpStackType::Obj: case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg)); break;
    default: Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg)); break;
    }
    Frame.SetRegType(DstReg, SrcType);
}

/** 存储局部变量（快速路径） */
static void HandleStLoc(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t DstReg = Frame.GetParamCount() + DstIndex;
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4: case EIrpStackType::I8: case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg)); break;
    case EIrpStackType::R4: case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcReg)); break;
    case EIrpStackType::Ref: case EIrpStackType::Obj: case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg)); break;
    default: Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg)); break;
    }
    Frame.SetRegType(DstReg, SrcType);
}

/** 载入参数 */
static void HandleLdArg(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcIndex);
    switch (SrcType)
    {
    case EIrpStackType::I4: case EIrpStackType::I8: case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcIndex)); break;
    case EIrpStackType::R4: case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcIndex)); break;
    case EIrpStackType::Ref: case EIrpStackType::Obj: case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcIndex)); break;
    default: Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcIndex)); break;
    }
    Frame.SetRegType(DstReg, SrcType);
}

/** 存储参数 */
static void HandleStArg(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4: case EIrpStackType::I8: case EIrpStackType::Ptr:
        Frame.SetIntReg(DstIndex, Frame.GetIntReg(SrcReg)); break;
    case EIrpStackType::R4: case EIrpStackType::R8:
        Frame.SetFloatReg(DstIndex, Frame.GetFloatReg(SrcReg)); break;
    case EIrpStackType::Ref: case EIrpStackType::Obj: case EIrpStackType::ValueType:
        Frame.SetRefReg(DstIndex, Frame.GetRefReg(SrcReg)); break;
    default: Frame.SetIntReg(DstIndex, Frame.GetIntReg(SrcReg)); break;
    }
    Frame.SetRegType(DstIndex, SrcType);
}

/** 载入静态字段 */
static void HandleLdStaticField(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FieldIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || FieldIndex < 0 || FieldIndex >= Ctx->FieldDefs.Num())
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    FIrFieldDef* FieldDef = Ctx->FieldDefs[FieldIndex];
    if (!FieldDef || !FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields)
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    uint8* FieldAddr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    EIrTypeKind FieldType = static_cast<EIrTypeKind>(FieldDef->FieldTypeIndex);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4); break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::I8); break;
    case EIrTypeKind::R4:
        Frame.SetFloatReg(DstReg, static_cast<double>(*reinterpret_cast<float*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::R4); break;
    case EIrTypeKind::R8:
        Frame.SetFloatReg(DstReg, *reinterpret_cast<double*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::R8); break;
    case EIrTypeKind::Ptr:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ptr); break;
    default:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ref); break;
    }
}

/** 存储静态字段 */
static void HandleStStaticField(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FieldIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || FieldIndex < 0 || FieldIndex >= Ctx->FieldDefs.Num()) return;
    FIrFieldDef* FieldDef = Ctx->FieldDefs[FieldIndex];
    if (!FieldDef || !FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields) return;
    uint8* FieldAddr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    EIrTypeKind FieldType = static_cast<EIrTypeKind>(FieldDef->FieldTypeIndex);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        *reinterpret_cast<int32_t*>(FieldAddr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg)); break;
    case EIrTypeKind::I8:
        *reinterpret_cast<int64_t*>(FieldAddr) = Frame.GetIntReg(SrcReg); break;
    case EIrTypeKind::R4:
        *reinterpret_cast<float*>(FieldAddr) = static_cast<float>(Frame.GetFloatReg(SrcReg)); break;
    case EIrTypeKind::R8:
        *reinterpret_cast<double*>(FieldAddr) = Frame.GetFloatReg(SrcReg); break;
    case EIrTypeKind::Ptr:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg); break;
    default:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg); break;
    }
}

/** 创建对象 */
static void HandleNewObj(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return;
    }
    FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
    if (!TypeDef)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return;
    }
    if (!TypeDef->bIsInitialized) TypeDef->Initialize();
    UIrObject* NewObj = TypeDef->AllocateInstance();
    Frame.SetRefReg(DstReg, NewObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 载入实例字段 */
static void HandleLdFld(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FieldIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || FieldIndex < 0 || FieldIndex >= Ctx->FieldDefs.Num())
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    FIrFieldDef* FieldDef = Ctx->FieldDefs[FieldIndex];
    if (!FieldDef)
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    uint8* FieldAddr = Obj->FieldsData + FieldDef->Offset;
    EIrTypeKind FieldType = static_cast<EIrTypeKind>(FieldDef->FieldTypeIndex);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4); break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::I8); break;
    case EIrTypeKind::R4:
        Frame.SetFloatReg(DstReg, static_cast<double>(*reinterpret_cast<float*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::R4); break;
    case EIrTypeKind::R8:
        Frame.SetFloatReg(DstReg, *reinterpret_cast<double*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::R8); break;
    case EIrTypeKind::Ptr:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ptr); break;
    default:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ref); break;
    }
}

/** 存储实例字段 */
static void HandleStFld(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FieldIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData) return;
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || FieldIndex < 0 || FieldIndex >= Ctx->FieldDefs.Num()) return;
    FIrFieldDef* FieldDef = Ctx->FieldDefs[FieldIndex];
    if (!FieldDef) return;
    uint8* FieldAddr = Obj->FieldsData + FieldDef->Offset;
    EIrTypeKind FieldType = static_cast<EIrTypeKind>(FieldDef->FieldTypeIndex);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        *reinterpret_cast<int32_t*>(FieldAddr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg)); break;
    case EIrTypeKind::I8:
        *reinterpret_cast<int64_t*>(FieldAddr) = Frame.GetIntReg(SrcReg); break;
    case EIrTypeKind::R4:
        *reinterpret_cast<float*>(FieldAddr) = static_cast<float>(Frame.GetFloatReg(SrcReg)); break;
    case EIrTypeKind::R8:
        *reinterpret_cast<double*>(FieldAddr) = Frame.GetFloatReg(SrcReg); break;
    case EIrTypeKind::Ptr:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg); break;
    default:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg); break;
    }
}

/** 载入静态字段（兼容） */
static void HandleLdSFld(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    HandleLdStaticField(Interp, IrCode, Ip, Frame);
}

/** 存储静态字段（兼容） */
static void HandleStSFld(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    HandleStStaticField(Interp, IrCode, Ip, Frame);
}

/** 载入字段地址 */
static void HandleLdFlda(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FieldIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || FieldIndex < 0 || FieldIndex >= Ctx->FieldDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    FIrFieldDef* FieldDef = Ctx->FieldDefs[FieldIndex];
    if (!FieldDef)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    Frame.SetRefReg(DstReg, Obj->FieldsData + FieldDef->Offset);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 初始化对象 */
static void HandleInitObj(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* DstPtr = Frame.GetRefReg(DstReg);
    if (!DstPtr) return;
    int32_t Size = 0;
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (Ctx && TypeDefIndex >= 0 && TypeDefIndex < Ctx->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
        if (TypeDef) Size = static_cast<int32_t>(TypeDef->Size);
    }
    if (Size > 0) FMemory::Memzero(DstPtr, Size);
}

/** 直接调用 */
static void HandleCall(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t MethodDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArgCount = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || MethodDefIndex < 0 || MethodDefIndex >= Ctx->MethodDefs.Num())
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    FIrMethodDef* MethodDef = Ctx->MethodDefs[MethodDefIndex];
    if (!MethodDef) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    ThreadedCollectArgsByType(Frame, MethodDef, ArgCount, Args, FloatBufs);
    void* RetValue = nullptr;
    bool bSuccess = false;
    FIrCallDispatcher* Dispatcher = Interp.GetCallDispatcher();
    if (MethodDef->bIsHotUpdate && Dispatcher)
        bSuccess = Dispatcher->CallHotUpdateMethod(MethodDef, Args, ArgCount, &RetValue);
    else if (Dispatcher)
        bSuccess = Dispatcher->CallAotMethod(nullptr, Args, ArgCount, &RetValue);
    FMemory::Free(FloatBufs);
    FMemory::Free(Args);
    if (!bSuccess)
    {
        FIrInterpreter* OuterInterp = Interp.GetOuterInterpreter();
        if (OuterInterp)
        {
            const FIrExceptionState& ExState = OuterInterp->GetExceptionState();
            if (ExState.bIsUnwinding && ExState.ExceptionObject)
            {
                Frame.SetRefReg(0, ExState.ExceptionObject);
                Frame.SetRegType(0, EIrpStackType::Obj);
            }
        }
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    if (MethodDef->ReturnType != EIrTypeKind::Void)
    {
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
    }
}

/** 虚函数调用（带内联缓存） */
static void HandleCallVirt(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t MethodDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArgCount = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || MethodDefIndex < 0 || MethodDefIndex >= Ctx->MethodDefs.Num())
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    FIrMethodDef* MethodDef = Ctx->MethodDefs[MethodDefIndex];
    if (!MethodDef) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    UIrObject* ThisObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(0));
    if (!ThisObj) { Interp.GetExceptionState().bIsUnwinding = true; return; }

    /* 多态内联缓存快速路径：优先通过内联缓存管理器查找 */
    FIrMethodDef* ActualMethod = nullptr;
    FIrInlineCacheManager* CacheManager = Interp.GetInlineCacheManager();
    if (CacheManager && MethodDef->Slot >= 0)
    {
        /* 使用调用点ID（方法定义索引 + Slot）作为缓存键 */
        uint32_t CallSiteId = static_cast<uint32_t>(MethodDefIndex) << 16 | static_cast<uint32_t>(MethodDef->Slot);
        FIrCacheLookupResult LookupResult = CacheManager->LookupCache(CallSiteId, static_cast<uint32_t>(ThisObj->TypeId));
        if (LookupResult.bHit)
        {
            /* 缓存命中：直接使用缓存的方法指针 */
            ActualMethod = reinterpret_cast<FIrMethodDef*>(LookupResult.MethodPtr);
        }
    }

    /* 缓存未命中或无缓存管理器：回退到原有逻辑 */
    if (!ActualMethod)
    {
        /* 内联缓存：检查最近一次的虚方法查找结果（保留原有单态IC逻辑） */
        if (MethodDef->Slot >= 0)
        {
            FIrInlineCacheEntry& Cache = Interp.GetInlineCache(MethodDef->Slot);
            if (Cache.bIsValid && Cache.ReceiverTypeId == ThisObj->TypeId)
            {
                ActualMethod = Cache.CachedMethod;
            }
        }
    }

    if (!ActualMethod)
    {
        FIrCallDispatcher* Dispatcher = Interp.GetCallDispatcher();
        if (Dispatcher && ThisObj->VTable && MethodDef->Slot >= 0)
        {
            ActualMethod = Dispatcher->DispatchVirtualCall(
                Ctx->TypeDefs[ThisObj->TypeId], MethodDef->Slot);
        }
        if (!ActualMethod) ActualMethod = MethodDef;
        /* 更新原有单态内联缓存 */
        if (MethodDef->Slot >= 0)
        {
            FIrInlineCacheEntry& Cache = Interp.GetInlineCache(MethodDef->Slot);
            Cache.ReceiverTypeId = ThisObj->TypeId;
            Cache.CachedMethod = ActualMethod;
            Cache.bIsValid = true;
        }
        /* 更新多态内联缓存 */
        if (CacheManager && MethodDef->Slot >= 0)
        {
            uint32_t CallSiteId = static_cast<uint32_t>(MethodDefIndex) << 16 | static_cast<uint32_t>(MethodDef->Slot);
            CacheManager->UpdateCache(CallSiteId, static_cast<uint32_t>(ThisObj->TypeId), reinterpret_cast<void*>(ActualMethod));
        }
    }
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    ThreadedCollectArgsByType(Frame, ActualMethod, ArgCount, Args, FloatBufs);
    void* RetValue = nullptr;
    bool bSuccess = false;
    FIrCallDispatcher* Dispatcher = Interp.GetCallDispatcher();
    if (ActualMethod->bIsHotUpdate && Dispatcher)
        bSuccess = Dispatcher->CallHotUpdateMethod(ActualMethod, Args, ArgCount, &RetValue);
    else if (Dispatcher)
        bSuccess = Dispatcher->CallAotMethod(nullptr, Args, ArgCount, &RetValue);
    FMemory::Free(FloatBufs);
    FMemory::Free(Args);
    if (!bSuccess)
    {
        FIrInterpreter* OuterInterp = Interp.GetOuterInterpreter();
        if (OuterInterp)
        {
            const FIrExceptionState& ExState = OuterInterp->GetExceptionState();
            if (ExState.bIsUnwinding && ExState.ExceptionObject)
            {
                Frame.SetRefReg(0, ExState.ExceptionObject);
                Frame.SetRegType(0, EIrpStackType::Obj);
            }
        }
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    if (ActualMethod->ReturnType != EIrTypeKind::Void)
    {
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
    }
}

/** 调用构造函数 */
static void HandleNewObjCtor(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t MethodDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArgCount = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || MethodDefIndex < 0 || MethodDefIndex >= Ctx->MethodDefs.Num())
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    FIrMethodDef* CtorMethod = Ctx->MethodDefs[MethodDefIndex];
    if (!CtorMethod || CtorMethod->ParamCount < 1) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    int32_t TypeDefIndex = -1;
    for (int32_t i = 0; i < Ctx->TypeDefs.Num(); ++i)
    {
        if (Ctx->TypeDefs[i]->Methods.Contains(CtorMethod)) { TypeDefIndex = i; break; }
    }
    if (TypeDefIndex < 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
    if (!TypeDef->bIsInitialized) TypeDef->Initialize();
    UIrObject* NewObj = TypeDef->AllocateInstance();
    if (!NewObj) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    Args[0] = NewObj;
    for (int32_t i = 1; i < ArgCount; ++i)
    {
        EIrpStackType ParamType = EIrpStackType::Ref;
        if (CtorMethod && i < CtorMethod->ParamTypes.Num())
            ParamType = ThreadedIrTypeKindToStackType(CtorMethod->ParamTypes[i]);
        ThreadedReadArgFromReg(Frame, i, ParamType, Args[i], FloatBufs[i]);
    }
    FIrCallDispatcher* Dispatcher = Interp.GetCallDispatcher();
    if (CtorMethod->bIsHotUpdate && Dispatcher)
        Dispatcher->CallHotUpdateMethod(CtorMethod, Args, ArgCount, nullptr);
    FMemory::Free(FloatBufs);
    FMemory::Free(Args);
    Frame.SetRefReg(DstReg, NewObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 载入函数指针 */
static void HandleLdFtn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t MethodDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || MethodDefIndex < 0 || MethodDefIndex >= Ctx->MethodDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    FIrMethodDef* MethodDef = Ctx->MethodDefs[MethodDefIndex];
    Frame.SetRefReg(DstReg, (MethodDef && MethodDef->bIsHotUpdate) ? MethodDef->IrCode : nullptr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 载入虚函数指针 */
static void HandleLdVirtFtn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SlotIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->VTable)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    void* FnPtr = Obj->VTable->GetFnPtr(SlotIndex);
    if (!FnPtr) FnPtr = Obj->VTable->GetIrCode(SlotIndex);
    Frame.SetRefReg(DstReg, FnPtr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 调用 Unreal 反射函数 */
static void HandleUeCall(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t FunctionRef = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArgCount = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UFunction* Function = reinterpret_cast<UFunction*>(static_cast<intptr_t>(FunctionRef));
    FIrCallDispatcher* Dispatcher = Interp.GetCallDispatcher();
    if (!Function || !Dispatcher) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        EIrpStackType RegType = Frame.GetRegType(i);
        ThreadedReadArgFromReg(Frame, i, RegType, Args[i], FloatBufs[i]);
    }
    void* RetValue = nullptr;
    bool bSuccess = Dispatcher->CallUeFunction(Function, Args, ArgCount, &RetValue);
    FMemory::Free(FloatBufs);
    FMemory::Free(Args);
    if (!bSuccess) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetRefReg(DstReg, RetValue);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** Spawn Unreal 对象 */
static void HandleUeSpawn(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return;
    }
    FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
    UClass* UeClass = TypeDef ? TypeDef->UeClass : nullptr;
    if (!UeClass)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return;
    }
    UObject* SpawnedObj = NewObject<UObject>(GetTransientPackage(), UeClass);
    Frame.SetRefReg(DstReg, SpawnedObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 无条件跳转 */
static void HandleBr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t Target = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    Ip = static_cast<uint32_t>(Target);
}

/** 非零跳转 */
static void HandleBrTrue(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t CondReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Target = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType CondType = Frame.GetRegType(CondReg);
    bool bCond = false;
    if (CondType == EIrpStackType::R4 || CondType == EIrpStackType::R8)
        bCond = (Frame.GetFloatReg(CondReg) != 0.0);
    else if (CondType == EIrpStackType::Ref || CondType == EIrpStackType::Obj || CondType == EIrpStackType::Ptr)
        bCond = (Frame.GetRefReg(CondReg) != nullptr);
    else
        bCond = (Frame.GetIntReg(CondReg) != 0);
    if (bCond) Ip = static_cast<uint32_t>(Target);
}

/** 零跳转 */
static void HandleBrFalse(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t CondReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Target = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    EIrpStackType CondType = Frame.GetRegType(CondReg);
    bool bCond = false;
    if (CondType == EIrpStackType::R4 || CondType == EIrpStackType::R8)
        bCond = (Frame.GetFloatReg(CondReg) != 0.0);
    else if (CondType == EIrpStackType::Ref || CondType == EIrpStackType::Obj || CondType == EIrpStackType::Ptr)
        bCond = (Frame.GetRefReg(CondReg) != nullptr);
    else
        bCond = (Frame.GetIntReg(CondReg) != 0);
    if (!bCond) Ip = static_cast<uint32_t>(Target);
}

/** switch 跳转 */
static void HandleSwitch(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t IndexReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t CaseCount = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Index = Frame.GetIntReg(IndexReg);
    if (Index >= 0 && Index < CaseCount)
    {
        for (int32_t i = 0; i < CaseCount; ++i)
        {
            int32_t Target = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
            if (i == Index) { Ip = static_cast<uint32_t>(Target); return; }
        }
    }
    else
    {
        Ip += CaseCount * 4;
    }
}

/** 返回 */
static void HandleRet(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    if (SrcReg != 0)
    {
        EIrpStackType SrcType = Frame.GetRegType(SrcReg);
        switch (SrcType)
        {
        case EIrpStackType::I4: case EIrpStackType::I8: case EIrpStackType::Ptr:
            Frame.SetIntReg(0, Frame.GetIntReg(SrcReg)); break;
        case EIrpStackType::R4: case EIrpStackType::R8:
            Frame.SetFloatReg(0, Frame.GetFloatReg(SrcReg)); break;
        case EIrpStackType::Ref: case EIrpStackType::Obj: case EIrpStackType::ValueType:
            Frame.SetRefReg(0, Frame.GetRefReg(SrcReg)); break;
        default: Frame.SetIntReg(0, Frame.GetIntReg(SrcReg)); break;
        }
        Frame.SetRegType(0, SrcType);
    }
    /* 设置 Ip 为最大值表示返回 */
    Ip = static_cast<uint32_t>(-1);
}

/** 空操作 */
static void HandleNop(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    /* 无操作 */
}

/** 类型检查（isinst） */
static void HandleIsInst(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return; }
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return;
    }
    FIrTypeDef* TargetType = Ctx->TypeDefs[TypeDefIndex];
    FIrTypeDef* ObjType = (Obj->TypeId >= 0 && Obj->TypeId < Ctx->TypeDefs.Num()) ? Ctx->TypeDefs[Obj->TypeId] : nullptr;
    Frame.SetRefReg(DstReg, (ObjType && TargetType && ObjType->IsSubclassOf(TargetType)) ? Obj : nullptr);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 类型转换（castclass） */
static void HandleCastClass(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Obj); return; }
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num())
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    FIrTypeDef* TargetType = Ctx->TypeDefs[TypeDefIndex];
    FIrTypeDef* ObjType = (Obj->TypeId >= 0 && Obj->TypeId < Ctx->TypeDefs.Num()) ? Ctx->TypeDefs[Obj->TypeId] : nullptr;
    if (ObjType && TargetType && ObjType->IsSubclassOf(TargetType))
    {
        Frame.SetRefReg(DstReg, Obj);
    }
    else
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 装箱 */
static void HandleBox(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num()) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
    if (!TypeDef) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    if (!TypeDef->bIsInitialized) TypeDef->Initialize();
    UIrObject* BoxedObj = TypeDef->AllocateInstance();
    if (!BoxedObj || !BoxedObj->FieldsData) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4:
        *reinterpret_cast<int32_t*>(BoxedObj->FieldsData) = static_cast<int32_t>(Frame.GetIntReg(SrcReg)); break;
    case EIrpStackType::I8:
        *reinterpret_cast<int64_t*>(BoxedObj->FieldsData) = Frame.GetIntReg(SrcReg); break;
    case EIrpStackType::R4:
        *reinterpret_cast<float*>(BoxedObj->FieldsData) = static_cast<float>(Frame.GetFloatReg(SrcReg)); break;
    case EIrpStackType::R8:
        *reinterpret_cast<double*>(BoxedObj->FieldsData) = Frame.GetFloatReg(SrcReg); break;
    default: break;
    }
    Frame.SetRefReg(DstReg, BoxedObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 拆箱 */
static void HandleUnbox(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* BoxedObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(SrcReg));
    if (!BoxedObj || !BoxedObj->FieldsData) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (!Ctx || TypeDefIndex < 0 || TypeDefIndex >= Ctx->TypeDefs.Num()) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
    if (!TypeDef) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    uint8* Data = BoxedObj->FieldsData;
    if (TypeDef->bIsValueType)
    {
        Frame.SetRefReg(DstReg, Data);
        Frame.SetRegType(DstReg, EIrpStackType::ValueType);
    }
    else
    {
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(Data));
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
    }
}

/** 获取类型大小 */
static void HandleSizeof(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t TypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = 0;
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (Ctx && TypeDefIndex >= 0 && TypeDefIndex < Ctx->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = Ctx->TypeDefs[TypeDefIndex];
        if (TypeDef) Size = static_cast<int32_t>(TypeDef->Size);
    }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(Size));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 创建数组 */
static void HandleNewArr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ElemTypeDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t LengthReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t Length = Frame.GetIntReg(LengthReg);
    if (Length < 0) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    int32_t ElemSize = sizeof(void*);
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (Ctx && ElemTypeDefIndex >= 0 && ElemTypeDefIndex < Ctx->TypeDefs.Num())
    {
        FIrTypeDef* ElemType = Ctx->TypeDefs[ElemTypeDefIndex];
        if (ElemType) ElemSize = ElemType->bIsValueType ? static_cast<int32_t>(ElemType->Size) : sizeof(void*);
    }
    int32_t TotalSize = sizeof(UIrObject) + static_cast<int32_t>(Length) * ElemSize;
    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(FMemory::Malloc(TotalSize, alignof(UIrObject)));
    FMemory::Memzero(ArrObj, TotalSize);
    ArrObj->TypeId = -1;
    ArrObj->FieldsData = reinterpret_cast<uint8*>(ArrObj) + sizeof(UIrObject);
    *reinterpret_cast<int32_t*>(ArrObj->FieldsData) = static_cast<int32_t>(Length);
    ArrObj->FieldsData += sizeof(int32_t);
    Frame.SetRefReg(DstReg, ArrObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
}

/** 载入数组元素 */
static void HandleLdElem(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t IndexReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    int64_t Index = Frame.GetIntReg(IndexReg);
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - sizeof(int32_t));
    if (Index < 0 || Index >= ArrLen) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    void** ElemPtr = reinterpret_cast<void**>(ArrObj->FieldsData) + Index;
    Frame.SetRefReg(DstReg, *ElemPtr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** 存储数组元素 */
static void HandleStElem(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t IndexReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData) return;
    int64_t Index = Frame.GetIntReg(IndexReg);
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - sizeof(int32_t));
    if (Index < 0 || Index >= ArrLen) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    void** ElemPtr = reinterpret_cast<void**>(ArrObj->FieldsData) + Index;
    *ElemPtr = Frame.GetRefReg(SrcReg);
}

/** 获取数组长度 */
static void HandleLdLen(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return;
    }
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - sizeof(int32_t));
    Frame.SetIntReg(DstReg, static_cast<int64_t>(ArrLen));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** 载入数组元素地址 */
static void HandleLdElemAddr(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t IndexReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return;
    }
    int64_t Index = Frame.GetIntReg(IndexReg);
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - sizeof(int32_t));
    if (Index < 0 || Index >= ArrLen) { Interp.GetExceptionState().bIsUnwinding = true; return; }
    Frame.SetRefReg(DstReg, reinterpret_cast<void**>(ArrObj->FieldsData) + Index);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 间接载入 */
static void HandleLdInd(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t AddrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    switch (Size)
    {
    case 1: Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint8_t*>(Addr))); Frame.SetRegType(DstReg, EIrpStackType::I4); break;
    case 2: Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint16_t*>(Addr))); Frame.SetRegType(DstReg, EIrpStackType::I4); break;
    case 4: Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(Addr))); Frame.SetRegType(DstReg, EIrpStackType::I4); break;
    case 8: Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(Addr)); Frame.SetRegType(DstReg, EIrpStackType::I8); break;
    default: Frame.SetRefReg(DstReg, Addr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); break;
    }
}

/** 间接存储 */
static void HandleStInd(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t AddrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr) return;
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (Size)
    {
    case 1: *reinterpret_cast<uint8_t*>(Addr) = static_cast<uint8_t>(Frame.GetIntReg(SrcReg)); break;
    case 2: *reinterpret_cast<uint16_t*>(Addr) = static_cast<uint16_t>(Frame.GetIntReg(SrcReg)); break;
    case 4:
        if (SrcType == EIrpStackType::R4) *reinterpret_cast<float*>(Addr) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        else *reinterpret_cast<int32_t*>(Addr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        break;
    case 8:
        if (SrcType == EIrpStackType::R8) *reinterpret_cast<double*>(Addr) = Frame.GetFloatReg(SrcReg);
        else *reinterpret_cast<int64_t*>(Addr) = Frame.GetIntReg(SrcReg);
        break;
    default: *reinterpret_cast<void**>(Addr) = Frame.GetRefReg(SrcReg); break;
    }
}

/** 载入值类型 */
static void HandleLdObj(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t AddrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::ValueType); return; }
    void* ValueCopy = FMemory::Malloc(Size);
    FMemory::Memcpy(ValueCopy, Addr, Size);
    Frame.OwnedMemoryBlocks.Add(ValueCopy);
    Frame.SetRefReg(DstReg, ValueCopy);
    Frame.SetRegType(DstReg, EIrpStackType::ValueType);
}

/** 存储值类型 */
static void HandleStObj(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t AddrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Addr = Frame.GetRefReg(AddrReg);
    void* Src = Frame.GetRefReg(SrcReg);
    if (!Addr || !Src) return;
    FMemory::Memcpy(Addr, Src, Size);
}

/** 复制值类型 */
static void HandleCopyObj(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t Size = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Src = Frame.GetRefReg(SrcReg);
    if (!Src) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::ValueType); return; }
    void* DstCopy = FMemory::Malloc(Size);
    FMemory::Memcpy(DstCopy, Src, Size);
    Frame.OwnedMemoryBlocks.Add(DstCopy);
    Frame.SetRefReg(DstReg, DstCopy);
    Frame.SetRegType(DstReg, EIrpStackType::ValueType);
}

/** 抛出异常 */
static void HandleThrow(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t ExceptionReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* Exception = Frame.GetRefReg(ExceptionReg);
    Frame.SetRefReg(0, Exception);
    Frame.SetRegType(0, EIrpStackType::Obj);
    FIrExceptionState& ExState = Interp.GetExceptionState();
    ExState.ExceptionObject = Exception;
    ExState.bIsUnwinding = true;
    UIrObject* ExObj = reinterpret_cast<UIrObject*>(Exception);
    ExState.ExceptionTypeIndex = (ExObj && ExObj->TypeId >= 0) ? ExObj->TypeId : -1;
}

/** 离开受保护区域 */
static void HandleLeave(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t LeaveTarget = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    /* 设置高位标记为 Leave，由主循环处理 finally 边界检查 */
    Ip = static_cast<uint32_t>(LeaveTarget) | 0x80000000u;
}

/** 结束 finally */
static void HandleEndFinally(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t Reg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    /* 设置特殊标记，由主循环处理 */
    Ip = static_cast<uint32_t>(-2);
}

/** 开始 catch 块 */
static void HandleBeginCatch(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* ExceptionObj = Frame.GetRefReg(0);
    if (!ExceptionObj)
    {
        FIrInterpreter* OuterInterp = Interp.GetOuterInterpreter();
        if (OuterInterp)
        {
            const FIrExceptionState& ExState = OuterInterp->GetExceptionState();
            if (ExState.ExceptionObject) ExceptionObj = ExState.ExceptionObject;
        }
    }
    if (!ExceptionObj) ExceptionObj = Frame.PendingException;
    Frame.SetRefReg(DstReg, ExceptionObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    FIrInterpreter* OuterInterp = Interp.GetOuterInterpreter();
    if (OuterInterp)
    {
        FIrExceptionState& ExState = OuterInterp->GetExceptionState();
        ExState.bIsUnwinding = false;
        ExState.ExceptionObject = nullptr;
        ExState.ExceptionTypeIndex = -1;
    }
    Frame.PendingException = nullptr;
    Frame.PendingExceptionTypeIndex = -1;
}

/** 结束 catch 块 */
static void HandleEndCatch(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t Reg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FIrInterpreter* OuterInterp = Interp.GetOuterInterpreter();
    if (OuterInterp)
    {
        FIrExceptionState& ExState = OuterInterp->GetExceptionState();
        ExState.Reset();
    }
    Frame.PendingException = nullptr;
    Frame.PendingExceptionTypeIndex = -1;
    Frame.SavedExceptionObject = nullptr;
    Frame.SavedExceptionTypeIndex = -1;
    Frame.SavedThrowIp = -1;
}

/** 重新抛出当前异常 */
static void HandleRethrow(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t ExceptionReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* ExceptionObj = Frame.GetRefReg(ExceptionReg);
    if (!ExceptionObj) ExceptionObj = Frame.SavedExceptionObject;
    Frame.SetRefReg(0, ExceptionObj);
    Frame.SetRegType(0, EIrpStackType::Obj);
    FIrExceptionState& ExState = Interp.GetExceptionState();
    ExState.ExceptionObject = ExceptionObj;
    if (Frame.SavedThrowIp >= 0) ExState.ThrowIp = Frame.SavedThrowIp;
    ExState.bIsUnwinding = true;
    if (Frame.SavedExceptionTypeIndex >= 0)
        ExState.ExceptionTypeIndex = Frame.SavedExceptionTypeIndex;
    else
    {
        UIrObject* ExObj = reinterpret_cast<UIrObject*>(ExceptionObj);
        ExState.ExceptionTypeIndex = (ExObj && ExObj->TypeId >= 0) ? ExObj->TypeId : -1;
    }
}

/** 获取反射属性值 */
static void HandleUeGetReflected(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t PropertyRef = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UObject* UeObj = reinterpret_cast<UObject*>(Frame.GetRefReg(ObjReg));
    if (!UeObj) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    FProperty* Property = reinterpret_cast<FProperty*>(static_cast<intptr_t>(PropertyRef));
    if (!Property) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    void* ValueAddr = Property->ContainerPtrToValuePtr<void>(UeObj);
    Frame.SetRefReg(DstReg, ValueAddr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** 设置反射属性值 */
static void HandleUeSetReflected(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t ObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t PropertyRef = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    UObject* UeObj = reinterpret_cast<UObject*>(Frame.GetRefReg(ObjReg));
    if (!UeObj) return;
    FProperty* Property = reinterpret_cast<FProperty*>(static_cast<intptr_t>(PropertyRef));
    if (!Property) return;
    void* ValueAddr = Property->ContainerPtrToValuePtr<void>(UeObj);
    void* SrcValue = Frame.GetRefReg(SrcReg);
    if (ValueAddr && SrcValue) Property->CopyCompleteValue(ValueAddr, SrcValue);
}

/** 绑定委托 */
static void HandleUeBindDelegate(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t DelegateObjReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t MethodDefIndex = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* DelegatePtr = Frame.GetRefReg(DelegateObjReg);
    if (!DelegatePtr) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ref); return; }
    FIrMethodDef* MethodDef = nullptr;
    FIrMetadataContext* Ctx = Interp.GetMetadataContext();
    if (Ctx && MethodDefIndex >= 0 && MethodDefIndex < Ctx->MethodDefs.Num())
        MethodDef = Ctx->MethodDefs[MethodDefIndex];
    if (!MethodDef) { Frame.SetRefReg(DstReg, DelegatePtr); Frame.SetRegType(DstReg, EIrpStackType::Ref); return; }
    FScriptDelegate* ScriptDelegate = static_cast<FScriptDelegate*>(DelegatePtr);
    UObject* BindObj = nullptr;
    UFunction* BindFunc = nullptr;
    if (MethodDef->DeclaringType && MethodDef->DeclaringType->UeClass)
    {
        UClass* UeClass = MethodDef->DeclaringType->UeClass;
        BindObj = UeClass->GetDefaultObject();
        BindFunc = UeClass->FindFunctionByName(FName(*MethodDef->Name));
    }
    if (BindObj && BindFunc) ScriptDelegate->BindUFunction(BindObj, BindFunc->GetFName());
    Frame.SetRefReg(DstReg, DelegatePtr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
}

/** TArray::Add */
static void HandleUeTArrayAdd(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ValueReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray) { Frame.SetIntReg(DstReg, -1); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    void* ValuePtr = Frame.GetRefReg(ValueReg);
    int32_t ElementSize = sizeof(void*);
    int32_t NewIndex = ScriptArray->Add(1, ElementSize, ElementSize);
    if (ValuePtr)
    {
        uint8* DataPtr = static_cast<uint8*>(ScriptArray->GetData());
        void* NewElementAddr = DataPtr + static_cast<ptrdiff_t>(NewIndex) * ElementSize;
        FMemory::Memcpy(NewElementAddr, ValuePtr, ElementSize);
    }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(NewIndex));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** TArray::Remove */
static void HandleUeTArrayRemove(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t IndexReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    int32_t RemoveIndex = static_cast<int32_t>(Frame.GetIntReg(IndexReg));
    int32_t ArrayNum = ScriptArray->Num();
    if (RemoveIndex < 0 || RemoveIndex >= ArrayNum) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    int32_t ElementSize = sizeof(void*);
    ScriptArray->Remove(RemoveIndex, 1, ElementSize, ElementSize);
    Frame.SetIntReg(DstReg, 1);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** TArray::Num */
static void HandleUeTArrayNum(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t ArrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray) { Frame.SetIntReg(DstReg, 0); Frame.SetRegType(DstReg, EIrpStackType::I4); return; }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(ScriptArray->Num()));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
}

/** TSharedPtr::Get */
static void HandleUeSharedPtrGet(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SharedPtrReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    void* SharedPtrAddr = Frame.GetRefReg(SharedPtrReg);
    if (!SharedPtrAddr) { Frame.SetRefReg(DstReg, nullptr); Frame.SetRegType(DstReg, EIrpStackType::Ptr); return; }
    Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(SharedPtrAddr));
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
}

/** 溢出检查加法 */
static void HandleAddOvf(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    int64_t Result = V1 + V2;
    if ((V1 > 0 && V2 > 0 && Result < 0) || (V1 < 0 && V2 < 0 && Result > 0))
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
}

/** 溢出检查减法 */
static void HandleSubOvf(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    int64_t Result = V1 - V2;
    if ((V1 > 0 && V2 < 0 && Result < 0) || (V1 < 0 && V2 > 0 && Result > 0))
    {
        Interp.GetExceptionState().bIsUnwinding = true; return;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
}

/** 溢出检查乘法 */
static void HandleMulOvf(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    int32_t DstReg = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg1 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int32_t SrcReg2 = FIrThreadedInterpreter::ReadInt32(IrCode, Ip);
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    if (V1 != 0 && V2 != 0)
    {
        int64_t Result = V1 * V2;
        if (Result / V1 != V2) { Interp.GetExceptionState().bIsUnwinding = true; return; }
        Frame.SetIntReg(DstReg, Result);
    }
    else
    {
        Frame.SetIntReg(DstReg, 0);
    }
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
}

/** 未知操作码处理（默认处理函数） */
static void HandleUnknown(FIrThreadedInterpreter& Interp, const uint8* IrCode, uint32_t& Ip, FIrStackFrame& Frame)
{
    Interp.GetExceptionState().bIsUnwinding = true;
}

// ===== Dispatch Table 初始化 =====

FIrThreadedInterpreter::FIrInstHandler FIrThreadedInterpreter::DispatchTable[DISPATCH_TABLE_SIZE];
bool FIrThreadedInterpreter::bDispatchTableInitialized = false;

void FIrThreadedInterpreter::InitDispatchTable()
{
    if (bDispatchTableInitialized) return;

    /* 默认所有槽位指向未知操作码处理函数 */
    for (uint32_t i = 0; i < DISPATCH_TABLE_SIZE; ++i)
    {
        DispatchTable[i] = &HandleUnknown;
    }

    /* 常量载入 */
    DispatchTable[0x01] = &HandleLdcI4;
    DispatchTable[0x02] = &HandleLdcI8;
    DispatchTable[0x03] = &HandleLdcR4;
    DispatchTable[0x04] = &HandleLdcR8;
    DispatchTable[0x05] = &HandleLdNull;
    DispatchTable[0x06] = &HandleLdStr;

    /* 算术运算 */
    DispatchTable[0x07] = &HandleAdd;
    DispatchTable[0x08] = &HandleSub;
    DispatchTable[0x09] = &HandleMul;
    DispatchTable[0x0A] = &HandleDiv;
    DispatchTable[0x0B] = &HandleDivUn;
    DispatchTable[0x0C] = &HandleRem;
    DispatchTable[0x0D] = &HandleRemUn;
    DispatchTable[0x0E] = &HandleNeg;
    DispatchTable[0x0F] = &HandleAddOvf;
    DispatchTable[0x10] = &HandleSubOvf;
    DispatchTable[0x11] = &HandleMulOvf;

    /* 位运算 */
    DispatchTable[0x12] = &HandleAnd;
    DispatchTable[0x13] = &HandleOr;
    DispatchTable[0x14] = &HandleXor;
    DispatchTable[0x15] = &HandleNot;
    DispatchTable[0x16] = &HandleShl;
    DispatchTable[0x17] = &HandleShr;
    DispatchTable[0x18] = &HandleShrUn;

    /* 比较运算 */
    DispatchTable[0x19] = &HandleEq;
    DispatchTable[0x1A] = &HandleNe;
    DispatchTable[0x1B] = &HandleGt;
    DispatchTable[0x1C] = &HandleGtUn;
    DispatchTable[0x1D] = &HandleGe;
    DispatchTable[0x1E] = &HandleGeUn;
    DispatchTable[0x1F] = &HandleLt;
    DispatchTable[0x20] = &HandleLtUn;
    DispatchTable[0x21] = &HandleLe;
    DispatchTable[0x22] = &HandleLeUn;

    /* 类型转换 */
    DispatchTable[0x23] = &HandleConvI4;
    DispatchTable[0x24] = &HandleConvI8;
    DispatchTable[0x25] = &HandleConvR4;
    DispatchTable[0x26] = &HandleConvR8;
    DispatchTable[0x27] = &HandleConvPtr;
    DispatchTable[0x28] = &HandleConvOvfI4;
    DispatchTable[0x29] = &HandleConvOvfI8;
    DispatchTable[0x2A] = &HandleConvOvfU4;
    DispatchTable[0x2B] = &HandleConvOvfU8;

    /* 变量读写 */
    DispatchTable[0x2C] = &HandleLdLoc;
    DispatchTable[0x2D] = &HandleStLoc;
    DispatchTable[0x2E] = &HandleLdArg;
    DispatchTable[0x2F] = &HandleStArg;
    DispatchTable[0x30] = &HandleLdStaticField;
    DispatchTable[0x31] = &HandleStStaticField;

    /* 对象操作 */
    DispatchTable[0x32] = &HandleNewObj;
    DispatchTable[0x33] = &HandleLdFld;
    DispatchTable[0x34] = &HandleStFld;
    DispatchTable[0x35] = &HandleLdSFld;
    DispatchTable[0x36] = &HandleStSFld;
    DispatchTable[0x37] = &HandleLdFlda;
    DispatchTable[0x38] = &HandleInitObj;

    /* 方法调用 */
    DispatchTable[0x39] = &HandleCall;
    DispatchTable[0x3A] = &HandleCallVirt;
    DispatchTable[0x3B] = &HandleNewObjCtor;
    DispatchTable[0x3C] = &HandleLdFtn;
    DispatchTable[0x3D] = &HandleLdVirtFtn;
    DispatchTable[0x3E] = &HandleUeCall;
    DispatchTable[0x3F] = &HandleUeSpawn;

    /* 控制流 */
    DispatchTable[0x40] = &HandleBr;
    DispatchTable[0x41] = &HandleBrTrue;
    DispatchTable[0x42] = &HandleBrFalse;
    DispatchTable[0x43] = &HandleSwitch;
    DispatchTable[0x44] = &HandleRet;
    DispatchTable[0x45] = &HandleNop;

    /* 类型操作 */
    DispatchTable[0x46] = &HandleIsInst;
    DispatchTable[0x47] = &HandleCastClass;
    DispatchTable[0x48] = &HandleBox;
    DispatchTable[0x49] = &HandleUnbox;
    DispatchTable[0x4A] = &HandleSizeof;

    /* 数组操作 */
    DispatchTable[0x4B] = &HandleNewArr;
    DispatchTable[0x4C] = &HandleLdElem;
    DispatchTable[0x4D] = &HandleStElem;
    DispatchTable[0x4E] = &HandleLdLen;
    DispatchTable[0x4F] = &HandleLdElemAddr;

    /* 间接访问 */
    DispatchTable[0x50] = &HandleLdInd;
    DispatchTable[0x51] = &HandleStInd;
    DispatchTable[0x52] = &HandleLdObj;
    DispatchTable[0x53] = &HandleStObj;
    DispatchTable[0x54] = &HandleCopyObj;

    /* 异常处理 */
    DispatchTable[0x55] = &HandleThrow;
    DispatchTable[0x56] = &HandleLeave;
    DispatchTable[0x57] = &HandleEndFinally;
    DispatchTable[0x58] = &HandleBeginCatch;
    DispatchTable[0x59] = &HandleEndCatch;
    DispatchTable[0x5A] = &HandleRethrow;

    /* Unreal 特有 */
    DispatchTable[0x5B] = &HandleUeGetReflected;
    DispatchTable[0x5C] = &HandleUeSetReflected;
    DispatchTable[0x5D] = &HandleUeBindDelegate;
    DispatchTable[0x5E] = &HandleUeTArrayAdd;
    DispatchTable[0x5F] = &HandleUeTArrayRemove;
    DispatchTable[0x60] = &HandleUeTArrayNum;
    DispatchTable[0x61] = &HandleUeSharedPtrGet;

    bDispatchTableInitialized = true;
}

// ===== FIrThreadedInterpreter 类实现 =====

FIrThreadedInterpreter::FIrThreadedInterpreter()
    : MetadataContext(nullptr)
    , CallDispatcher(nullptr)
    , OuterInterpreter(nullptr)
    , CurrentMethodDef(nullptr)
    , InlineCacheManagerPtr(nullptr)
{
    InitDispatchTable();
}

FIrThreadedInterpreter::~FIrThreadedInterpreter()
{
    /* 释放预解码缓存 */
    for (auto& Pair : PreDecodedCache)
    {
        if (Pair.Value) FMemory::Free(Pair.Value);
    }
    PreDecodedCache.Empty();
}

uint32_t FIrThreadedInterpreter::GetOpcodeIndex(EIrpOpcode Opcode)
{
    /* 将操作码映射到 dispatch table 索引
     * 操作码格式为 0xXXYY，其中 XX 是类别，YY 是类别内序号
     * 映射方式：类别 * 6 + 序号，生成连续索引 */
    uint16_t Code = static_cast<uint16_t>(Opcode);
    uint8_t Category = static_cast<uint8_t>(Code >> 8);
    uint8_t SubIndex = static_cast<uint8_t>(Code & 0xFF);
    uint32_t Index = static_cast<uint32_t>(Category - 0x01) * 6 + SubIndex;
    return Index < DISPATCH_TABLE_SIZE ? Index : 0;
}

EIrpOpcode FIrThreadedInterpreter::DecodeOpcode(const uint8* IrCode, uint32_t& Ip)
{
    uint16_t Code = static_cast<uint16_t>(IrCode[Ip]);
    ++Ip;
    if (Ip < static_cast<uint32_t>(-1))
    {
        Code |= static_cast<uint16_t>(IrCode[Ip]) << 8;
        ++Ip;
    }
    return static_cast<EIrpOpcode>(Code);
}

FIrpInstruction FIrThreadedInterpreter::DecodeInstruction(const uint8* IrCode, uint32_t& Ip, EIrpOpcode Opcode)
{
    /* 复用 FIrInterpreter 的解码逻辑 */
    return FIrInterpreter::DecodeInstruction(IrCode, Ip, Opcode);
}

int32_t FIrThreadedInterpreter::ReadInt32(const uint8* Data, uint32_t& Offset)
{
    int32_t Value = static_cast<int32_t>(Data[Offset])
                  | (static_cast<int32_t>(Data[Offset + 1]) << 8)
                  | (static_cast<int32_t>(Data[Offset + 2]) << 16)
                  | (static_cast<int32_t>(Data[Offset + 3]) << 24);
    Offset += 4;
    return Value;
}

int64_t FIrThreadedInterpreter::ReadInt64(const uint8* Data, uint32_t& Offset)
{
    int64_t Value = static_cast<int64_t>(Data[Offset])
                  | (static_cast<int64_t>(Data[Offset + 1]) << 8)
                  | (static_cast<int64_t>(Data[Offset + 2]) << 16)
                  | (static_cast<int64_t>(Data[Offset + 3]) << 24)
                  | (static_cast<int64_t>(Data[Offset + 4]) << 32)
                  | (static_cast<int64_t>(Data[Offset + 5]) << 40)
                  | (static_cast<int64_t>(Data[Offset + 6]) << 48)
                  | (static_cast<int64_t>(Data[Offset + 7]) << 56);
    Offset += 8;
    return Value;
}

float FIrThreadedInterpreter::ReadFloat(const uint8* Data, uint32_t& Offset)
{
    int32_t IntVal = ReadInt32(Data, Offset);
    float Result;
    FMemory::Memcpy(&Result, &IntVal, sizeof(float));
    return Result;
}

double FIrThreadedInterpreter::ReadDouble(const uint8* Data, uint32_t& Offset)
{
    int64_t IntVal = ReadInt64(Data, Offset);
    double Result;
    FMemory::Memcpy(&Result, &IntVal, sizeof(double));
    return Result;
}

FIrInlineCacheEntry& FIrThreadedInterpreter::GetInlineCache(int32_t SlotIndex)
{
    FIrInlineCacheEntry* Entry = InlineCacheMap.Find(SlotIndex);
    if (!Entry)
    {
        InlineCacheMap.Add(SlotIndex, FIrInlineCacheEntry());
        Entry = InlineCacheMap.Find(SlotIndex);
    }
    return *Entry;
}

FIrPreDecodedInst* FIrThreadedInterpreter::GetOrCreatePreDecoded(FIrMethodDef* MethodDef)
{
    FIrPreDecodedInst* Cached = PreDecodedCache.FindRef(MethodDef);
    if (Cached) return Cached;
    if (!MethodDef || !MethodDef->IrCode || MethodDef->IrCodeSize == 0) return nullptr;
    int32_t EstimatedCount = MethodDef->IrCodeSize / 6 + 1;
    FIrPreDecodedInst* Decoded = static_cast<FIrPreDecodedInst*>(
        FMemory::Malloc(EstimatedCount * sizeof(FIrPreDecodedInst)));
    FMemory::Memzero(Decoded, EstimatedCount * sizeof(FIrPreDecodedInst));
    uint32_t DecodeIp = 0;
    int32_t InstIndex = 0;
    const uint8* IrCode = MethodDef->IrCode;
    uint32_t IrCodeSize = MethodDef->IrCodeSize;
    while (DecodeIp < IrCodeSize && InstIndex < EstimatedCount)
    {
        Decoded[InstIndex].ByteOffset = DecodeIp;
        EIrpOpcode Opcode = DecodeOpcode(IrCode, DecodeIp);
        Decoded[InstIndex].Opcode = Opcode;
        Decoded[InstIndex].Inst = DecodeInstruction(IrCode, DecodeIp, Opcode);
        ++InstIndex;
    }
    PreDecodedCache.Add(MethodDef, Decoded);
    return Decoded;
}

EIrExecResult FIrThreadedInterpreter::ExecuteThreaded(FIrMethodDef* MethodDef, FIrStackFrame& Frame, const uint8* IrCode, uint32_t IrCodeSize)
{
    if (!IrCode || IrCodeSize == 0)
    {
        return EIrExecResult::InvalidOpcode;
    }

    CurrentMethodDef = MethodDef;
    ExceptionState.Reset();

    /* 寄存器缓存：将 Frame 的寄存器指针缓存到局部变量 */
    uint32_t Ip = 0;

    while (Ip < IrCodeSize)
    {
        /* 解码操作码 */
        EIrpOpcode Opcode = DecodeOpcode(IrCode, Ip);

        /* 通过 dispatch table 直接跳转到处理函数，无需 switch */
        uint32_t Index = GetOpcodeIndex(Opcode);
        DispatchTable[Index](*this, IrCode, Ip, Frame);

        /* 检查异常状态 */
        if (ExceptionState.bIsUnwinding)
        {
            return EIrExecResult::Exception;
        }

        /* 检查返回指令（Ip 被设置为最大值） */
        if (Ip == static_cast<uint32_t>(-1))
        {
            return EIrExecResult::Success;
        }

        /* 检查 Leave 指令（Ip 高位被设置） */
        if (Ip & 0x80000000u)
        {
            uint32_t LeaveTarget = Ip & 0x7FFFFFFFu;
            Ip = LeaveTarget;
            /* 委托给外层解释器处理 finally 边界检查 */
            FIrInterpreter* OuterInterp = GetOuterInterpreter();
            if (OuterInterp)
            {
                OuterInterp->GetExceptionState().bIsUnwinding = false;
            }
        }

        /* 检查 EndFinally 指令 */
        if (Ip == static_cast<uint32_t>(-2))
        {
            /* EndFinally：恢复异常状态并继续展开 */
            FIrInterpreter* OuterInterp = GetOuterInterpreter();
            if (OuterInterp && OuterInterp->GetExceptionState().ExceptionObject)
            {
                return EIrExecResult::Exception;
            }
            return EIrExecResult::Success;
        }
    }

    return EIrExecResult::Success;
}
