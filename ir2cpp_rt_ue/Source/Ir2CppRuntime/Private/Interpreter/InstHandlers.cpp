#include "Interpreter/InstHandlers.h"
#include "Interpreter/StackFrame.h"
#include "Interpreter/CallDispatcher.h"
#include "Interpreter/Interpreter.h"
#include "Metadata/MetadataTypes.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrMethod.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/TextProperty.h"
#include "UObject/ScriptArray.h"
#include "UObject/ScriptDelegates.h"

FIrInstHandlers::FIrInstHandlers()
    : MetadataContext(nullptr)
    , CallDispatcher(nullptr)
    , Interpreter(nullptr)
    , CurrentIp(0)
    , CurrentMethodDef(nullptr)
{
}

FIrInstHandlers::~FIrInstHandlers()
{
}

void FIrInstHandlers::SetMetadataContext(FIrMetadataContext* InContext)
{
    MetadataContext = InContext;
}

void FIrInstHandlers::SetCallDispatcher(FIrCallDispatcher* InDispatcher)
{
    CallDispatcher = InDispatcher;
}

void FIrInstHandlers::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

EIrInstResult FIrInstHandlers::HandleInstruction(EIrpOpcode Opcode, const FIrpInstruction& Inst,
                                                   FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    switch (Opcode)
    {
    // ===== 常量载入（0x01xx） =====
    case EIrpOpcode::IrpLdcI4:   return HandleLdcI4(Inst, Frame);
    case EIrpOpcode::IrpLdcI8:   return HandleLdcI8(Inst, Frame);
    case EIrpOpcode::IrpLdcR4:   return HandleLdcR4(Inst, Frame);
    case EIrpOpcode::IrpLdcR8:   return HandleLdcR8(Inst, Frame);
    case EIrpOpcode::IrpLdNull:  return HandleLdNull(Inst, Frame);
    case EIrpOpcode::IrpLdStr:   return HandleLdStr(Inst, Frame);

    // ===== 算术运算（0x02xx） =====
    case EIrpOpcode::IrpAdd:     return HandleAdd(Inst, Frame);
    case EIrpOpcode::IrpSub:     return HandleSub(Inst, Frame);
    case EIrpOpcode::IrpMul:     return HandleMul(Inst, Frame);
    case EIrpOpcode::IrpDiv:     return HandleDiv(Inst, Frame);
    case EIrpOpcode::IrpDivUn:   return HandleDivUn(Inst, Frame);
    case EIrpOpcode::IrpRem:     return HandleRem(Inst, Frame);
    case EIrpOpcode::IrpRemUn:   return HandleRemUn(Inst, Frame);
    case EIrpOpcode::IrpNeg:     return HandleNeg(Inst, Frame);
    case EIrpOpcode::IrpAddOvf:  return HandleAddOvf(Inst, Frame);
    case EIrpOpcode::IrpSubOvf:  return HandleSubOvf(Inst, Frame);
    case EIrpOpcode::IrpMulOvf:  return HandleMulOvf(Inst, Frame);

    // ===== 位运算（0x03xx） =====
    case EIrpOpcode::IrpAnd:     return HandleAnd(Inst, Frame);
    case EIrpOpcode::IrpOr:      return HandleOr(Inst, Frame);
    case EIrpOpcode::IrpXor:     return HandleXor(Inst, Frame);
    case EIrpOpcode::IrpNot:     return HandleNot(Inst, Frame);
    case EIrpOpcode::IrpShl:     return HandleShl(Inst, Frame);
    case EIrpOpcode::IrpShr:     return HandleShr(Inst, Frame);
    case EIrpOpcode::IrpShrUn:   return HandleShrUn(Inst, Frame);

    // ===== 比较运算（0x04xx） =====
    case EIrpOpcode::IrpEq:      return HandleEq(Inst, Frame);
    case EIrpOpcode::IrpNe:      return HandleNe(Inst, Frame);
    case EIrpOpcode::IrpGt:      return HandleGt(Inst, Frame);
    case EIrpOpcode::IrpGtUn:    return HandleGtUn(Inst, Frame);
    case EIrpOpcode::IrpGe:      return HandleGe(Inst, Frame);
    case EIrpOpcode::IrpGeUn:    return HandleGeUn(Inst, Frame);
    case EIrpOpcode::IrpLt:      return HandleLt(Inst, Frame);
    case EIrpOpcode::IrpLtUn:    return HandleLtUn(Inst, Frame);
    case EIrpOpcode::IrpLe:      return HandleLe(Inst, Frame);
    case EIrpOpcode::IrpLeUn:    return HandleLeUn(Inst, Frame);

    // ===== 类型转换（0x05xx） =====
    case EIrpOpcode::IrpConvI4:    return HandleConvI4(Inst, Frame);
    case EIrpOpcode::IrpConvI8:    return HandleConvI8(Inst, Frame);
    case EIrpOpcode::IrpConvR4:    return HandleConvR4(Inst, Frame);
    case EIrpOpcode::IrpConvR8:    return HandleConvR8(Inst, Frame);
    case EIrpOpcode::IrpConvPtr:   return HandleConvPtr(Inst, Frame);
    case EIrpOpcode::IrpConvOvfI4: return HandleConvOvfI4(Inst, Frame);
    case EIrpOpcode::IrpConvOvfI8: return HandleConvOvfI8(Inst, Frame);

    // ===== 变量读写（0x06xx） =====
    case EIrpOpcode::IrpLdLoc:         return HandleLdLoc(Inst, Frame);
    case EIrpOpcode::IrpStLoc:         return HandleStLoc(Inst, Frame);
    case EIrpOpcode::IrpLdArg:         return HandleLdArg(Inst, Frame);
    case EIrpOpcode::IrpStArg:         return HandleStArg(Inst, Frame);
    case EIrpOpcode::IrpLdStaticField: return HandleLdStaticField(Inst, Frame);
    case EIrpOpcode::IrpStStaticField: return HandleStStaticField(Inst, Frame);

    // ===== 对象操作（0x07xx） =====
    case EIrpOpcode::IrpNewObj:  return HandleNewObj(Inst, Frame);
    case EIrpOpcode::IrpLdFld:   return HandleLdFld(Inst, Frame);
    case EIrpOpcode::IrpStFld:   return HandleStFld(Inst, Frame);
    case EIrpOpcode::IrpLdSFld:  return HandleLdSFld(Inst, Frame);
    case EIrpOpcode::IrpStSFld:  return HandleStSFld(Inst, Frame);
    case EIrpOpcode::IrpLdFlda:  return HandleLdFlda(Inst, Frame);
    case EIrpOpcode::IrpInitObj: return HandleInitObj(Inst, Frame);

    // ===== 方法调用（0x08xx） =====
    case EIrpOpcode::IrpCall:       return HandleCall(Inst, Frame);
    case EIrpOpcode::IrpCallVirt:   return HandleCallVirt(Inst, Frame);
    case EIrpOpcode::IrpNewObjCtor: return HandleNewObjCtor(Inst, Frame);
    case EIrpOpcode::IrpLdFtn:      return HandleLdFtn(Inst, Frame);
    case EIrpOpcode::IrpLdVirtFtn:  return HandleLdVirtFtn(Inst, Frame);
    case EIrpOpcode::IrpUeCall:     return HandleUeCall(Inst, Frame);
    case EIrpOpcode::IrpUeSpawn:    return HandleUeSpawn(Inst, Frame);

    // ===== 控制流（0x09xx） =====
    case EIrpOpcode::IrpBr:      return HandleBr(Inst, Frame, OutBranchTarget);
    case EIrpOpcode::IrpBrTrue:  return HandleBrTrue(Inst, Frame, OutBranchTarget);
    case EIrpOpcode::IrpBrFalse: return HandleBrFalse(Inst, Frame, OutBranchTarget);
    case EIrpOpcode::IrpSwitch:  return HandleSwitch(Inst, Frame, OutBranchTarget);
    case EIrpOpcode::IrpRet:     return HandleRet(Inst, Frame);
    case EIrpOpcode::IrpNop:     return HandleNop(Inst, Frame);

    // ===== 类型操作（0x0Axx） =====
    case EIrpOpcode::IrpIsInst:    return HandleIsInst(Inst, Frame);
    case EIrpOpcode::IrpCastClass: return HandleCastClass(Inst, Frame);
    case EIrpOpcode::IrpBox:       return HandleBox(Inst, Frame);
    case EIrpOpcode::IrpUnbox:     return HandleUnbox(Inst, Frame);
    case EIrpOpcode::IrpSizeof:    return HandleSizeof(Inst, Frame);

    // ===== 数组操作（0x0Bxx） =====
    case EIrpOpcode::IrpNewArr:     return HandleNewArr(Inst, Frame);
    case EIrpOpcode::IrpLdElem:     return HandleLdElem(Inst, Frame);
    case EIrpOpcode::IrpStElem:     return HandleStElem(Inst, Frame);
    case EIrpOpcode::IrpLdLen:      return HandleLdLen(Inst, Frame);
    case EIrpOpcode::IrpLdElemAddr: return HandleLdElemAddr(Inst, Frame);

    // ===== 间接访问（0x0Cxx） =====
    case EIrpOpcode::IrpLdInd:   return HandleLdInd(Inst, Frame);
    case EIrpOpcode::IrpStInd:   return HandleStInd(Inst, Frame);
    case EIrpOpcode::IrpLdObj:   return HandleLdObj(Inst, Frame);
    case EIrpOpcode::IrpStObj:   return HandleStObj(Inst, Frame);
    case EIrpOpcode::IrpCopyObj: return HandleCopyObj(Inst, Frame);

    // ===== 异常处理（0x0Dxx） =====
    case EIrpOpcode::IrpThrow:      return HandleThrow(Inst, Frame);
    case EIrpOpcode::IrpLeave:      return HandleLeave(Inst, Frame, OutBranchTarget);
    case EIrpOpcode::IrpEndFinally: return HandleEndFinally(Inst, Frame);
    case EIrpOpcode::IrpBeginCatch: return HandleBeginCatch(Inst, Frame);
    case EIrpOpcode::IrpEndCatch:   return HandleEndCatch(Inst, Frame);
    case EIrpOpcode::IrpRethrow:    return HandleRethrow(Inst, Frame);

    // ===== Unreal 特有（0x0Exx） =====
    case EIrpOpcode::IrpUeGetReflected: return HandleUeGetReflected(Inst, Frame);
    case EIrpOpcode::IrpUeSetReflected: return HandleUeSetReflected(Inst, Frame);
    case EIrpOpcode::IrpUeBindDelegate: return HandleUeBindDelegate(Inst, Frame);
    case EIrpOpcode::IrpUeTArrayAdd:    return HandleUeTArrayAdd(Inst, Frame);
    case EIrpOpcode::IrpUeTArrayRemove: return HandleUeTArrayRemove(Inst, Frame);
    case EIrpOpcode::IrpUeTArrayNum:    return HandleUeTArrayNum(Inst, Frame);
    case EIrpOpcode::IrpUeSharedPtrGet: return HandleUeSharedPtrGet(Inst, Frame);

    default:
        return EIrInstResult::InvalidOpcode;
    }
}

// ===== 常量载入指令处理器 =====

EIrInstResult FIrInstHandlers::HandleLdcI4(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入 32 位整数常量到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    Frame.SetIntReg(DstReg, Inst.IntConstant);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdcI8(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入 64 位整数常量到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    Frame.SetIntReg(DstReg, Inst.IntConstant);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdcR4(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入 32 位浮点常量到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    Frame.SetFloatReg(DstReg, Inst.FloatConstant);
    Frame.SetRegType(DstReg, EIrpStackType::R4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdcR8(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入 64 位浮点常量到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    Frame.SetFloatReg(DstReg, Inst.FloatConstant);
    Frame.SetRegType(DstReg, EIrpStackType::R8);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdNull(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入 null 引用到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    Frame.SetRefReg(DstReg, nullptr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdStr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入字符串常量（通过字符串表索引）到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    int32_t StringRef = Inst.Operands[1];

    if (MetadataContext)
    {
        FString StrValue = MetadataContext->GetString(StringRef);
        /* 修复 P0-3：使用独立堆分配的 FString，避免 TArray 扩容导致悬空指针
         *  原实现使用 OwnedStrings.Add，TArray 扩容会使之前存储的字符串地址失效，
         *  导致之前设置的 RefReg 变成悬空指针。
         *  改为 new FString 独立分配，地址不会因其他字符串添加而失效 */
        FString* StrPtr = new FString(MoveTemp(StrValue));
        Frame.OwnedStringPtrs.Add(StrPtr);
        Frame.SetRefReg(DstReg, StrPtr);
    }
    else
    {
        Frame.SetRefReg(DstReg, nullptr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
    return EIrInstResult::Continue;
}

// ===== 算术运算指令处理器 =====

EIrInstResult FIrInstHandlers::HandleAdd(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 加法：DstReg = SrcReg1 + SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        /* 浮点加法 */
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 + V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        /* 整数加法 */
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        Frame.SetIntReg(DstReg, V1 + V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleSub(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 减法：DstReg = SrcReg1 - SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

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
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleMul(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 乘法：DstReg = SrcReg1 * SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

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
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleDiv(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号除法：DstReg = SrcReg1 / SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        if (V2 == 0.0)
        {
            return EIrInstResult::Exception;
        }
        Frame.SetFloatReg(DstReg, V1 / V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        if (V2 == 0)
        {
            return EIrInstResult::Exception;
        }
        Frame.SetIntReg(DstReg, V1 / V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleDivUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号除法：DstReg = (uint)SrcReg1 / (uint)SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    if (V2 == 0)
    {
        return EIrInstResult::Exception;
    }
    /* 将有符号值视为无符号进行除法 */
    uint64_t UV1 = static_cast<uint64_t>(V1);
    uint64_t UV2 = static_cast<uint64_t>(V2);
    Frame.SetIntReg(DstReg, static_cast<int64_t>(UV1 / UV2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleRem(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号取余：DstReg = SrcReg1 % SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        if (V2 == 0.0)
        {
            return EIrInstResult::Exception;
        }
        Frame.SetFloatReg(DstReg, FMath::Fmod(V1, V2));
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        if (V2 == 0)
        {
            return EIrInstResult::Exception;
        }
        Frame.SetIntReg(DstReg, V1 % V2);
        Frame.SetRegType(DstReg, (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8)
                                  ? EIrpStackType::I8 : EIrpStackType::I4);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleRemUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号取余：DstReg = (uint)SrcReg1 % (uint)SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t V2 = Frame.GetIntReg(SrcReg2);
    if (V2 == 0)
    {
        return EIrInstResult::Exception;
    }
    uint64_t UV1 = static_cast<uint64_t>(V1);
    uint64_t UV2 = static_cast<uint64_t>(V2);
    Frame.SetIntReg(DstReg, static_cast<int64_t>(UV1 % UV2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleNeg(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 取负：DstReg = -SrcReg */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];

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
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleAddOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 加法（溢出检查）：DstReg = SrcReg1 + SrcReg2，溢出时抛出异常
     * 修复 P0：原实现完全没有 AddOvf/SubOvf/MulOvf 的 case 分支和实现，
     * 使用溢出检查算术指令的代码会落入 default 返回 InvalidOpcode */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        /* 浮点加法不检查溢出（IEEE 754 有 Inf/NaN） */
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 + V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        /* 整数加法溢出检查 */
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        int64_t Result = V1 + V2;

        bool bIsI8 = (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8);
        if (!bIsI8)
        {
            /* I4 加法：检查是否超出 int32_t 范围 */
            if (Result < INT32_MIN || Result > INT32_MAX)
            {
                return EIrInstResult::Exception;
            }
        }
        else
        {
            /* I8 加法：使用位运算检测 64 位溢出
             * 如果 V1 和 V2 同号但 Result 与它们异号，则溢出 */
            if (((V1 ^ Result) & (V2 ^ Result)) < 0)
            {
                return EIrInstResult::Exception;
            }
        }
        Frame.SetIntReg(DstReg, Result);
        Frame.SetRegType(DstReg, bIsI8 ? EIrpStackType::I8 : EIrpStackType::I4);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleSubOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 减法（溢出检查）：DstReg = SrcReg1 - SrcReg2，溢出时抛出异常
     * 修复 P0：原实现没有 SubOvf 的实现 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        /* 浮点减法不检查溢出 */
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 - V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        /* 整数减法溢出检查 */
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);
        int64_t Result = V1 - V2;

        bool bIsI8 = (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8);
        if (!bIsI8)
        {
            /* I4 减法：检查是否超出 int32_t 范围 */
            if (Result < INT32_MIN || Result > INT32_MAX)
            {
                return EIrInstResult::Exception;
            }
        }
        else
        {
            /* I8 减法：如果 V1 和 V2 异号且 Result 与 V1 异号，则溢出 */
            if (((V1 ^ V2) & (V1 ^ Result)) < 0)
            {
                return EIrInstResult::Exception;
            }
        }
        Frame.SetIntReg(DstReg, Result);
        Frame.SetRegType(DstReg, bIsI8 ? EIrpStackType::I8 : EIrpStackType::I4);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleMulOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 乘法（溢出检查）：DstReg = SrcReg1 * SrcReg2，溢出时抛出异常
     * 修复 P0：原实现没有 MulOvf 的实现 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        /* 浮点乘法不检查溢出 */
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Frame.SetFloatReg(DstReg, V1 * V2);
        Frame.SetRegType(DstReg, EIrpStackType::R8);
    }
    else
    {
        /* 整数乘法溢出检查 */
        int64_t V1 = Frame.GetIntReg(SrcReg1);
        int64_t V2 = Frame.GetIntReg(SrcReg2);

        bool bIsI8 = (Type1 == EIrpStackType::I8 || Type2 == EIrpStackType::I8);
        if (!bIsI8)
        {
            /* I4 乘法：用 int64_t 计算后检查是否超出 int32_t 范围 */
            int64_t Result = V1 * V2;
            if (Result < INT32_MIN || Result > INT32_MAX)
            {
                return EIrInstResult::Exception;
            }
            Frame.SetIntReg(DstReg, Result);
            Frame.SetRegType(DstReg, EIrpStackType::I4);
        }
        else
        {
            /* I8 乘法：检测 64 位溢出
             * 如果 V2 != 0 且 Result / V2 != V1，则溢出 */
            int64_t Result = V1 * V2;
            if (V2 != 0 && Result / V2 != V1)
            {
                return EIrInstResult::Exception;
            }
            Frame.SetIntReg(DstReg, Result);
            Frame.SetRegType(DstReg, EIrpStackType::I8);
        }
    }
    return EIrInstResult::Continue;
}

// ===== 位运算指令处理器 =====

EIrInstResult FIrInstHandlers::HandleAnd(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 按位与：DstReg = SrcReg1 & SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) & Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleOr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 按位或：DstReg = SrcReg1 | SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) | Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleXor(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 按位异或：DstReg = SrcReg1 ^ SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg1) ^ Frame.GetIntReg(SrcReg2));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleNot(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 按位取反：DstReg = ~SrcReg */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    Frame.SetIntReg(DstReg, ~Frame.GetIntReg(SrcReg));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleShl(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 左移：DstReg = SrcReg1 << SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t Shift = Frame.GetIntReg(SrcReg2) & 63;
    Frame.SetIntReg(DstReg, V1 << Shift);
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleShr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号右移：DstReg = SrcReg1 >> SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    int64_t V1 = Frame.GetIntReg(SrcReg1);
    int64_t Shift = Frame.GetIntReg(SrcReg2) & 63;
    Frame.SetIntReg(DstReg, V1 >> Shift);
    Frame.SetRegType(DstReg, Frame.GetRegType(SrcReg1));
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleShrUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号右移：DstReg = (uint)SrcReg1 >> SrcReg2 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    uint64_t UV1 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg1));
    int64_t Shift = Frame.GetIntReg(SrcReg2) & 63;
    Frame.SetIntReg(DstReg, static_cast<int64_t>(UV1 >> Shift));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

// ===== 比较运算指令处理器 =====

EIrInstResult FIrInstHandlers::HandleEq(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 相等比较：DstReg = (SrcReg1 == SrcReg2) ? 1 : 0 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 == V2) ? 1 : 0;
    }
    else if (Type1 == EIrpStackType::Ref || Type1 == EIrpStackType::Obj || Type1 == EIrpStackType::Ptr
          || Type2 == EIrpStackType::Ref || Type2 == EIrpStackType::Obj || Type2 == EIrpStackType::Ptr)
    {
        void* V1 = Frame.GetRefReg(SrcReg1);
        void* V2 = Frame.GetRefReg(SrcReg2);
        Result = (V1 == V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) == Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleNe(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 不等比较：DstReg = (SrcReg1 != SrcReg2) ? 1 : 0 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 != V2) ? 1 : 0;
    }
    else if (Type1 == EIrpStackType::Ref || Type1 == EIrpStackType::Obj || Type1 == EIrpStackType::Ptr
          || Type2 == EIrpStackType::Ref || Type2 == EIrpStackType::Obj || Type2 == EIrpStackType::Ptr)
    {
        void* V1 = Frame.GetRefReg(SrcReg1);
        void* V2 = Frame.GetRefReg(SrcReg2);
        Result = (V1 != V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) != Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleGt(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号大于比较：DstReg = (SrcReg1 > SrcReg2) ? 1 : 0 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 > V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) > Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleGtUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号大于比较：DstReg = ((uint)SrcReg1 > (uint)SrcReg2) ? 1 : 0 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    uint64_t UV1 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg1));
    uint64_t UV2 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg2));
    Frame.SetIntReg(DstReg, (UV1 > UV2) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleGe(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号大于等于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 >= V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) >= Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleGeUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号大于等于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    uint64_t UV1 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg1));
    uint64_t UV2 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg2));
    Frame.SetIntReg(DstReg, (UV1 >= UV2) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLt(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号小于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 < V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) < Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLtUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号小于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    uint64_t UV1 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg1));
    uint64_t UV2 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg2));
    Frame.SetIntReg(DstReg, (UV1 < UV2) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLe(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 有符号小于等于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];

    EIrpStackType Type1 = Frame.GetRegType(SrcReg1);
    EIrpStackType Type2 = Frame.GetRegType(SrcReg2);

    int64_t Result = 0;
    if (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8
        || Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
    {
        double V1 = (Type1 == EIrpStackType::R4 || Type1 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg1) : static_cast<double>(Frame.GetIntReg(SrcReg1));
        double V2 = (Type2 == EIrpStackType::R4 || Type2 == EIrpStackType::R8)
                     ? Frame.GetFloatReg(SrcReg2) : static_cast<double>(Frame.GetIntReg(SrcReg2));
        Result = (V1 <= V2) ? 1 : 0;
    }
    else
    {
        Result = (Frame.GetIntReg(SrcReg1) <= Frame.GetIntReg(SrcReg2)) ? 1 : 0;
    }
    Frame.SetIntReg(DstReg, Result);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLeUn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 无符号小于等于比较 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg1 = Inst.Operands[1];
    int32_t SrcReg2 = Inst.Operands[2];
    uint64_t UV1 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg1));
    uint64_t UV2 = static_cast<uint64_t>(Frame.GetIntReg(SrcReg2));
    Frame.SetIntReg(DstReg, (UV1 <= UV2) ? 1 : 0);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

// ===== 类型转换指令处理器 =====

EIrInstResult FIrInstHandlers::HandleConvI4(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 I4 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    int32_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        Value = static_cast<int32_t>(Frame.GetFloatReg(SrcReg));
    }
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
    {
        Value = static_cast<int32_t>(reinterpret_cast<intptr_t>(Frame.GetRefReg(SrcReg)));
    }
    else
    {
        Value = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
    }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(Value));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvI8(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 I8 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    int64_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        Value = static_cast<int64_t>(Frame.GetFloatReg(SrcReg));
    }
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
    {
        Value = reinterpret_cast<int64_t>(Frame.GetRefReg(SrcReg));
    }
    else
    {
        Value = Frame.GetIntReg(SrcReg);
    }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvR4(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 R4 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    double Value = 0.0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        Value = Frame.GetFloatReg(SrcReg);
    }
    else
    {
        Value = static_cast<double>(Frame.GetIntReg(SrcReg));
    }
    Frame.SetFloatReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::R4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvR8(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 R8 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    double Value = 0.0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        Value = Frame.GetFloatReg(SrcReg);
    }
    else
    {
        Value = static_cast<double>(Frame.GetIntReg(SrcReg));
    }
    Frame.SetFloatReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::R8);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvPtr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 Ptr */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    if (SrcType == EIrpStackType::I4 || SrcType == EIrpStackType::I8)
    {
        Frame.SetRefReg(DstReg, reinterpret_cast<void*>(Frame.GetIntReg(SrcReg)));
    }
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj)
    {
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg));
    }
    else
    {
        Frame.SetRefReg(DstReg, nullptr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvOvfI4(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 I4（溢出检查） */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    int64_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        /* 修复 P0-10：浮点源需要先检查是否超出 int64_t 范围，再检查 int32_t 范围
         *  原实现直接 static_cast<int64_t>，UB 行为（超出 int64_t 范围的 double 转换是 UB） */
        double FloatVal = Frame.GetFloatReg(SrcReg);
        /* 检查 NaN/Inf 和超出 int64_t 范围的情况
         *  注意：INT64_MAX = 2^63 - 1 在 double 中无法精确表示，会被舍入为 2^63
         *  因此上界检查必须用 >=，否则 FloatVal = 2^63 会通过检查导致 static_cast UB
         *  INT64_MIN = -2^63 是 2 的幂，double 可精确表示，下界用 < 即可 */
        if (!FMath::IsFinite(FloatVal) ||
            FloatVal < static_cast<double>(INT64_MIN) ||
            FloatVal >= static_cast<double>(INT64_MAX))
        {
            return EIrInstResult::Exception;
        }
        Value = static_cast<int64_t>(FloatVal);
    }
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
    {
        /* 修复 P0-10：补全指针源类型处理
         *  原实现未处理 Ref/Obj/Ptr 源类型，会错误地走 else 分支从 IntReg 读取
         *  指针转为 int64_t 后需要检查是否在 int32_t 范围内（64 位指针通常超出） */
        Value = reinterpret_cast<int64_t>(Frame.GetRefReg(SrcReg));
    }
    else
    {
        Value = Frame.GetIntReg(SrcReg);
    }

    /* 溢出检查 */
    if (Value < INT32_MIN || Value > INT32_MAX)
    {
        return EIrInstResult::Exception;
    }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleConvOvfI8(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 转换为 I8（溢出检查）
     *  修复 P0-10：原注释"I8 本身不会溢出"是错误的，浮点数转 I8 仍可能溢出 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);

    int64_t Value = 0;
    if (SrcType == EIrpStackType::R4 || SrcType == EIrpStackType::R8)
    {
        /* 修复 P0-10：浮点源转 I8 需要溢出检查
         *  double 范围远超 int64_t，直接 static_cast<int64_t> 是 UB
         *  需要先检查 NaN/Inf 和超出 int64_t 范围的情况
         *  注意：INT64_MAX = 2^63 - 1 在 double 中无法精确表示，会被舍入为 2^63
         *  因此上界检查必须用 >=，否则 FloatVal = 2^63 会通过检查导致 static_cast UB
         *  INT64_MIN = -2^63 是 2 的幂，double 可精确表示，下界用 < 即可 */
        double FloatVal = Frame.GetFloatReg(SrcReg);
        if (!FMath::IsFinite(FloatVal) ||
            FloatVal < static_cast<double>(INT64_MIN) ||
            FloatVal >= static_cast<double>(INT64_MAX))
        {
            return EIrInstResult::Exception;
        }
        Value = static_cast<int64_t>(FloatVal);
    }
    else if (SrcType == EIrpStackType::Ref || SrcType == EIrpStackType::Obj || SrcType == EIrpStackType::Ptr)
    {
        /* 修复 P0-10：补全指针源类型处理
         *  原实现未处理 Ref/Obj/Ptr 源类型，会错误地走 else 分支从 IntReg 读取
         *  指针转为 int64_t 不会溢出（int64_t 足以容纳 64 位指针） */
        Value = reinterpret_cast<int64_t>(Frame.GetRefReg(SrcReg));
    }
    else
    {
        Value = Frame.GetIntReg(SrcReg);
    }
    Frame.SetIntReg(DstReg, Value);
    Frame.SetRegType(DstReg, EIrpStackType::I8);
    return EIrInstResult::Continue;
}

// ===== 变量读写指令处理器 =====

/**
 * 解析字段类型种类（修复 P0-2）
 * 优先使用 FieldDef->FieldKind（如果已正确设置），
 * 如果 FieldKind 为 Void（未设置），则通过 FieldTypeIndex 查找类型表推断类型种类
 * @param FieldDef 字段定义
 * @param MetadataContext 元数据上下文（用于类型表查找）
 * @return 字段的类型种类
 */
static EIrTypeKind ResolveFieldKind(FIrFieldDef* FieldDef, FIrMetadataContext* MetadataContext)
{
    if (!FieldDef)
    {
        return EIrTypeKind::Class;
    }

    /* 优先使用 FieldKind（如果已正确设置） */
    if (FieldDef->FieldKind != EIrTypeKind::Void)
    {
        return FieldDef->FieldKind;
    }

    /* FieldKind 未设置，尝试通过 FieldTypeIndex 查找类型表 */
    if (MetadataContext && FieldDef->FieldTypeIndex >= 0
        && FieldDef->FieldTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* FieldTypeDef = MetadataContext->TypeDefs[FieldDef->FieldTypeIndex];
        if (FieldTypeDef)
        {
            if (FieldTypeDef->bIsValueType)
            {
                return EIrTypeKind::ValueType;
            }
            if (FieldTypeDef->bIsEnum)
            {
                return EIrTypeKind::I4;
            }
            return EIrTypeKind::Class;
        }
    }

    /* 无法解析，默认按引用类型处理 */
    return EIrTypeKind::Class;
}

EIrInstResult FIrInstHandlers::HandleLdStaticField(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入局部变量：DstReg = Locals[SrcIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcIndex = Inst.Operands[1];

    /* 局部变量从参数数量之后开始索引 */
    int32_t LocalBase = Frame.GetParamCount();
    int32_t SrcReg = LocalBase + SrcIndex;

    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcReg));
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg));
        break;
    default:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg));
        break;
    }
    Frame.SetRegType(DstReg, SrcType);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStLoc(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储局部变量：Locals[DstIndex] = SrcReg */
    int32_t DstIndex = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];

    int32_t LocalBase = Frame.GetParamCount();
    int32_t DstReg = LocalBase + DstIndex;

    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcReg));
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcReg));
        break;
    default:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcReg));
        break;
    }
    Frame.SetRegType(DstReg, SrcType);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdArg(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入参数：DstReg = Params[SrcIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcIndex = Inst.Operands[1];

    EIrpStackType SrcType = Frame.GetRegType(SrcIndex);
    switch (SrcType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcIndex));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        Frame.SetFloatReg(DstReg, Frame.GetFloatReg(SrcIndex));
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
        Frame.SetRefReg(DstReg, Frame.GetRefReg(SrcIndex));
        break;
    default:
        Frame.SetIntReg(DstReg, Frame.GetIntReg(SrcIndex));
        break;
    }
    Frame.SetRegType(DstReg, SrcType);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStArg(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储参数：Params[DstIndex] = SrcReg */
    int32_t DstIndex = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];

    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        Frame.SetIntReg(DstIndex, Frame.GetIntReg(SrcReg));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        Frame.SetFloatReg(DstIndex, Frame.GetFloatReg(SrcReg));
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
        Frame.SetRefReg(DstIndex, Frame.GetRefReg(SrcReg));
        break;
    default:
        Frame.SetIntReg(DstIndex, Frame.GetIntReg(SrcReg));
        break;
    }
    Frame.SetRegType(DstIndex, SrcType);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdStaticField(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入静态字段：DstReg = StaticFields[FieldIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t FieldIndex = Inst.Operands[1];

    if (!MetadataContext || FieldIndex < 0 || FieldIndex >= MetadataContext->FieldDefs.Num())
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    FIrFieldDef* FieldDef = MetadataContext->FieldDefs[FieldIndex];
    if (!FieldDef || !FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 从静态字段存储区读取值 */
    uint8* FieldAddr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    /* 修复 P0-2：使用 ResolveFieldKind 解析字段类型，避免错误强转 FieldTypeIndex */
    EIrTypeKind FieldType = ResolveFieldKind(FieldDef, MetadataContext);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    case EIrTypeKind::R4:
        Frame.SetFloatReg(DstReg, static_cast<double>(*reinterpret_cast<float*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::R4);
        break;
    case EIrTypeKind::R8:
        Frame.SetFloatReg(DstReg, *reinterpret_cast<double*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::R8);
        break;
    case EIrTypeKind::Ptr:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        break;
    default:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStStaticField(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储静态字段：StaticFields[FieldIndex] = SrcReg */
    int32_t SrcReg = Inst.Operands[0];
    int32_t FieldIndex = Inst.Operands[1];

    if (!MetadataContext || FieldIndex < 0 || FieldIndex >= MetadataContext->FieldDefs.Num())
    {
        return EIrInstResult::Continue;
    }

    FIrFieldDef* FieldDef = MetadataContext->FieldDefs[FieldIndex];
    if (!FieldDef || !FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields)
    {
        return EIrInstResult::Continue;
    }

    uint8* FieldAddr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    /* 修复 P0-2：使用 ResolveFieldKind 解析字段类型，避免错误强转 FieldTypeIndex */
    EIrTypeKind FieldType = ResolveFieldKind(FieldDef, MetadataContext);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        *reinterpret_cast<int32_t*>(FieldAddr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        break;
    case EIrTypeKind::I8:
        *reinterpret_cast<int64_t*>(FieldAddr) = Frame.GetIntReg(SrcReg);
        break;
    case EIrTypeKind::R4:
        *reinterpret_cast<float*>(FieldAddr) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        break;
    case EIrTypeKind::R8:
        *reinterpret_cast<double*>(FieldAddr) = Frame.GetFloatReg(SrcReg);
        break;
    case EIrTypeKind::Ptr:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg);
        break;
    default:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg);
        break;
    }
    return EIrInstResult::Continue;
}

// ===== 对象操作指令处理器 =====

EIrInstResult FIrInstHandlers::HandleNewObj(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 创建对象：DstReg = new TypeDefIndex */
    int32_t DstReg = Inst.Operands[0];
    int32_t TypeDefIndex = Inst.Operands[1];

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
    if (!TypeDef)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    /* 确保类型已初始化 */
    if (!TypeDef->bIsInitialized)
    {
        TypeDef->Initialize();
    }

    UIrObject* NewObj = TypeDef->AllocateInstance();
    Frame.SetRefReg(DstReg, NewObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdFld(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入实例字段：DstReg = ObjReg->Fields[FieldIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];
    int32_t FieldIndex = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    if (!MetadataContext || FieldIndex < 0 || FieldIndex >= MetadataContext->FieldDefs.Num())
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    FIrFieldDef* FieldDef = MetadataContext->FieldDefs[FieldIndex];
    if (!FieldDef)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    uint8* FieldAddr = Obj->FieldsData + FieldDef->Offset;
    /* 修复 P0-2：使用 ResolveFieldKind 解析字段类型，避免错误强转 FieldTypeIndex */
    EIrTypeKind FieldType = ResolveFieldKind(FieldDef, MetadataContext);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    case EIrTypeKind::R4:
        Frame.SetFloatReg(DstReg, static_cast<double>(*reinterpret_cast<float*>(FieldAddr)));
        Frame.SetRegType(DstReg, EIrpStackType::R4);
        break;
    case EIrTypeKind::R8:
        Frame.SetFloatReg(DstReg, *reinterpret_cast<double*>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::R8);
        break;
    case EIrTypeKind::Ptr:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        break;
    default:
        Frame.SetRefReg(DstReg, *reinterpret_cast<void**>(FieldAddr));
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStFld(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储实例字段：ObjReg->Fields[FieldIndex] = SrcReg */
    int32_t ObjReg = Inst.Operands[0];
    int32_t FieldIndex = Inst.Operands[1];
    int32_t SrcReg = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData)
    {
        return EIrInstResult::Continue;
    }

    if (!MetadataContext || FieldIndex < 0 || FieldIndex >= MetadataContext->FieldDefs.Num())
    {
        return EIrInstResult::Continue;
    }

    FIrFieldDef* FieldDef = MetadataContext->FieldDefs[FieldIndex];
    if (!FieldDef)
    {
        return EIrInstResult::Continue;
    }

    uint8* FieldAddr = Obj->FieldsData + FieldDef->Offset;
    /* 修复 P0-2：使用 ResolveFieldKind 解析字段类型，避免错误强转 FieldTypeIndex */
    EIrTypeKind FieldType = ResolveFieldKind(FieldDef, MetadataContext);
    switch (FieldType)
    {
    case EIrTypeKind::I4:
        *reinterpret_cast<int32_t*>(FieldAddr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        break;
    case EIrTypeKind::I8:
        *reinterpret_cast<int64_t*>(FieldAddr) = Frame.GetIntReg(SrcReg);
        break;
    case EIrTypeKind::R4:
        *reinterpret_cast<float*>(FieldAddr) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        break;
    case EIrTypeKind::R8:
        *reinterpret_cast<double*>(FieldAddr) = Frame.GetFloatReg(SrcReg);
        break;
    case EIrTypeKind::Ptr:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg);
        break;
    default:
        *reinterpret_cast<void**>(FieldAddr) = Frame.GetRefReg(SrcReg);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdSFld(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入静态字段（兼容），委托到 HandleLdStaticField */
    return HandleLdStaticField(Inst, Frame);
}

EIrInstResult FIrInstHandlers::HandleStSFld(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储静态字段（兼容），委托到 HandleStStaticField */
    return HandleStStaticField(Inst, Frame);
}

EIrInstResult FIrInstHandlers::HandleLdFlda(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入字段地址：DstReg = &ObjReg->Fields[FieldIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];
    int32_t FieldIndex = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->FieldsData)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    if (!MetadataContext || FieldIndex < 0 || FieldIndex >= MetadataContext->FieldDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    FIrFieldDef* FieldDef = MetadataContext->FieldDefs[FieldIndex];
    if (!FieldDef)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    uint8* FieldAddr = Obj->FieldsData + FieldDef->Offset;
    Frame.SetRefReg(DstReg, FieldAddr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleInitObj(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 初始化对象：将目标地址的内容清零 */
    int32_t DstReg = Inst.Operands[0];
    int32_t TypeDefIndex = Inst.Operands[1];

    void* DstPtr = Frame.GetRefReg(DstReg);
    if (!DstPtr)
    {
        return EIrInstResult::Continue;
    }

    int32_t Size = 0;
    if (MetadataContext && TypeDefIndex >= 0 && TypeDefIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
        if (TypeDef)
        {
            Size = static_cast<int32_t>(TypeDef->Size);
        }
    }

    if (Size > 0)
    {
        FMemory::Memzero(DstPtr, Size);
    }
    return EIrInstResult::Continue;
}

// ===== 方法调用指令处理器 =====

/**
 * 将 EIrTypeKind 转换为 EIrpStackType，用于参数类型分派读取寄存器 
 */
static EIrpStackType IrTypeKindToStackType(EIrTypeKind Kind)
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
 * 浮点参数通过内部缓冲区传递，避免内存泄漏 
 * @param Frame     当前栈帧
 * @param RegIndex  寄存器索引
 * @param ParamType 参数栈类型
 * @param OutArg    输出参数指针
 * @param FloatBuf  浮点缓冲区指针（需由调用方保证生命周期覆盖调用期间）
 * @return 是否成功读取
 */
static bool ReadArgFromReg(FIrStackFrame& Frame, int32_t RegIndex, EIrpStackType ParamType,
                           void*& OutArg, double& FloatBuf)
{
    switch (ParamType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::I8:
    case EIrpStackType::Ptr:
        /* 整数/指针参数：将整数值转为指针传递 */
        OutArg = reinterpret_cast<void*>(Frame.GetIntReg(RegIndex));
        break;
    case EIrpStackType::R4:
    case EIrpStackType::R8:
        /* 浮点参数：通过缓冲区传递，避免 void* 截断 */
        FloatBuf = Frame.GetFloatReg(RegIndex);
        OutArg = &FloatBuf;
        break;
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    case EIrpStackType::ValueType:
    default:
        /* 引用/对象/值类型参数：从引用寄存器读取 */
        OutArg = Frame.GetRefReg(RegIndex);
        break;
    }
    return true;
}

/**
 * 根据方法定义的 ParamTypes 收集所有参数到 void* 数组 
 * 浮点参数使用局部缓冲区，无需额外释放 
 * @param Frame     当前栈帧
 * @param MethodDef 方法定义（可为 nullptr，此时全部按 Ref 读取）
 * @param ArgCount  参数数量
 * @param OutArgs   输出参数数组（调用方分配，大小 >= ArgCount）
 * @param FloatBufs 浮点缓冲区数组（调用方分配，大小 >= ArgCount）
 */
static void CollectArgsByType(FIrStackFrame& Frame, FIrMethodDef* MethodDef,
                              int32_t ArgCount, void** OutArgs, double* FloatBufs)
{
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        /* 根据方法元数据的参数类型决定从哪个寄存器读取 */
        EIrpStackType ParamType = EIrpStackType::Ref;
        if (MethodDef && i < MethodDef->ParamTypes.Num())
        {
            ParamType = IrTypeKindToStackType(MethodDef->ParamTypes[i]);
        }
        ReadArgFromReg(Frame, i, ParamType, OutArgs[i], FloatBufs[i]);
    }
}

/**
 * 根据方法返回值类型将 RetValue 存储到正确的寄存器（修复 P0-6）
 * 原实现统一按 Ref 存储，导致整数/浮点返回值丢失
 * @param Frame     当前栈帧
 * @param MethodDef 方法定义（包含 ReturnType 信息）
 * @param DstReg    目标寄存器索引
 * @param RetValue  返回值（void* 形式，由 Interpreter::Execute 提取）
 */
static void StoreReturnValueByType(FIrStackFrame& Frame, FIrMethodDef* MethodDef,
                                   int32_t DstReg, void* RetValue)
{
    if (!MethodDef || MethodDef->ReturnType == EIrTypeKind::Void)
    {
        return;
    }

    switch (MethodDef->ReturnType)
    {
    case EIrTypeKind::I4:
        /* 整数返回值：RetValue 是从 int64_t 转换而来的 void* */
        Frame.SetIntReg(DstReg, reinterpret_cast<int64_t>(RetValue));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, reinterpret_cast<int64_t>(RetValue));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    case EIrTypeKind::R4:
        /* 浮点返回值：RetValue 的位模式是 double */
        {
            double FloatVal = *reinterpret_cast<double*>(&RetValue);
            Frame.SetFloatReg(DstReg, FloatVal);
            Frame.SetRegType(DstReg, EIrpStackType::R4);
        }
        break;
    case EIrTypeKind::R8:
        {
            double FloatVal = *reinterpret_cast<double*>(&RetValue);
            Frame.SetFloatReg(DstReg, FloatVal);
            Frame.SetRegType(DstReg, EIrpStackType::R8);
        }
        break;
    case EIrTypeKind::Ptr:
    case EIrTypeKind::FnPtr:
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        break;
    case EIrTypeKind::Ref:
    case EIrTypeKind::ByRef:
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        break;
    case EIrTypeKind::ValueType:
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::ValueType);
        break;
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
    default:
        /* 引用类型返回值 */
        Frame.SetRefReg(DstReg, RetValue);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        break;
    }
}

EIrInstResult FIrInstHandlers::HandleCall(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 直接调用方法 */
    int32_t DstReg = Inst.Operands[0];
    int32_t MethodDefIndex = Inst.Operands[1];
    int32_t ArgCount = Inst.Operands[2];

    if (!MetadataContext || MethodDefIndex < 0 || MethodDefIndex >= MetadataContext->MethodDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrMethodDef* MethodDef = MetadataContext->MethodDefs[MethodDefIndex];
    if (!MethodDef)
    {
        return EIrInstResult::Exception;
    }

    /* 根据参数类型从正确的寄存器收集参数 */
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    CollectArgsByType(Frame, MethodDef, ArgCount, Args, FloatBufs);

    void* RetValue = nullptr;
    bool bSuccess = false;

    if (MethodDef->bIsHotUpdate && CallDispatcher)
    {
        /* 热更新方法：通过调用分派器执行 */
        bSuccess = CallDispatcher->CallHotUpdateMethod(MethodDef, Args, ArgCount, &RetValue);
    }
    else if (CallDispatcher)
    {
        /* 修复 P0-5：AOT 方法调用需要传递函数指针
         *  原实现传 nullptr，导致 CallAotMethod 直接返回 false
         *  AOT 方法的函数指针存储在 MethodDef->IrCode 中（以 uint8* 形式）
         *  对于实例方法，参数 0 是 this 指针，CollectArgsByType 已从寄存器 0 读取
         *  对于静态方法，参数 0..ArgCount-1 是实际参数 */
        void* AotFnPtr = reinterpret_cast<void*>(MethodDef->IrCode);
        bSuccess = CallDispatcher->CallAotMethod(AotFnPtr, Args, ArgCount, &RetValue);
    }

    FMemory::Free(FloatBufs);
    FMemory::Free(Args);

    if (!bSuccess)
    {
        /* 调用失败，检查是否是异常导致的，如果是则传播异常 */
        if (Interpreter)
        {
            const FIrExceptionState& ExState = Interpreter->GetExceptionState();
            if (ExState.bIsUnwinding && ExState.ExceptionObject)
            {
                /* 跨方法异常传播：将异常对象设置到寄存器 0 */
                Frame.SetRefReg(0, ExState.ExceptionObject);
                Frame.SetRegType(0, EIrpStackType::Obj);
                /* 异常状态保留在全局 ExceptionState 中，由 ExecuteInner 的异常处理逻辑处理 */
            }
        }
        return EIrInstResult::Exception;
    }

    /* 存储返回值 */
    if (MethodDef->ReturnType != EIrTypeKind::Void)
    {
        /* 修复 P0-6：根据 ReturnType 分派返回值到正确的寄存器
         *  原实现统一按 Ref 存储，导致整数/浮点返回值丢失 */
        StoreReturnValueByType(Frame, MethodDef, DstReg, RetValue);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleCallVirt(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 虚函数调用 */
    int32_t DstReg = Inst.Operands[0];
    int32_t MethodDefIndex = Inst.Operands[1];
    int32_t ArgCount = Inst.Operands[2];

    if (!MetadataContext || MethodDefIndex < 0 || MethodDefIndex >= MetadataContext->MethodDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrMethodDef* MethodDef = MetadataContext->MethodDefs[MethodDefIndex];
    if (!MethodDef)
    {
        return EIrInstResult::Exception;
    }

    /* 获取 this 对象（参数 0） */
    UIrObject* ThisObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(0));
    if (!ThisObj)
    {
        return EIrInstResult::Exception;
    }

    /* 通过虚表分派 */
    FIrMethodDef* ActualMethod = nullptr;
    if (CallDispatcher && ThisObj->VTable && MethodDef->Slot >= 0)
    {
        ActualMethod = CallDispatcher->DispatchVirtualCall(
            MetadataContext->TypeDefs[ThisObj->TypeId], MethodDef->Slot);
    }
    if (!ActualMethod)
    {
        ActualMethod = MethodDef;
    }

    /* 根据参数类型从正确的寄存器收集参数 */
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    CollectArgsByType(Frame, ActualMethod, ArgCount, Args, FloatBufs);

    void* RetValue = nullptr;
    bool bSuccess = false;

    if (ActualMethod->bIsHotUpdate && CallDispatcher)
    {
        bSuccess = CallDispatcher->CallHotUpdateMethod(ActualMethod, Args, ArgCount, &RetValue);
    }
    else if (CallDispatcher)
    {
        /* 修复 P0-5：AOT 方法调用需要传递函数指针
         *  原实现传 nullptr，导致 CallAotMethod 直接返回 false
         *  AOT 方法的函数指针存储在 ActualMethod->IrCode 中（以 uint8* 形式） */
        void* AotFnPtr = reinterpret_cast<void*>(ActualMethod->IrCode);
        bSuccess = CallDispatcher->CallAotMethod(AotFnPtr, Args, ArgCount, &RetValue);
    }

    FMemory::Free(FloatBufs);
    FMemory::Free(Args);

    if (!bSuccess)
    {
        /* 调用失败，检查是否是异常导致的，如果是则传播异常 */
        if (Interpreter)
        {
            const FIrExceptionState& ExState = Interpreter->GetExceptionState();
            if (ExState.bIsUnwinding && ExState.ExceptionObject)
            {
                /* 跨方法异常传播：将异常对象设置到寄存器 0 */
                Frame.SetRefReg(0, ExState.ExceptionObject);
                Frame.SetRegType(0, EIrpStackType::Obj);
                /* 异常状态保留在全局 ExceptionState 中，由 ExecuteInner 的异常处理逻辑处理 */
            }
        }
        return EIrInstResult::Exception;
    }

    if (ActualMethod->ReturnType != EIrTypeKind::Void)
    {
        /* 修复 P0-6：根据 ReturnType 分派返回值到正确的寄存器
         *  原实现统一按 Ref 存储，导致整数/浮点返回值丢失 */
        StoreReturnValueByType(Frame, ActualMethod, DstReg, RetValue);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleNewObjCtor(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 调用构造函数：创建对象并调用 ctor */
    int32_t DstReg = Inst.Operands[0];
    int32_t MethodDefIndex = Inst.Operands[1];
    int32_t ArgCount = Inst.Operands[2];

    if (!MetadataContext || MethodDefIndex < 0 || MethodDefIndex >= MetadataContext->MethodDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrMethodDef* CtorMethod = MetadataContext->MethodDefs[MethodDefIndex];
    if (!CtorMethod)
    {
        return EIrInstResult::Exception;
    }

    /* 修复 P0-9：放宽 ParamCount 检查
     *  原实现 CtorMethod->ParamCount < 1 会拒绝无参构造函数（ParamCount 可能为 0）
     *  ArgCount 包含 this 指针，对于实例构造函数至少为 1
     *  ParamCount 是不含 this 的参数数量，无参构造函数 ParamCount = 0 是合法的 */
    if (ArgCount < 1)
    {
        return EIrInstResult::Exception;
    }

    /* 查找声明类型并创建对象 */
    int32_t TypeDefIndex = -1;
    for (int32_t i = 0; i < MetadataContext->TypeDefs.Num(); ++i)
    {
        if (MetadataContext->TypeDefs[i]->Methods.Contains(CtorMethod))
        {
            TypeDefIndex = i;
            break;
        }
    }

    if (TypeDefIndex < 0)
    {
        return EIrInstResult::Exception;
    }

    FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
    if (!TypeDef->bIsInitialized)
    {
        TypeDef->Initialize();
    }

    UIrObject* NewObj = TypeDef->AllocateInstance();
    if (!NewObj)
    {
        return EIrInstResult::Exception;
    }

    /* 调用构造函数：参数 0 为 this，其余参数按类型从寄存器读取 */
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    Args[0] = NewObj;
    /* 构造函数的 ParamTypes[0] 是 this（对象引用），从索引 1 开始才是实际参数 */
    for (int32_t i = 1; i < ArgCount; ++i)
    {
        /* 参数类型从 ParamTypes[i] 获取（ParamTypes[0] 为 this 类型） */
        EIrpStackType ParamType = EIrpStackType::Ref;
        if (CtorMethod && i < CtorMethod->ParamTypes.Num())
        {
            ParamType = IrTypeKindToStackType(CtorMethod->ParamTypes[i]);
        }
        ReadArgFromReg(Frame, i, ParamType, Args[i], FloatBufs[i]);
    }

    /* 修复 P0-9：补全 AOT 构造函数调用分支并检查返回值
     *  原实现只有热更新方法分支，且未检查 CallHotUpdateMethod 返回值
     *  对于 AOT 构造函数，需要通过 CallAotMethod 传递函数指针（存储在 CtorMethod->IrCode 中）
     *  构造函数返回值类型为 Void，因此 RetValue 传 nullptr */
    bool bSuccess = false;
    if (CtorMethod->bIsHotUpdate && CallDispatcher)
    {
        bSuccess = CallDispatcher->CallHotUpdateMethod(CtorMethod, Args, ArgCount, nullptr);
    }
    else if (CallDispatcher)
    {
        /* AOT 构造函数：函数指针存储在 CtorMethod->IrCode 中（以 uint8* 形式） */
        void* AotFnPtr = reinterpret_cast<void*>(CtorMethod->IrCode);
        bSuccess = CallDispatcher->CallAotMethod(AotFnPtr, Args, ArgCount, nullptr);
    }

    FMemory::Free(FloatBufs);
    FMemory::Free(Args);

    if (!bSuccess)
    {
        /* 调用失败，检查是否是异常导致的，如果是则传播异常 */
        if (Interpreter)
        {
            const FIrExceptionState& ExState = Interpreter->GetExceptionState();
            if (ExState.bIsUnwinding && ExState.ExceptionObject)
            {
                /* 跨方法异常传播：将异常对象设置到寄存器 0 */
                Frame.SetRefReg(0, ExState.ExceptionObject);
                Frame.SetRegType(0, EIrpStackType::Obj);
                /* 异常状态保留在全局 ExceptionState 中，由 ExecuteInner 的异常处理逻辑处理 */
            }
        }
        return EIrInstResult::Exception;
    }

    Frame.SetRefReg(DstReg, NewObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdFtn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入函数指针：DstReg = &MethodDefIndex */
    int32_t DstReg = Inst.Operands[0];
    int32_t MethodDefIndex = Inst.Operands[1];

    if (!MetadataContext || MethodDefIndex < 0 || MethodDefIndex >= MetadataContext->MethodDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    FIrMethodDef* MethodDef = MetadataContext->MethodDefs[MethodDefIndex];
    if (MethodDef && MethodDef->bIsHotUpdate)
    {
        /* 热更新方法返回 IR 代码指针 */
        Frame.SetRefReg(DstReg, MethodDef->IrCode);
    }
    else
    {
        Frame.SetRefReg(DstReg, nullptr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdVirtFtn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入虚函数指针：DstReg = ObjReg->VTable[SlotIndex] */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];
    int32_t SlotIndex = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj || !Obj->VTable)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    void* FnPtr = Obj->VTable->GetFnPtr(SlotIndex);
    if (!FnPtr)
    {
        uint8* IrCode = Obj->VTable->GetIrCode(SlotIndex);
        FnPtr = IrCode;
    }
    Frame.SetRefReg(DstReg, FnPtr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeCall(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 调用 Unreal 反射函数 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArgCount = Inst.Operands[2];

    /* 修复 P0-4：64 位指针截断问题
     *  原实现使用 int32_t FunctionRef = Inst.Operands[1] 存储 UFunction* 指针，
     *  在 64 位系统上会截断高 32 位，导致指针错误。
     *  改为优先使用 IntConstant（int64_t）存储 64 位指针，
     *  如果 IntConstant 为 0 则回退到 Operands[1]（向后兼容） */
    UFunction* Function = nullptr;
    if (Inst.IntConstant != 0)
    {
        Function = reinterpret_cast<UFunction*>(Inst.IntConstant);
    }
    else
    {
        Function = reinterpret_cast<UFunction*>(static_cast<intptr_t>(Inst.Operands[1]));
    }

    if (!Function || !CallDispatcher)
    {
        return EIrInstResult::Exception;
    }

    /* UE 函数调用：参数按寄存器类型分派读取（UE 函数无 ParamTypes，使用寄存器类型推断） */
    void** Args = static_cast<void**>(FMemory::Malloc(ArgCount * sizeof(void*)));
    double* FloatBufs = static_cast<double*>(FMemory::Malloc(ArgCount * sizeof(double)));
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        /* UE 函数调用无 FIrMethodDef，根据当前寄存器的实际类型分派读取 */
        EIrpStackType RegType = Frame.GetRegType(i);
        ReadArgFromReg(Frame, i, RegType, Args[i], FloatBufs[i]);
    }

    void* RetValue = nullptr;
    bool bSuccess = CallDispatcher->CallUeFunction(Function, Args, ArgCount, &RetValue);

    FMemory::Free(FloatBufs);
    FMemory::Free(Args);

    if (!bSuccess)
    {
        return EIrInstResult::Exception;
    }

    Frame.SetRefReg(DstReg, RetValue);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeSpawn(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* Spawn Unreal 对象 */
    int32_t DstReg = Inst.Operands[0];
    int32_t TypeDefIndex = Inst.Operands[1];

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
    UClass* UeClass = TypeDef ? TypeDef->UeClass : nullptr;
    if (!UeClass)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    UObject* SpawnedObj = NewObject<UObject>(GetTransientPackage(), UeClass);
    Frame.SetRefReg(DstReg, SpawnedObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

// ===== 控制流指令处理器 =====

EIrInstResult FIrInstHandlers::HandleBr(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    /* 无条件跳转 */
    OutBranchTarget = Inst.Operands[0];
    return EIrInstResult::Branch;
}

EIrInstResult FIrInstHandlers::HandleBrTrue(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    /* 非零跳转 */
    int32_t CondReg = Inst.Operands[0];
    int32_t Target = Inst.Operands[1];

    EIrpStackType CondType = Frame.GetRegType(CondReg);
    bool bCondition = false;
    if (CondType == EIrpStackType::R4 || CondType == EIrpStackType::R8)
    {
        bCondition = (Frame.GetFloatReg(CondReg) != 0.0);
    }
    else if (CondType == EIrpStackType::Ref || CondType == EIrpStackType::Obj || CondType == EIrpStackType::Ptr)
    {
        bCondition = (Frame.GetRefReg(CondReg) != nullptr);
    }
    else
    {
        bCondition = (Frame.GetIntReg(CondReg) != 0);
    }

    if (bCondition)
    {
        OutBranchTarget = Target;
        return EIrInstResult::Branch;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleBrFalse(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    /* 零跳转 */
    int32_t CondReg = Inst.Operands[0];
    int32_t Target = Inst.Operands[1];

    EIrpStackType CondType = Frame.GetRegType(CondReg);
    bool bCondition = false;
    if (CondType == EIrpStackType::R4 || CondType == EIrpStackType::R8)
    {
        bCondition = (Frame.GetFloatReg(CondReg) != 0.0);
    }
    else if (CondType == EIrpStackType::Ref || CondType == EIrpStackType::Obj || CondType == EIrpStackType::Ptr)
    {
        bCondition = (Frame.GetRefReg(CondReg) != nullptr);
    }
    else
    {
        bCondition = (Frame.GetIntReg(CondReg) != 0);
    }

    if (!bCondition)
    {
        OutBranchTarget = Target;
        return EIrInstResult::Branch;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleSwitch(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    /* switch 跳转：根据索引值跳转到对应目标 */
    int32_t IndexReg = Inst.Operands[0];
    int32_t CaseCount = Inst.Operands[1];

    int64_t Index = Frame.GetIntReg(IndexReg);
    if (Index >= 0 && Index < CaseCount)
    {
        /* 目标偏移存储在指令之后的连续 int32 数组中
         * 此处使用 IntConstant 作为临时存储，实际需要从字节流读取
         * 当前简化实现：使用 IntConstant 存储默认目标 */
        OutBranchTarget = static_cast<int32_t>(Inst.IntConstant + Index * 4);
        return EIrInstResult::Branch;
    }
    /* 超出范围则继续下一条指令 */
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleRet(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 返回：将返回值存入寄存器 0 */
    int32_t SrcReg = Inst.Operands[0];
    if (SrcReg != 0)
    {
        EIrpStackType SrcType = Frame.GetRegType(SrcReg);
        switch (SrcType)
        {
        case EIrpStackType::I4:
        case EIrpStackType::I8:
        case EIrpStackType::Ptr:
            Frame.SetIntReg(0, Frame.GetIntReg(SrcReg));
            break;
        case EIrpStackType::R4:
        case EIrpStackType::R8:
            Frame.SetFloatReg(0, Frame.GetFloatReg(SrcReg));
            break;
        case EIrpStackType::Ref:
        case EIrpStackType::Obj:
        case EIrpStackType::ValueType:
            Frame.SetRefReg(0, Frame.GetRefReg(SrcReg));
            break;
        default:
            Frame.SetIntReg(0, Frame.GetIntReg(SrcReg));
            break;
        }
        Frame.SetRegType(0, SrcType);
    }
    return EIrInstResult::Return;
}

EIrInstResult FIrInstHandlers::HandleNop(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 空操作 */
    return EIrInstResult::Continue;
}

// ===== 类型操作指令处理器 =====

EIrInstResult FIrInstHandlers::HandleIsInst(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 类型检查（isinst）：如果对象是指定类型则返回对象，否则返回 null */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];
    int32_t TypeDefIndex = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    FIrTypeDef* TargetType = MetadataContext->TypeDefs[TypeDefIndex];
    FIrTypeDef* ObjType = (Obj->TypeId >= 0 && Obj->TypeId < MetadataContext->TypeDefs.Num())
                          ? MetadataContext->TypeDefs[Obj->TypeId] : nullptr;

    if (ObjType && TargetType && ObjType->IsSubclassOf(TargetType))
    {
        Frame.SetRefReg(DstReg, Obj);
    }
    else
    {
        Frame.SetRefReg(DstReg, nullptr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleCastClass(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 类型转换（castclass）：如果对象不是指定类型则抛出异常 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];
    int32_t TypeDefIndex = Inst.Operands[2];

    UIrObject* Obj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ObjReg));
    if (!Obj)
    {
        /* null 引用可以转换为任何引用类型 */
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Obj);
        return EIrInstResult::Continue;
    }

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrTypeDef* TargetType = MetadataContext->TypeDefs[TypeDefIndex];
    FIrTypeDef* ObjType = (Obj->TypeId >= 0 && Obj->TypeId < MetadataContext->TypeDefs.Num())
                          ? MetadataContext->TypeDefs[Obj->TypeId] : nullptr;

    if (ObjType && TargetType && ObjType->IsSubclassOf(TargetType))
    {
        Frame.SetRefReg(DstReg, Obj);
    }
    else
    {
        /* 类型不匹配，抛出 InvalidCastException */
        return EIrInstResult::Exception;
    }
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleBox(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 装箱：将值类型包装为对象引用 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    int32_t TypeDefIndex = Inst.Operands[2];

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
    if (!TypeDef)
    {
        return EIrInstResult::Exception;
    }

    if (!TypeDef->bIsInitialized)
    {
        TypeDef->Initialize();
    }

    /* 分配装箱对象 */
    UIrObject* BoxedObj = TypeDef->AllocateInstance();
    if (!BoxedObj || !BoxedObj->FieldsData)
    {
        return EIrInstResult::Exception;
    }

    /* 将值类型数据复制到装箱对象的字段区域 */
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (SrcType)
    {
    case EIrpStackType::I4:
        *reinterpret_cast<int32_t*>(BoxedObj->FieldsData) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        break;
    case EIrpStackType::I8:
        *reinterpret_cast<int64_t*>(BoxedObj->FieldsData) = Frame.GetIntReg(SrcReg);
        break;
    case EIrpStackType::R4:
        *reinterpret_cast<float*>(BoxedObj->FieldsData) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        break;
    case EIrpStackType::R8:
        *reinterpret_cast<double*>(BoxedObj->FieldsData) = Frame.GetFloatReg(SrcReg);
        break;
    default:
        break;
    }

    Frame.SetRefReg(DstReg, BoxedObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUnbox(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 拆箱：从装箱对象中提取值类型数据 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    int32_t TypeDefIndex = Inst.Operands[2];

    UIrObject* BoxedObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(SrcReg));
    if (!BoxedObj || !BoxedObj->FieldsData)
    {
        return EIrInstResult::Exception;
    }

    if (!MetadataContext || TypeDefIndex < 0 || TypeDefIndex >= MetadataContext->TypeDefs.Num())
    {
        return EIrInstResult::Exception;
    }

    FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
    if (!TypeDef)
    {
        return EIrInstResult::Exception;
    }

    /* 从装箱对象的字段区域读取值类型数据 */
    uint8* Data = BoxedObj->FieldsData;
    EIrTypeKind TypeKind = static_cast<EIrTypeKind>(TypeDef->TypeId >= 0 ? TypeDef->TypeId : 0);
    switch (TypeDef->bIsValueType ? EIrTypeKind::ValueType : EIrTypeKind::Class)
    {
    case EIrTypeKind::I4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(Data)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case EIrTypeKind::I8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(Data));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    case EIrTypeKind::R4:
        Frame.SetFloatReg(DstReg, static_cast<double>(*reinterpret_cast<float*>(Data)));
        Frame.SetRegType(DstReg, EIrpStackType::R4);
        break;
    case EIrTypeKind::R8:
        Frame.SetFloatReg(DstReg, *reinterpret_cast<double*>(Data));
        Frame.SetRegType(DstReg, EIrpStackType::R8);
        break;
    default:
        /* 复杂值类型：返回字段数据指针 */
        Frame.SetRefReg(DstReg, Data);
        Frame.SetRegType(DstReg, EIrpStackType::ValueType);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleSizeof(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 获取类型大小 */
    int32_t DstReg = Inst.Operands[0];
    int32_t TypeDefIndex = Inst.Operands[1];

    int32_t Size = 0;
    if (MetadataContext && TypeDefIndex >= 0 && TypeDefIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[TypeDefIndex];
        if (TypeDef)
        {
            Size = static_cast<int32_t>(TypeDef->Size);
        }
    }
    Frame.SetIntReg(DstReg, static_cast<int64_t>(Size));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

// ===== 数组操作指令处理器 =====

EIrInstResult FIrInstHandlers::HandleNewArr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 创建数组 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ElemTypeDefIndex = Inst.Operands[1];
    int32_t LengthReg = Inst.Operands[2];

    int64_t Length = Frame.GetIntReg(LengthReg);
    if (Length < 0)
    {
        return EIrInstResult::Exception;
    }

    /* 确定元素大小 */
    int32_t ElemSize = sizeof(void*);
    if (MetadataContext && ElemTypeDefIndex >= 0 && ElemTypeDefIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* ElemType = MetadataContext->TypeDefs[ElemTypeDefIndex];
        if (ElemType)
        {
            ElemSize = ElemType->bIsValueType ? static_cast<int32_t>(ElemType->Size) : sizeof(void*);
        }
    }

    /* 修复 P0-7：使用 int64_t 计算总大小，避免整数溢出
     *  原实现使用 int32_t TotalSize，当 Length * ElemSize 超过 INT32_MAX 时会溢出
     *  新的内存布局：[UIrObject 头部][int32_t Length][int32_t ElemSize][元素数据...]
     *  FieldsData 指向元素数据起始位置
     *  Length 存储在 FieldsData - 8
     *  ElemSize 存储在 FieldsData - 4 */
    int64_t HeaderSize = sizeof(int32_t) + sizeof(int32_t); /* Length + ElemSize */
    int64_t ElementsSize = Length * static_cast<int64_t>(ElemSize);
    int64_t TotalSize = static_cast<int64_t>(sizeof(UIrObject)) + HeaderSize + ElementsSize;

    /* 溢出检查 */
    if (TotalSize > INT32_MAX || ElementsSize < 0)
    {
        return EIrInstResult::Exception;
    }

    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(FMemory::Malloc(static_cast<SIZE_T>(TotalSize), alignof(UIrObject)));
    if (!ArrObj)
    {
        return EIrInstResult::Exception;
    }
    FMemory::Memzero(ArrObj, static_cast<SIZE_T>(TotalSize));
    ArrObj->TypeId = -1;
    ArrObj->VTable = nullptr;
    ArrObj->UeObject = nullptr;

    /* FieldsData 指向元素数据起始位置（跳过 Length 和 ElemSize） */
    uint8* HeaderAddr = reinterpret_cast<uint8*>(ArrObj) + sizeof(UIrObject);
    *reinterpret_cast<int32_t*>(HeaderAddr) = static_cast<int32_t>(Length);
    *reinterpret_cast<int32_t*>(HeaderAddr + sizeof(int32_t)) = ElemSize;
    ArrObj->FieldsData = HeaderAddr + HeaderSize;

    Frame.SetRefReg(DstReg, ArrObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdElem(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入数组元素 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];
    int32_t IndexReg = Inst.Operands[2];

    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    int64_t Index = Frame.GetIntReg(IndexReg);
    /* 修复 P0-7/P0-8：从 FieldsData - 8 读取 Length，从 FieldsData - 4 读取 ElemSize
     *  原实现从 FieldsData - sizeof(int32_t) 读取 Length，且按 void* 步长寻址 */
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 8);
    int32_t ElemSize = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 4);
    if (Index < 0 || Index >= ArrLen)
    {
        return EIrInstResult::Exception;
    }

    /* 按 ElemSize 步长寻址，支持值类型数组 */
    uint8* ElemPtr = ArrObj->FieldsData + Index * static_cast<int64_t>(ElemSize);

    /* 根据 ElemSize 决定如何读取元素 */
    switch (ElemSize)
    {
    case 1:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint8_t*>(ElemPtr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 2:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint16_t*>(ElemPtr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(ElemPtr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(ElemPtr));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    default:
        /* 引用类型或复杂值类型：存储元素地址 */
        Frame.SetRefReg(DstReg, ElemPtr);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStElem(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储数组元素 */
    int32_t ArrReg = Inst.Operands[0];
    int32_t IndexReg = Inst.Operands[1];
    int32_t SrcReg = Inst.Operands[2];

    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        return EIrInstResult::Continue;
    }

    int64_t Index = Frame.GetIntReg(IndexReg);
    /* 修复 P0-7/P0-8：从 FieldsData - 8 读取 Length，从 FieldsData - 4 读取 ElemSize */
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 8);
    int32_t ElemSize = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 4);
    if (Index < 0 || Index >= ArrLen)
    {
        return EIrInstResult::Exception;
    }

    /* 按 ElemSize 步长寻址 */
    uint8* ElemPtr = ArrObj->FieldsData + Index * static_cast<int64_t>(ElemSize);

    /* 根据 SrcReg 的类型和 ElemSize 决定如何写入元素 */
    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (ElemSize)
    {
    case 1:
        *reinterpret_cast<uint8_t*>(ElemPtr) = static_cast<uint8_t>(Frame.GetIntReg(SrcReg));
        break;
    case 2:
        *reinterpret_cast<uint16_t*>(ElemPtr) = static_cast<uint16_t>(Frame.GetIntReg(SrcReg));
        break;
    case 4:
        if (SrcType == EIrpStackType::R4)
        {
            *reinterpret_cast<float*>(ElemPtr) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        }
        else
        {
            *reinterpret_cast<int32_t*>(ElemPtr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        }
        break;
    case 8:
        if (SrcType == EIrpStackType::R8)
        {
            *reinterpret_cast<double*>(ElemPtr) = Frame.GetFloatReg(SrcReg);
        }
        else
        {
            *reinterpret_cast<int64_t*>(ElemPtr) = Frame.GetIntReg(SrcReg);
        }
        break;
    default:
        /* 引用类型或复杂值类型：复制元素数据 */
        {
            void* SrcValue = Frame.GetRefReg(SrcReg);
            if (SrcValue)
            {
                FMemory::Memcpy(ElemPtr, SrcValue, ElemSize);
            }
        }
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdLen(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 获取数组长度 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];

    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 修复 P0-7：从 FieldsData - 8 读取 Length（原实现从 FieldsData - sizeof(int32_t) 读取） */
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 8);
    Frame.SetIntReg(DstReg, static_cast<int64_t>(ArrLen));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdElemAddr(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入数组元素地址 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];
    int32_t IndexReg = Inst.Operands[2];

    UIrObject* ArrObj = reinterpret_cast<UIrObject*>(Frame.GetRefReg(ArrReg));
    if (!ArrObj || !ArrObj->FieldsData)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    int64_t Index = Frame.GetIntReg(IndexReg);
    /* 修复 P0-7/P0-8：从 FieldsData - 8 读取 Length，从 FieldsData - 4 读取 ElemSize */
    int32_t ArrLen = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 8);
    int32_t ElemSize = *reinterpret_cast<int32_t*>(ArrObj->FieldsData - 4);
    if (Index < 0 || Index >= ArrLen)
    {
        return EIrInstResult::Exception;
    }

    /* 按 ElemSize 步长寻址 */
    uint8* ElemAddr = ArrObj->FieldsData + Index * static_cast<int64_t>(ElemSize);
    Frame.SetRefReg(DstReg, ElemAddr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}

// ===== 间接访问指令处理器 =====

EIrInstResult FIrInstHandlers::HandleLdInd(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 间接载入：DstReg = *AddrReg */
    int32_t DstReg = Inst.Operands[0];
    int32_t AddrReg = Inst.Operands[1];
    int32_t Size = Inst.Operands[2];

    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    switch (Size)
    {
    case 1:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint8_t*>(Addr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 2:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<uint16_t*>(Addr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 4:
        Frame.SetIntReg(DstReg, static_cast<int64_t>(*reinterpret_cast<int32_t*>(Addr)));
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        break;
    case 8:
        Frame.SetIntReg(DstReg, *reinterpret_cast<int64_t*>(Addr));
        Frame.SetRegType(DstReg, EIrpStackType::I8);
        break;
    default:
        Frame.SetRefReg(DstReg, Addr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStInd(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 间接存储：*AddrReg = SrcReg */
    int32_t AddrReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    int32_t Size = Inst.Operands[2];

    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr)
    {
        return EIrInstResult::Continue;
    }

    EIrpStackType SrcType = Frame.GetRegType(SrcReg);
    switch (Size)
    {
    case 1:
        *reinterpret_cast<uint8_t*>(Addr) = static_cast<uint8_t>(Frame.GetIntReg(SrcReg));
        break;
    case 2:
        *reinterpret_cast<uint16_t*>(Addr) = static_cast<uint16_t>(Frame.GetIntReg(SrcReg));
        break;
    case 4:
        if (SrcType == EIrpStackType::R4)
        {
            *reinterpret_cast<float*>(Addr) = static_cast<float>(Frame.GetFloatReg(SrcReg));
        }
        else
        {
            *reinterpret_cast<int32_t*>(Addr) = static_cast<int32_t>(Frame.GetIntReg(SrcReg));
        }
        break;
    case 8:
        if (SrcType == EIrpStackType::R8)
        {
            *reinterpret_cast<double*>(Addr) = Frame.GetFloatReg(SrcReg);
        }
        else
        {
            *reinterpret_cast<int64_t*>(Addr) = Frame.GetIntReg(SrcReg);
        }
        break;
    default:
        *reinterpret_cast<void**>(Addr) = Frame.GetRefReg(SrcReg);
        break;
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleLdObj(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 载入值类型：从地址复制 Size 字节到目标寄存器 */
    int32_t DstReg = Inst.Operands[0];
    int32_t AddrReg = Inst.Operands[1];
    int32_t Size = Inst.Operands[2];

    void* Addr = Frame.GetRefReg(AddrReg);
    if (!Addr)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::ValueType);
        return EIrInstResult::Continue;
    }

    /* 为值类型分配临时存储并复制数据 */
    void* ValueCopy = FMemory::Malloc(Size);
    FMemory::Memcpy(ValueCopy, Addr, Size);
    Frame.OwnedMemoryBlocks.Add(ValueCopy);
    Frame.SetRefReg(DstReg, ValueCopy);
    Frame.SetRegType(DstReg, EIrpStackType::ValueType);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleStObj(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 存储值类型：从源寄存器复制 Size 字节到目标地址 */
    int32_t AddrReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    int32_t Size = Inst.Operands[2];

    void* Addr = Frame.GetRefReg(AddrReg);
    void* Src = Frame.GetRefReg(SrcReg);
    if (!Addr || !Src)
    {
        return EIrInstResult::Continue;
    }

    FMemory::Memcpy(Addr, Src, Size);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleCopyObj(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 复制值类型：DstReg = memcpy(SrcReg, Size) */
    int32_t DstReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[1];
    int32_t Size = Inst.Operands[2];

    void* Src = Frame.GetRefReg(SrcReg);
    if (!Src)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::ValueType);
        return EIrInstResult::Continue;
    }

    void* DstCopy = FMemory::Malloc(Size);
    FMemory::Memcpy(DstCopy, Src, Size);
    Frame.OwnedMemoryBlocks.Add(DstCopy);
    Frame.SetRefReg(DstReg, DstCopy);
    Frame.SetRegType(DstReg, EIrpStackType::ValueType);
    return EIrInstResult::Continue;
}

// ===== 异常处理指令处理器 =====

EIrInstResult FIrInstHandlers::HandleThrow(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 抛出异常：将异常对象存入寄存器 0，设置异常状态 */
    int32_t ExceptionReg = Inst.Operands[0];
    void* Exception = Frame.GetRefReg(ExceptionReg);
    Frame.SetRefReg(0, Exception);
    Frame.SetRegType(0, EIrpStackType::Obj);

    /* 更新全局异常状态 */
    if (Interpreter)
    {
        FIrExceptionState& ExState = Interpreter->GetExceptionState();
        ExState.ExceptionObject = Exception;
        ExState.ThrowIp = -1; /* 实际 ThrowIp 由 ExecuteInner 设置 */
        ExState.bIsUnwinding = true;

        /* 尝试从异常对象获取类型索引 */
        UIrObject* ExObj = reinterpret_cast<UIrObject*>(Exception);
        ExState.ExceptionTypeIndex = (ExObj && ExObj->TypeId >= 0) ? ExObj->TypeId : -1;
    }

    return EIrInstResult::Exception;
}

EIrInstResult FIrInstHandlers::HandleLeave(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget)
{
    /* 离开受保护区域：IrpLeave 必须保证 finally 块在离开 try 时被执行
     * 返回 EIrInstResult::Leave，由 ExecuteInner 检查是否跨越 try/finally 边界
     * 如果跨越，ExecuteInner 会先执行 finally 块，然后再跳转到 leave 目标 */
    int32_t LeaveTarget = Inst.Operands[0];
    OutBranchTarget = LeaveTarget;
    return EIrInstResult::Leave;
}

EIrInstResult FIrInstHandlers::HandleEndFinally(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 结束 finally 块：根据进入 finally 的原因决定后续行为
     * 1. 因异常进入 finally：返回 LeaveFinally，由 ExecuteInner 继续栈展开
     * 2. 因 leave 进入 finally：返回 LeaveFinally，由 ExecuteInner 跳转到 leave 目标
     * 3. 正常流程中的 EndFinally：继续下一条指令 */
    if (Frame.bFinallyFromException)
    {
        /* 因异常进入 finally，EndFinally 后需要继续栈展开
         * 返回 LeaveFinally 让 ExecuteInner 继续处理异常 */
        return EIrInstResult::LeaveFinally;
    }
    else if (Frame.bInFinallyBlock && Frame.LeaveTargetIp >= 0)
    {
        /* 因 leave 进入 finally，EndFinally 后跳转到 leave 目标
         * 返回 LeaveFinally 让 ExecuteInner 跳转到目标 */
        return EIrInstResult::LeaveFinally;
    }

    /* 正常流程中的 EndFinally，继续下一条指令 */
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleBeginCatch(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 开始 catch 块：将异常对象复制到目标寄存器
     * 异常对象可能来源：
     * 1. 寄存器 0（由 ExecuteInner 的异常处理设置）
     * 2. 全局异常状态（跨方法传播时）
     * 3. 栈帧的 PendingException（finally 执行后恢复时） */
    int32_t DstReg = Inst.Operands[0];

    /* 优先从寄存器 0 获取异常对象（ExecuteInner 已设置） */
    void* ExceptionObj = Frame.GetRefReg(0);

    /* 如果寄存器 0 没有，从全局异常状态获取 */
    if (!ExceptionObj && Interpreter)
    {
        const FIrExceptionState& ExState = Interpreter->GetExceptionState();
        if (ExState.ExceptionObject)
        {
            ExceptionObj = ExState.ExceptionObject;
        }
    }

    /* 如果全局状态也没有，从栈帧的 PendingException 获取 */
    if (!ExceptionObj)
    {
        ExceptionObj = Frame.PendingException;
    }

    Frame.SetRefReg(DstReg, ExceptionObj);
    Frame.SetRegType(DstReg, EIrpStackType::Obj);

    /* 清除全局异常状态（catch 已处理异常） */
    if (Interpreter)
    {
        FIrExceptionState& ExState = Interpreter->GetExceptionState();
        ExState.bIsUnwinding = false;
        ExState.ExceptionObject = nullptr;
        ExState.ExceptionTypeIndex = -1;
    }

    /* 清除栈帧的 PendingException */
    Frame.PendingException = nullptr;
    Frame.PendingExceptionTypeIndex = -1;

    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleEndCatch(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 结束 catch 块：清除异常状态，继续正常执行 */
    if (Interpreter)
    {
        FIrExceptionState& ExState = Interpreter->GetExceptionState();
        ExState.Reset();
    }
    Frame.PendingException = nullptr;
    Frame.PendingExceptionTypeIndex = -1;
    Frame.SavedExceptionObject = nullptr;
    Frame.SavedExceptionTypeIndex = -1;
    Frame.SavedThrowIp = -1;
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleRethrow(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 重新抛出当前异常（保留原始调用栈信息）
     * 与 HandleThrow 不同，rethrow 使用 SavedException 快照，
     * 保留原始的 ThrowIp 和调用栈信息 */
    int32_t ExceptionReg = Inst.Operands[0];
    void* ExceptionObj = Frame.GetRefReg(ExceptionReg);

    /* 如果寄存器中没有异常对象，尝试从保存的快照恢复 */
    if (!ExceptionObj)
    {
        ExceptionObj = Frame.SavedExceptionObject;
    }

    /* 设置异常对象到寄存器 0 */
    Frame.SetRefReg(0, ExceptionObj);
    Frame.SetRegType(0, EIrpStackType::Obj);

    /* 更新全局异常状态，保留原始 ThrowIp（rethrow 的关键特性） */
    if (Interpreter)
    {
        FIrExceptionState& ExState = Interpreter->GetExceptionState();
        ExState.ExceptionObject = ExceptionObj;
        /* 保留原始 ThrowIp（如果有的话），不覆盖 */
        if (Frame.SavedThrowIp >= 0)
        {
            ExState.ThrowIp = Frame.SavedThrowIp;
        }
        ExState.bIsUnwinding = true;

        /* 恢复原始异常类型索引 */
        if (Frame.SavedExceptionTypeIndex >= 0)
        {
            ExState.ExceptionTypeIndex = Frame.SavedExceptionTypeIndex;
        }
        else
        {
            UIrObject* ExObj = reinterpret_cast<UIrObject*>(ExceptionObj);
            ExState.ExceptionTypeIndex = (ExObj && ExObj->TypeId >= 0) ? ExObj->TypeId : -1;
        }
    }

    return EIrInstResult::Exception;
}

// ===== Unreal 特有指令处理器 =====

EIrInstResult FIrInstHandlers::HandleUeGetReflected(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 获取反射属性值 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ObjReg = Inst.Operands[1];

    UObject* UeObj = reinterpret_cast<UObject*>(Frame.GetRefReg(ObjReg));
    if (!UeObj)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 修复 P0-4：64 位指针截断问题
     *  原实现使用 int32_t PropertyRef = Inst.Operands[2] 存储 FProperty* 指针，
     *  在 64 位系统上会截断高 32 位，导致指针错误。
     *  改为优先使用 IntConstant（int64_t）存储 64 位指针，
     *  如果 IntConstant 为 0 则回退到 Operands[2]（向后兼容） */
    FProperty* Property = nullptr;
    if (Inst.IntConstant != 0)
    {
        Property = reinterpret_cast<FProperty*>(Inst.IntConstant);
    }
    else
    {
        Property = reinterpret_cast<FProperty*>(static_cast<intptr_t>(Inst.Operands[2]));
    }

    if (!Property)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 读取属性值 */
    void* ValueAddr = Property->ContainerPtrToValuePtr<void>(UeObj);
    Frame.SetRefReg(DstReg, ValueAddr);
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeSetReflected(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 设置反射属性值 */
    int32_t ObjReg = Inst.Operands[0];
    int32_t SrcReg = Inst.Operands[2];

    UObject* UeObj = reinterpret_cast<UObject*>(Frame.GetRefReg(ObjReg));
    if (!UeObj)
    {
        return EIrInstResult::Continue;
    }

    /* 修复 P0-4：64 位指针截断问题
     *  原实现使用 int32_t PropertyRef = Inst.Operands[1] 存储 FProperty* 指针，
     *  在 64 位系统上会截断高 32 位，导致指针错误。
     *  改为优先使用 IntConstant（int64_t）存储 64 位指针，
     *  如果 IntConstant 为 0 则回退到 Operands[1]（向后兼容） */
    FProperty* Property = nullptr;
    if (Inst.IntConstant != 0)
    {
        Property = reinterpret_cast<FProperty*>(Inst.IntConstant);
    }
    else
    {
        Property = reinterpret_cast<FProperty*>(static_cast<intptr_t>(Inst.Operands[1]));
    }

    if (!Property)
    {
        return EIrInstResult::Continue;
    }

    void* ValueAddr = Property->ContainerPtrToValuePtr<void>(UeObj);
    void* SrcValue = Frame.GetRefReg(SrcReg);
    if (ValueAddr && SrcValue)
    {
        Property->CopyCompleteValue(ValueAddr, SrcValue);
    }
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeBindDelegate(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* 绑定委托：将热更新方法绑定到 UE 委托
     * 格式：[DstReg:0] [DelegateObjReg:1] [MethodDefIndex:2]
     * DstReg 接收绑定后的委托对象指针
     * DelegateObjReg 指向 UE 委托实例（通过反射属性获取的地址）
     * MethodDefIndex 指定要绑定的热更新方法 */
    int32_t DstReg = Inst.Operands[0];
    int32_t DelegateObjReg = Inst.Operands[1];
    int32_t MethodDefIndex = Inst.Operands[2];

    /* 获取委托对象地址 */
    void* DelegatePtr = Frame.GetRefReg(DelegateObjReg);
    if (!DelegatePtr)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        return EIrInstResult::Continue;
    }

    /* 查找方法定义 */
    FIrMethodDef* MethodDef = nullptr;
    if (MetadataContext && MethodDefIndex >= 0 && MethodDefIndex < MetadataContext->MethodDefs.Num())
    {
        MethodDef = MetadataContext->MethodDefs[MethodDefIndex];
    }

    if (!MethodDef)
    {
        Frame.SetRefReg(DstReg, DelegatePtr);
        Frame.SetRegType(DstReg, EIrpStackType::Ref);
        return EIrInstResult::Continue;
    }

    /* 通过 UFunction 创建委托绑定
     * UE 的单播委托（如 FDelegateProperty）内部存储一个 UObject* 和一个 UFunction*
     * 绑定过程：创建一个包装 UFunction，将其设置到委托属性中
     * 由于热更新方法不是原生 UFunction，此处使用 ScriptDelegate 方式绑定 */
    FScriptDelegate* ScriptDelegate = static_cast<FScriptDelegate*>(DelegatePtr);

    /* 尝试从方法定义的声明类型获取 UClass */
    UObject* BindObj = nullptr;
    UFunction* BindFunc = nullptr;

    if (MethodDef->DeclaringType && MethodDef->DeclaringType->UeClass)
    {
        /* 如果方法关联了 UE 类型，查找对应的 UFunction */
        UClass* UeClass = MethodDef->DeclaringType->UeClass;
        BindObj = UeClass->GetDefaultObject();

        /* 按方法名查找 UFunction */
        BindFunc = UeClass->FindFunctionByName(FName(*MethodDef->Name));
    }

    if (BindObj && BindFunc)
    {
        /* 使用 ScriptDelegate 绑定 UFunction */
        ScriptDelegate->BindUFunction(BindObj, BindFunc->GetFName());
        Frame.SetRefReg(DstReg, DelegatePtr);
    }
    else
    {
        /* 无法找到对应的 UFunction，绑定失败
         * 热更新方法无法直接绑定到 UE 委托，需要通过中间包装器
         * 当前返回委托对象指针，绑定未生效 */
        Frame.SetRefReg(DstReg, DelegatePtr);
    }
    Frame.SetRegType(DstReg, EIrpStackType::Ref);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeTArrayAdd(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* TArray::Add - 向数组末尾添加元素
     * 格式：[DstReg:0] [ArrReg:1] [ValueReg:2]
     * DstReg 接收新元素的索引
     * ArrReg 指向 TArray（通过反射属性获取的地址，即 FScriptArray*）
     * ValueReg 指向要添加的值（引用类型为对象指针，值类型为数据地址）
     * 使用 FScriptArrayHelper 配合 FArrayProperty 操作数组
     * 如果没有 FArrayProperty，则直接操作 FScriptArray 并按指针大小复制元素 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];
    int32_t ValueReg = Inst.Operands[2];

    /* 获取 TArray 指针（FScriptArray 是 TArray 的基类） */
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray)
    {
        Frame.SetIntReg(DstReg, -1);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 获取要添加的值的指针 */
    void* ValuePtr = Frame.GetRefReg(ValueReg);

    /* 在数组末尾添加一个元素槽位
     * FScriptArray::Add(Count, ElementSize, Alignment)
     * 默认元素大小为指针大小（8字节），适用于对象引用类型
     * 值类型需要根据实际类型大小操作，此处使用保守的指针大小 */
    int32_t ElementSize = sizeof(void*);
    int32_t NewIndex = ScriptArray->Add(1, ElementSize, ElementSize);

    /* 获取新元素的地址并复制值 */
    if (ValuePtr)
    {
        uint8* DataPtr = static_cast<uint8*>(ScriptArray->GetData());
        void* NewElementAddr = DataPtr + static_cast<ptrdiff_t>(NewIndex) * ElementSize;
        FMemory::Memcpy(NewElementAddr, ValuePtr, ElementSize);
    }

    Frame.SetIntReg(DstReg, static_cast<int64_t>(NewIndex));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeTArrayRemove(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* TArray::Remove - 移除指定索引处的元素
     * 格式：[DstReg:0] [ArrReg:1] [IndexReg:2]
     * DstReg 接收移除的元素数量（0 或 1）
     * ArrReg 指向 TArray（FScriptArray*）
     * IndexReg 包含要移除的元素索引 */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];
    int32_t IndexReg = Inst.Operands[2];

    /* 获取 TArray 指针 */
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 获取要移除的索引 */
    int32_t RemoveIndex = static_cast<int32_t>(Frame.GetIntReg(IndexReg));
    int32_t ArrayNum = ScriptArray->Num();

    /* 边界检查 */
    if (RemoveIndex < 0 || RemoveIndex >= ArrayNum)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* 使用 FScriptArray::Remove 移除元素
     * Remove(Index, Count, ElementSize, Alignment)
     * 默认元素大小为指针大小 */
    int32_t ElementSize = sizeof(void*);
    ScriptArray->Remove(RemoveIndex, 1, ElementSize, ElementSize);

    Frame.SetIntReg(DstReg, 1);
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeTArrayNum(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* TArray::Num - 获取数组元素数量
     * 格式：[DstReg:0] [ArrReg:1]
     * DstReg 接收数组元素数量
     * ArrReg 指向 TArray（FScriptArray*） */
    int32_t DstReg = Inst.Operands[0];
    int32_t ArrReg = Inst.Operands[1];

    /* 获取 TArray 指针 */
    FScriptArray* ScriptArray = static_cast<FScriptArray*>(Frame.GetRefReg(ArrReg));
    if (!ScriptArray)
    {
        Frame.SetIntReg(DstReg, 0);
        Frame.SetRegType(DstReg, EIrpStackType::I4);
        return EIrInstResult::Continue;
    }

    /* FScriptArray::Num() 返回数组中的元素数量 */
    int32_t NumElements = ScriptArray->Num();
    Frame.SetIntReg(DstReg, static_cast<int64_t>(NumElements));
    Frame.SetRegType(DstReg, EIrpStackType::I4);
    return EIrInstResult::Continue;
}

EIrInstResult FIrInstHandlers::HandleUeSharedPtrGet(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    /* TSharedPtr::Get - 获取 TSharedPtr 内部的原始指针
     * 格式：[DstReg:0] [SharedPtrReg:1]
     * DstReg 接收原始对象指针
     * SharedPtrReg 指向 TSharedPtr 实例（通过反射属性获取的地址）
     *
     * TSharedPtr 的内存布局：
     *   - ObjectPtr (void*): 指向被管理对象的原始指针，偏移 0
     *   - SharedReference (FSharedReferencer): 引用控制器，偏移 sizeof(void*)
     * 因此 TSharedPtr 的第一个字段就是原始对象指针 */
    int32_t DstReg = Inst.Operands[0];
    int32_t SharedPtrReg = Inst.Operands[1];

    /* 获取 TSharedPtr 实例地址 */
    void* SharedPtrAddr = Frame.GetRefReg(SharedPtrReg);
    if (!SharedPtrAddr)
    {
        Frame.SetRefReg(DstReg, nullptr);
        Frame.SetRegType(DstReg, EIrpStackType::Ptr);
        return EIrInstResult::Continue;
    }

    /* TSharedPtr 的第一个字段是 ObjectPtr（被管理对象的原始指针）
     * 读取该指针作为返回值 */
    void* ObjectPtr = *reinterpret_cast<void**>(SharedPtrAddr);
    Frame.SetRefReg(DstReg, ObjectPtr);
    Frame.SetRegType(DstReg, EIrpStackType::Ptr);
    return EIrInstResult::Continue;
}
