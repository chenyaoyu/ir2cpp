#include "IrInterpreter.h"
#include "IrTypeRegistry.h"
#include "IrDeserializer.h"
#include "IrRuntimeOpcodes.h"
#include "IrRuntimeTypes.h"
#include "IrCallBridge.h"
#include "IrMemoryManager.h"
#include "UObject/UObjectGlobals.h"
#include "Engine/World.h"
#include "UObject/UnrealType.h"
#include "HAL/PlatformMath.h"

// ========================================================================
// 辅助函数：小端序读取
// ========================================================================

/** 读取 uint16（小端序） */
static uint16_t LocalReadUInt16(const uint8* Data)
{
    return static_cast<uint16_t>(Data[0])
        | (static_cast<uint16_t>(Data[1]) << 8);
}

/** 读取 int32（小端序） */
static int32_t LocalReadInt32(const uint8* Data)
{
    return static_cast<int32_t>(
        static_cast<uint32_t>(Data[0])
        | (static_cast<uint32_t>(Data[1]) << 8)
        | (static_cast<uint32_t>(Data[2]) << 16)
        | (static_cast<uint32_t>(Data[3]) << 24));
}

/** 读取 int64（小端序） */
static int64_t LocalReadInt64(const uint8* Data)
{
    return static_cast<int64_t>(
        static_cast<uint64_t>(Data[0])
        | (static_cast<uint64_t>(Data[1]) << 8)
        | (static_cast<uint64_t>(Data[2]) << 16)
        | (static_cast<uint64_t>(Data[3]) << 24)
        | (static_cast<uint64_t>(Data[4]) << 32)
        | (static_cast<uint64_t>(Data[5]) << 40)
        | (static_cast<uint64_t>(Data[6]) << 48)
        | (static_cast<uint64_t>(Data[7]) << 56));
}

/** 读取 float（小端序，存储为 double） */
static double LocalReadFloatAsDouble(const uint8* Data)
{
    uint32_t Raw = static_cast<uint32_t>(Data[0])
        | (static_cast<uint32_t>(Data[1]) << 8)
        | (static_cast<uint32_t>(Data[2]) << 16)
        | (static_cast<uint32_t>(Data[3]) << 24);
    float Result;
    FMemory::Memcpy(&Result, &Raw, sizeof(float));
    return static_cast<double>(Result);
}

/** 读取 double（小端序） */
static double LocalReadDouble(const uint8* Data)
{
    uint64_t Raw = static_cast<uint64_t>(Data[0])
        | (static_cast<uint64_t>(Data[1]) << 8)
        | (static_cast<uint64_t>(Data[2]) << 16)
        | (static_cast<uint64_t>(Data[3]) << 24)
        | (static_cast<uint64_t>(Data[4]) << 32)
        | (static_cast<uint64_t>(Data[5]) << 40)
        | (static_cast<uint64_t>(Data[6]) << 48)
        | (static_cast<uint64_t>(Data[7]) << 56);
    double Result;
    FMemory::Memcpy(&Result, &Raw, sizeof(double));
    return Result;
}

// ========================================================================
// 辅助函数：求值栈操作
// ========================================================================

/** 求值栈压栈 */
static FORCEINLINE void StackPush(FIrStackFrame& Frame, const FIrRuntimeValue& Value)
{
    Frame.EvalStack.Add(Value);
}

/** 求值栈弹栈 */
static FORCEINLINE FIrRuntimeValue StackPop(FIrStackFrame& Frame)
{
    check(Frame.EvalStack.Num() > 0);
    FIrRuntimeValue Val = Frame.EvalStack.Last();
    Frame.EvalStack.Pop(false);
    return Val;
}

/** 求值栈窥视栈顶 */
static FORCEINLINE FIrRuntimeValue StackPeek(FIrStackFrame& Frame)
{
    check(Frame.EvalStack.Num() > 0);
    return Frame.EvalStack.Last();
}

/** 判断操作码是否属于常量载入类 */
static bool IsLdcOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0100 && Code <= 0x0105;
}

/** 判断操作码是否属于算术/位运算类 */
static bool IsArithmeticOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return (Code >= 0x0200 && Code <= 0x020A)   // 算术
        || (Code >= 0x0300 && Code <= 0x0306);   // 位运算
}

/** 判断操作码是否属于比较类 */
static bool IsComparisonOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0400 && Code <= 0x0409;
}

/** 判断操作码是否属于转换类 */
static bool IsConversionOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0500 && Code <= 0x0508;
}

/** 判断操作码是否属于变量读写类 */
static bool IsVarAccessOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0600 && Code <= 0x0605;
}

/** 判断操作码是否属于对象操作类 */
static bool IsObjectOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0700 && Code <= 0x0706;
}

/** 判断操作码是否属于方法调用类 */
static bool IsCallOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0800 && Code <= 0x0806;
}

/** 判断操作码是否属于控制流类 */
static bool IsControlFlowOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0900 && Code <= 0x0905;
}

/** 判断操作码是否属于类型操作类 */
static bool IsTypeOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0A00 && Code <= 0x0A04;
}

/** 判断操作码是否属于数组操作类 */
static bool IsArrayOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0B00 && Code <= 0x0B04;
}

/** 判断操作码是否属于间接访问类 */
static bool IsIndirectOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0C00 && Code <= 0x0C04;
}

/** 判断操作码是否属于异常处理类 */
static bool IsExceptionOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0D00 && Code <= 0x0D04;
}

/** 判断操作码是否属于 Unreal 特有类 */
static bool IsUnrealOpOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code >= 0x0E00 && Code <= 0x0E06;
}

/** 判断操作码是否为一元运算（取负、取反） */
static bool IsUnaryArithmeticOpcode(EIrpOpcode Op)
{
    return Op == EIrpOpcode::IrpNeg || Op == EIrpOpcode::IrpNot;
}

// ========================================================================
// FIrInterpreter 实现
// ========================================================================

/** 构造函数 */
FIrInterpreter::FIrInterpreter()
    : TypeRegistry(nullptr)
    , IrCodeSection(nullptr)
    , Deserializer(nullptr)
    , CallBridge(nullptr)
    , MemoryManager(nullptr)
    , CurrentCallDepth(0)
{
}

/** 析构函数 */
FIrInterpreter::~FIrInterpreter()
{
    Errors.Empty();
    TypeRegistry = nullptr;
    IrCodeSection = nullptr;
    Deserializer = nullptr;
    CallBridge = nullptr;
    MemoryManager = nullptr;
}

/** 设置类型注册表引用 */
void FIrInterpreter::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

/** 设置 IR 代码段数据 */
void FIrInterpreter::SetIrCodeSection(const TArray<uint8>* InIrCodeSection)
{
    IrCodeSection = InIrCodeSection;
}

/** 设置反序列化器引用 */
void FIrInterpreter::SetDeserializer(FIrDeserializer* InDeserializer)
{
    Deserializer = InDeserializer;
}

/** 设置 AOT 桥接层引用 */
void FIrInterpreter::SetCallBridge(FIrCallBridge* InCallBridge)
{
    CallBridge = InCallBridge;
}

/** 设置内存管理器引用 */
void FIrInterpreter::SetMemoryManager(FIrMemoryManager* InMemoryManager)
{
    MemoryManager = InMemoryManager;
}

/** 执行指定方法 */
bool FIrInterpreter::Execute(int32_t MethodDefIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    /* 从类型注册表查找方法信息 */
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("Execute: 类型注册表未设置"));
        return false;
    }

    const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodDefIndex);
    if (MethodInfo == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("Execute: 未找到方法索引 %d"), MethodDefIndex));
        return false;
    }

    /* AOT 方法：委托给桥接层调用 */
    if (MethodInfo->bIsAotMethod)
    {
        return CallAotMethod(*MethodInfo, RetValue, Args, ArgCount);
    }

    /* 检查调用深度 */
    if (CurrentCallDepth >= MAX_CALL_DEPTH)
    {
        Errors.Add(FString::Printf(TEXT("Execute: 调用深度超过最大限制 %d"), MAX_CALL_DEPTH));
        return false;
    }

    /* 创建栈帧并初始化 */
    FIrStackFrame Frame;
    Frame.MethodDefIndex = MethodDefIndex;
    Frame.PC = 0;
    Frame.EvalStack.Empty();

    /* 复制参数到栈帧 */
    Frame.Params.SetNum(ArgCount);
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        Frame.Params[i] = Args[i];
    }

    /* 初始化局部变量（零值） */
    int32_t LocalCount = MethodInfo->ParamCount > 0 ? MethodInfo->ParamCount : 0;
    /* 局部变量数量从 IR 代码信息推断，默认初始化为 0 */
    Frame.Locals.SetNum(LocalCount);
    for (int32_t i = 0; i < LocalCount; ++i)
    {
        Frame.Locals[i].I4 = 0;
    }

    /* 递增调用深度 */
    ++CurrentCallDepth;

    /* 执行方法体 */
    bool bResult = ExecuteMethod(*MethodInfo, Frame);

    /* 递减调用深度 */
    --CurrentCallDepth;

    /* 拷贝返回值 */
    if (bResult && RetValue != nullptr)
    {
        *RetValue = Frame.ReturnValue;
    }

    return bResult;
}

/** 解码并执行方法体 */
bool FIrInterpreter::ExecuteMethod(const FIrRuntimeMethodInfo& MethodInfo, FIrStackFrame& Frame)
{
    /* 从反序列化器获取 IR 代码字节 */
    TArray<uint8> CodeBytes;
    if (Deserializer != nullptr && MethodInfo.IrCodeSize > 0)
    {
        if (!Deserializer->GetIrMethodBody(MethodInfo.IrCodeOffset, MethodInfo.IrCodeSize, CodeBytes))
        {
            Errors.Add(FString::Printf(TEXT("ExecuteMethod: 获取方法 %s 的 IR 代码失败"), *MethodInfo.MethodName));
            return false;
        }
    }
    else if (IrCodeSection != nullptr && MethodInfo.IrCodeSize > 0)
    {
        /* 备用：从 IR 代码段直接读取 */
        const TArray<uint8>& Section = *IrCodeSection;
        if (MethodInfo.IrCodeOffset >= 0 && MethodInfo.IrCodeOffset + MethodInfo.IrCodeSize <= Section.Num())
        {
            CodeBytes.SetNumUninitialized(MethodInfo.IrCodeSize);
            FMemory::Memcpy(CodeBytes.GetData(), Section.GetData() + MethodInfo.IrCodeOffset, MethodInfo.IrCodeSize);
        }
        else
        {
            Errors.Add(FString::Printf(TEXT("ExecuteMethod: 方法 %s 的 IR 代码偏移/大小越界"), *MethodInfo.MethodName));
            return false;
        }
    }
    else
    {
        Errors.Add(FString::Printf(TEXT("ExecuteMethod: 方法 %s 无 IR 代码且无数据源"), *MethodInfo.MethodName));
        return false;
    }

    /* 解析方法体头部（与 IrSerializer::SerializeIrMethod 输出格式一致） */
    if (CodeBytes.Num() < 22)
    {
        Errors.Add(FString::Printf(TEXT("ExecuteMethod: 方法 %s 代码体太小，无法包含头部"), *MethodInfo.MethodName));
        return false;
    }

    int32_t ReadPos = 0;
    int32_t LocalCount = LocalReadInt32(CodeBytes.GetData() + ReadPos); ReadPos += 4;
    int32_t ParamCount = LocalReadInt32(CodeBytes.GetData() + ReadPos); ReadPos += 4;
    int32_t RegCount = LocalReadInt32(CodeBytes.GetData() + ReadPos); ReadPos += 4;
    /* ReturnType: uint8 */ ReadPos += 1;
    int32_t InstrCount = LocalReadInt32(CodeBytes.GetData() + ReadPos); ReadPos += 4;
    int32_t ExHandlerCnt = LocalReadInt32(CodeBytes.GetData() + ReadPos); ReadPos += 4;

    /* 跳过 LocalTypes 数组 */
    ReadPos += LocalCount;

    /* 跳过 ParamTypes 数组 */
    ReadPos += ParamCount;

    /* 初始化栈帧的局部变量和参数 */
    if (Frame.Locals.Num() < LocalCount)
    {
        Frame.Locals.SetNum(LocalCount);
    }

    /* 指令区域从 ReadPos 开始 */
    const uint8* CodeData = CodeBytes.GetData();
    int32_t CodeSize = CodeBytes.Num();

    /* 主执行循环 */
    Frame.PC = ReadPos;

    while (Frame.PC < CodeSize)
    {
        /* 解码当前指令 */
        FIrpInstruction Inst;
        int32_t ConsumedBytes = 0;
        if (!DecodeInstruction(CodeData + Frame.PC, CodeSize - Frame.PC, Inst, ConsumedBytes))
        {
            Errors.Add(FString::Printf(TEXT("ExecuteMethod: 方法 %s 在 PC=%d 解码指令失败"), *MethodInfo.MethodName, Frame.PC));
            return false;
        }

        /* 执行指令 */
        if (!ExecuteInstruction(CodeData + Frame.PC, CodeSize - Frame.PC, Frame, ConsumedBytes))
        {
            Errors.Add(FString::Printf(TEXT("ExecuteMethod: 方法 %s 在 PC=%d 执行指令失败 (操作码=0x%04X)"),
                *MethodInfo.MethodName, Frame.PC, static_cast<uint16_t>(Inst.Opcode)));
            return false;
        }

        /* 如果 ConsumedBytes > 0 表示未跳转，前进 PC；跳转指令已直接设置 PC 且 ConsumedBytes=0 */
        if (ConsumedBytes > 0)
        {
            Frame.PC += ConsumedBytes;
        }
    }

    return true;
}

/** 执行单条指令 */
bool FIrInterpreter::ExecuteInstruction(const uint8* CodePtr, int32_t CodeSize, FIrStackFrame& Frame, int32_t& OutConsumedBytes)
{
    /* 解码指令 */
    FIrpInstruction Inst;
    if (!DecodeInstruction(CodePtr, CodeSize, Inst, OutConsumedBytes))
    {
        Errors.Add(TEXT("ExecuteInstruction: 解码指令失败"));
        return false;
    }

    /* 根据操作码类别分发到对应处理器 */
    if (IsLdcOpcode(Inst.Opcode))
    {
        ExecuteLdc(Inst, Frame);
    }
    else if (IsArithmeticOpcode(Inst.Opcode))
    {
        ExecuteArithmetic(Inst, Frame);
    }
    else if (IsComparisonOpcode(Inst.Opcode))
    {
        ExecuteComparison(Inst, Frame);
    }
    else if (IsConversionOpcode(Inst.Opcode))
    {
        ExecuteConversion(Inst, Frame);
    }
    else if (IsVarAccessOpcode(Inst.Opcode))
    {
        ExecuteVarAccess(Inst, Frame);
    }
    else if (IsObjectOpOpcode(Inst.Opcode))
    {
        ExecuteObjectOp(Inst, Frame);
    }
    else if (IsCallOpcode(Inst.Opcode))
    {
        if (!ExecuteCall(Inst, Frame))
        {
            return false;
        }
    }
    else if (IsControlFlowOpcode(Inst.Opcode))
    {
        bool bJumped = false;
        if (!ExecuteControlFlow(Inst, Frame, bJumped))
        {
            return false;
        }
        /* 跳转指令已经修改了 PC，需要调整 ConsumedBytes */
        if (bJumped)
        {
            OutConsumedBytes = 0; // PC 已被跳转指令直接设置
        }
    }
    else if (IsTypeOpOpcode(Inst.Opcode))
    {
        ExecuteTypeOp(Inst, Frame);
    }
    else if (IsArrayOpOpcode(Inst.Opcode))
    {
        ExecuteArrayOp(Inst, Frame);
    }
    else if (IsIndirectOpOpcode(Inst.Opcode))
    {
        ExecuteIndirectOp(Inst, Frame);
    }
    else if (IsExceptionOpOpcode(Inst.Opcode))
    {
        if (!ExecuteExceptionOp(Inst, Frame))
        {
            return false;
        }
        /* IrpLeave 会修改 PC，需要设置 ConsumedBytes=0 以避免 PC 被再次前进 */
        if (Inst.Opcode == EIrpOpcode::IrpLeave)
        {
            OutConsumedBytes = 0;
        }
    }
    else if (IsUnrealOpOpcode(Inst.Opcode))
    {
        ExecuteUnrealOp(Inst, Frame);
    }
    else
    {
        Errors.Add(FString::Printf(TEXT("ExecuteInstruction: 未知操作码 0x%04X"), static_cast<uint16_t>(Inst.Opcode)));
        return false;
    }

    return true;
}

/** 解码 IR 指令（从字节流中解码一条指令） */
bool FIrInterpreter::DecodeInstruction(const uint8* Data, int32_t DataSize, FIrpInstruction& OutInst, int32_t& OutConsumedBytes) const
{
    /* 最小需要 4 字节：opcode(2) + resultType(1) + operandCount(1) */
    if (DataSize < 4)
    {
        return false;
    }

    int32_t Offset = 0;

    /* 读取操作码（uint16，小端序） */
    OutInst.Opcode = static_cast<EIrpOpcode>(LocalReadUInt16(Data + Offset));
    Offset += 2;

    /* 读取结果类型（uint8） */
    OutInst.ResultType = static_cast<EIrpStackType>(Data[Offset]);
    Offset += 1;

    /* 读取操作数数量（uint8） */
    OutInst.OperandCount = Data[Offset];
    Offset += 1;

    /* 读取操作数（int32 * OperandCount） */
    if (OutInst.OperandCount > 4)
    {
        return false; // 操作数数量超过上限
    }

    for (uint8_t i = 0; i < OutInst.OperandCount; ++i)
    {
        if (Offset + 4 > DataSize)
        {
            return false;
        }
        OutInst.Operands[i] = LocalReadInt32(Data + Offset);
        Offset += 4;
    }

    /* 对于常量载入指令，读取常量值 */
    OutInst.IntConstant = 0;
    OutInst.FloatConstant = 0.0;

    switch (OutInst.Opcode)
    {
    case EIrpOpcode::IrpLdcI4:
        /* 载入 32 位整数常量，存储为 int64 */
        if (Offset + 8 > DataSize)
        {
            return false;
        }
        OutInst.IntConstant = LocalReadInt64(Data + Offset);
        Offset += 8;
        break;

    case EIrpOpcode::IrpLdcI8:
        /* 载入 64 位整数常量 */
        if (Offset + 8 > DataSize)
        {
            return false;
        }
        OutInst.IntConstant = LocalReadInt64(Data + Offset);
        Offset += 8;
        break;

    case EIrpOpcode::IrpLdcR4:
        /* 载入 32 位浮点常量，存储为 double */
        if (Offset + 8 > DataSize)
        {
            return false;
        }
        OutInst.FloatConstant = LocalReadFloatAsDouble(Data + Offset);
        Offset += 8;
        break;

    case EIrpOpcode::IrpLdcR8:
        /* 载入 64 位浮点常量 */
        if (Offset + 8 > DataSize)
        {
            return false;
        }
        OutInst.FloatConstant = LocalReadDouble(Data + Offset);
        Offset += 8;
        break;

    default:
        break;
    }

    OutConsumedBytes = Offset;
    return true;
}

/** 执行常量载入指令 */
void FIrInterpreter::ExecuteLdc(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpLdcI4:
        /* 载入 32 位整数常量 */
        Val.I4 = static_cast<int32_t>(Inst.IntConstant);
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdcI8:
        /* 载入 64 位整数常量 */
        Val.I8 = Inst.IntConstant;
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdcR4:
        /* 载入 32 位浮点常量 */
        Val.R4 = static_cast<float>(Inst.FloatConstant);
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdcR8:
        /* 载入 64 位浮点常量 */
        Val.R8 = Inst.FloatConstant;
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdNull:
        /* 载入 null 引用 */
        Val.Ptr = nullptr;
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdStr:
        /* 载入字符串常量（索引到字符串表），当前以索引值压栈 */
        Val.I4 = Inst.Operands[0];
        StackPush(Frame, Val);
        break;

    default:
        break;
    }
}

/** 执行算术指令 */
void FIrInterpreter::ExecuteArithmetic(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Result;

    /* 一元运算：取负、取反 */
    if (IsUnaryArithmeticOpcode(Inst.Opcode))
    {
        FIrRuntimeValue Val = StackPop(Frame);

        switch (Inst.Opcode)
        {
        case EIrpOpcode::IrpNeg:
            /* 取负 */
            switch (Inst.ResultType)
            {
            case EIrpStackType::I4: Result.I4 = -Val.I4; break;
            case EIrpStackType::I8: Result.I8 = -Val.I8; break;
            case EIrpStackType::R4: Result.R4 = -Val.R4; break;
            case EIrpStackType::R8: Result.R8 = -Val.R8; break;
            default: Result.I4 = -Val.I4; break;
            }
            break;

        case EIrpOpcode::IrpNot:
            /* 按位取反 */
            switch (Inst.ResultType)
            {
            case EIrpStackType::I4: Result.I4 = ~Val.I4; break;
            case EIrpStackType::I8: Result.I8 = ~Val.I8; break;
            default: Result.I4 = ~Val.I4; break;
            }
            break;

        default:
            break;
        }

        StackPush(Frame, Result);
        return;
    }

    /* 二元运算：弹出两个操作数 */
    FIrRuntimeValue Right = StackPop(Frame);
    FIrRuntimeValue Left = StackPop(Frame);

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpAdd:
        /* 加法 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 + Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 + Right.I8; break;
        case EIrpStackType::R4: Result.R4 = Left.R4 + Right.R4; break;
        case EIrpStackType::R8: Result.R8 = Left.R8 + Right.R8; break;
        default: Result.I4 = Left.I4 + Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpSub:
        /* 减法 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 - Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 - Right.I8; break;
        case EIrpStackType::R4: Result.R4 = Left.R4 - Right.R4; break;
        case EIrpStackType::R8: Result.R8 = Left.R8 - Right.R8; break;
        default: Result.I4 = Left.I4 - Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpMul:
        /* 乘法 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 * Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 * Right.I8; break;
        case EIrpStackType::R4: Result.R4 = Left.R4 * Right.R4; break;
        case EIrpStackType::R8: Result.R8 = Left.R8 * Right.R8; break;
        default: Result.I4 = Left.I4 * Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpDiv:
        /* 除法（有符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = Left.I4 / Right.I4; }
            break;
        case EIrpStackType::I8:
            if (Right.I8 == 0) { Result.I8 = 0; }
            else { Result.I8 = Left.I8 / Right.I8; }
            break;
        case EIrpStackType::R4: Result.R4 = Left.R4 / Right.R4; break;
        case EIrpStackType::R8: Result.R8 = Left.R8 / Right.R8; break;
        default:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = Left.I4 / Right.I4; }
            break;
        }
        break;

    case EIrpOpcode::IrpDivUn:
        /* 除法（无符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) / static_cast<uint32_t>(Right.I4)); }
            break;
        case EIrpStackType::I8:
            if (Right.I8 == 0) { Result.I8 = 0; }
            else { Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(Left.I8) / static_cast<uint64_t>(Right.I8)); }
            break;
        default:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) / static_cast<uint32_t>(Right.I4)); }
            break;
        }
        break;

    case EIrpOpcode::IrpRem:
        /* 取余（有符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = Left.I4 % Right.I4; }
            break;
        case EIrpStackType::I8:
            if (Right.I8 == 0) { Result.I8 = 0; }
            else { Result.I8 = Left.I8 % Right.I8; }
            break;
        case EIrpStackType::R4: Result.R4 = FMath::Fmod(Left.R4, Right.R4); break;
        case EIrpStackType::R8: Result.R8 = FMath::Fmod(Left.R8, Right.R8); break;
        default:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = Left.I4 % Right.I4; }
            break;
        }
        break;

    case EIrpOpcode::IrpRemUn:
        /* 取余（无符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) % static_cast<uint32_t>(Right.I4)); }
            break;
        case EIrpStackType::I8:
            if (Right.I8 == 0) { Result.I8 = 0; }
            else { Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(Left.I8) % static_cast<uint64_t>(Right.I8)); }
            break;
        default:
            if (Right.I4 == 0) { Result.I4 = 0; }
            else { Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) % static_cast<uint32_t>(Right.I4)); }
            break;
        }
        break;

    case EIrpOpcode::IrpAddOvf:
        /* 加法（溢出检查），当前简化实现，不检查溢出 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 + Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 + Right.I8; break;
        default: Result.I4 = Left.I4 + Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpSubOvf:
        /* 减法（溢出检查），当前简化实现，不检查溢出 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 - Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 - Right.I8; break;
        default: Result.I4 = Left.I4 - Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpMulOvf:
        /* 乘法（溢出检查），当前简化实现，不检查溢出 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 * Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 * Right.I8; break;
        default: Result.I4 = Left.I4 * Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpAnd:
        /* 按位与 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 & Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 & Right.I8; break;
        default: Result.I4 = Left.I4 & Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpOr:
        /* 按位或 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 | Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 | Right.I8; break;
        default: Result.I4 = Left.I4 | Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpXor:
        /* 按位异或 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 ^ Right.I4; break;
        case EIrpStackType::I8: Result.I8 = Left.I8 ^ Right.I8; break;
        default: Result.I4 = Left.I4 ^ Right.I4; break;
        }
        break;

    case EIrpOpcode::IrpShl:
        /* 左移 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 << (Right.I4 & 31); break;
        case EIrpStackType::I8: Result.I8 = Left.I8 << (Right.I4 & 63); break;
        default: Result.I4 = Left.I4 << (Right.I4 & 31); break;
        }
        break;

    case EIrpOpcode::IrpShr:
        /* 右移（有符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Left.I4 >> (Right.I4 & 31); break;
        case EIrpStackType::I8: Result.I8 = Left.I8 >> (Right.I4 & 63); break;
        default: Result.I4 = Left.I4 >> (Right.I4 & 31); break;
        }
        break;

    case EIrpOpcode::IrpShrUn:
        /* 右移（无符号） */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) >> (Right.I4 & 31)); break;
        case EIrpStackType::I8: Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(Left.I8) >> (Right.I4 & 63)); break;
        default: Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Left.I4) >> (Right.I4 & 31)); break;
        }
        break;

    default:
        Result.I4 = 0;
        break;
    }

    StackPush(Frame, Result);
}

/** 执行比较指令 */
void FIrInterpreter::ExecuteComparison(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Right = StackPop(Frame);
    FIrRuntimeValue Left = StackPop(Frame);
    FIrRuntimeValue Result;
    Result.I4 = 0;

    bool bResult = false;

    switch (Inst.ResultType)
    {
    case EIrpStackType::I4:
    case EIrpStackType::Ptr:
    case EIrpStackType::Ref:
    case EIrpStackType::Obj:
    {
        int32_t L = Left.I4;
        int32_t R = Right.I4;
        switch (Inst.Opcode)
        {
        case EIrpOpcode::IrpEq:    bResult = (L == R); break;
        case EIrpOpcode::IrpNe:    bResult = (L != R); break;
        case EIrpOpcode::IrpGt:    bResult = (L > R);  break;
        case EIrpOpcode::IrpGtUn:  bResult = (static_cast<uint32_t>(L) > static_cast<uint32_t>(R)); break;
        case EIrpOpcode::IrpGe:    bResult = (L >= R); break;
        case EIrpOpcode::IrpGeUn:  bResult = (static_cast<uint32_t>(L) >= static_cast<uint32_t>(R)); break;
        case EIrpOpcode::IrpLt:    bResult = (L < R);  break;
        case EIrpOpcode::IrpLtUn:  bResult = (static_cast<uint32_t>(L) < static_cast<uint32_t>(R)); break;
        case EIrpOpcode::IrpLe:    bResult = (L <= R); break;
        case EIrpOpcode::IrpLeUn:  bResult = (static_cast<uint32_t>(L) <= static_cast<uint32_t>(R)); break;
        default: break;
        }
        break;
    }

    case EIrpStackType::I8:
    {
        int64_t L = Left.I8;
        int64_t R = Right.I8;
        switch (Inst.Opcode)
        {
        case EIrpOpcode::IrpEq:    bResult = (L == R); break;
        case EIrpOpcode::IrpNe:    bResult = (L != R); break;
        case EIrpOpcode::IrpGt:    bResult = (L > R);  break;
        case EIrpOpcode::IrpGtUn:  bResult = (static_cast<uint64_t>(L) > static_cast<uint64_t>(R)); break;
        case EIrpOpcode::IrpGe:    bResult = (L >= R); break;
        case EIrpOpcode::IrpGeUn:  bResult = (static_cast<uint64_t>(L) >= static_cast<uint64_t>(R)); break;
        case EIrpOpcode::IrpLt:    bResult = (L < R);  break;
        case EIrpOpcode::IrpLtUn:  bResult = (static_cast<uint64_t>(L) < static_cast<uint64_t>(R)); break;
        case EIrpOpcode::IrpLe:    bResult = (L <= R); break;
        case EIrpOpcode::IrpLeUn:  bResult = (static_cast<uint64_t>(L) <= static_cast<uint64_t>(R)); break;
        default: break;
        }
        break;
    }

    case EIrpStackType::R4:
    {
        float L = Left.R4;
        float R = Right.R4;
        switch (Inst.Opcode)
        {
        case EIrpOpcode::IrpEq:    bResult = (L == R); break;
        case EIrpOpcode::IrpNe:    bResult = (L != R); break;
        case EIrpOpcode::IrpGt:    bResult = (L > R);  break;
        case EIrpOpcode::IrpGtUn:  bResult = (L > R);  break; // 浮点无符号比较等同有符号
        case EIrpOpcode::IrpGe:    bResult = (L >= R); break;
        case EIrpOpcode::IrpGeUn:  bResult = (L >= R); break;
        case EIrpOpcode::IrpLt:    bResult = (L < R);  break;
        case EIrpOpcode::IrpLtUn:  bResult = (L < R);  break;
        case EIrpOpcode::IrpLe:    bResult = (L <= R); break;
        case EIrpOpcode::IrpLeUn:  bResult = (L <= R); break;
        default: break;
        }
        break;
    }

    case EIrpStackType::R8:
    {
        double L = Left.R8;
        double R = Right.R8;
        switch (Inst.Opcode)
        {
        case EIrpOpcode::IrpEq:    bResult = (L == R); break;
        case EIrpOpcode::IrpNe:    bResult = (L != R); break;
        case EIrpOpcode::IrpGt:    bResult = (L > R);  break;
        case EIrpOpcode::IrpGtUn:  bResult = (L > R);  break;
        case EIrpOpcode::IrpGe:    bResult = (L >= R); break;
        case EIrpOpcode::IrpGeUn:  bResult = (L >= R); break;
        case EIrpOpcode::IrpLt:    bResult = (L < R);  break;
        case EIrpOpcode::IrpLtUn:  bResult = (L < R);  break;
        case EIrpOpcode::IrpLe:    bResult = (L <= R); break;
        case EIrpOpcode::IrpLeUn:  bResult = (L <= R); break;
        default: break;
        }
        break;
    }

    default:
        break;
    }

    Result.I4 = bResult ? 1 : 0;
    StackPush(Frame, Result);
}

/** 执行转换指令 */
void FIrInterpreter::ExecuteConversion(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val = StackPop(Frame);
    FIrRuntimeValue Result;
    Result.I4 = 0;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpConvI4:
        /* 转换为 I4 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I4 = Val.I4; break;
        case EIrpStackType::I8: Result.I4 = static_cast<int32_t>(Val.I8); break;
        case EIrpStackType::R4: Result.I4 = static_cast<int32_t>(Val.R4); break;
        case EIrpStackType::R8: Result.I4 = static_cast<int32_t>(Val.R8); break;
        case EIrpStackType::Ptr: Result.I4 = static_cast<int32_t>(reinterpret_cast<intptr_t>(Val.Ptr)); break;
        default: Result.I4 = Val.I4; break;
        }
        break;

    case EIrpOpcode::IrpConvI8:
        /* 转换为 I8 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I8 = static_cast<int64_t>(Val.I4); break;
        case EIrpStackType::I8: Result.I8 = Val.I8; break;
        case EIrpStackType::R4: Result.I8 = static_cast<int64_t>(Val.R4); break;
        case EIrpStackType::R8: Result.I8 = static_cast<int64_t>(Val.R8); break;
        case EIrpStackType::Ptr: Result.I8 = reinterpret_cast<intptr_t>(Val.Ptr); break;
        default: Result.I8 = static_cast<int64_t>(Val.I4); break;
        }
        break;

    case EIrpOpcode::IrpConvR4:
        /* 转换为 R4 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.R4 = static_cast<float>(Val.I4); break;
        case EIrpStackType::I8: Result.R4 = static_cast<float>(Val.I8); break;
        case EIrpStackType::R4: Result.R4 = Val.R4; break;
        case EIrpStackType::R8: Result.R4 = static_cast<float>(Val.R8); break;
        default: Result.R4 = static_cast<float>(Val.I4); break;
        }
        break;

    case EIrpOpcode::IrpConvR8:
        /* 转换为 R8 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.R8 = static_cast<double>(Val.I4); break;
        case EIrpStackType::I8: Result.R8 = static_cast<double>(Val.I8); break;
        case EIrpStackType::R4: Result.R8 = static_cast<double>(Val.R4); break;
        case EIrpStackType::R8: Result.R8 = Val.R8; break;
        default: Result.R8 = static_cast<double>(Val.I4); break;
        }
        break;

    case EIrpOpcode::IrpConvPtr:
        /* 转换为 Ptr */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.Ptr = reinterpret_cast<void*>(static_cast<intptr_t>(Val.I4)); break;
        case EIrpStackType::I8: Result.Ptr = reinterpret_cast<void*>(Val.I8); break;
        case EIrpStackType::Ptr: Result.Ptr = Val.Ptr; break;
        default: Result.Ptr = reinterpret_cast<void*>(static_cast<intptr_t>(Val.I4)); break;
        }
        break;

    case EIrpOpcode::IrpConvOvfI4:
        /* 转换 I4（溢出检查），当前简化实现 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I8: Result.I4 = static_cast<int32_t>(Val.I8); break;
        case EIrpStackType::R4: Result.I4 = static_cast<int32_t>(Val.R4); break;
        case EIrpStackType::R8: Result.I4 = static_cast<int32_t>(Val.R8); break;
        default: Result.I4 = Val.I4; break;
        }
        break;

    case EIrpOpcode::IrpConvOvfI8:
        /* 转换 I8（溢出检查），当前简化实现 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I8 = static_cast<int64_t>(Val.I4); break;
        case EIrpStackType::R4: Result.I8 = static_cast<int64_t>(Val.R4); break;
        case EIrpStackType::R8: Result.I8 = static_cast<int64_t>(Val.R8); break;
        default: Result.I8 = Val.I8; break;
        }
        break;

    case EIrpOpcode::IrpConvOvfU4:
        /* 转换 U4（溢出检查），当前简化实现，以 I4 存储 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I8: Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(Val.I8)); break;
        case EIrpStackType::R4: Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int64_t>(Val.R4))); break;
        case EIrpStackType::R8: Result.I4 = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int64_t>(Val.R8))); break;
        default: Result.I4 = Val.I4; break;
        }
        break;

    case EIrpOpcode::IrpConvOvfU8:
        /* 转换 U8（溢出检查），当前简化实现，以 I8 存储 */
        switch (Inst.ResultType)
        {
        case EIrpStackType::I4: Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(Val.I4)); break;
        case EIrpStackType::R4: Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(static_cast<int64_t>(Val.R4))); break;
        case EIrpStackType::R8: Result.I8 = static_cast<int64_t>(static_cast<uint64_t>(static_cast<int64_t>(Val.R8))); break;
        default: Result.I8 = Val.I8; break;
        }
        break;

    default:
        Result = Val;
        break;
    }

    StackPush(Frame, Result);
}

/** 执行变量读写指令 */
void FIrInterpreter::ExecuteVarAccess(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;
    int32_t Index = Inst.Operands[0];

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpLdLoc:
        /* 载入局部变量 */
        if (Index >= 0 && Index < Frame.Locals.Num())
        {
            StackPush(Frame, Frame.Locals[Index]);
        }
        else
        {
            Val.I4 = 0;
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStLoc:
        /* 存储局部变量 */
        Val = StackPop(Frame);
        if (Index >= 0 && Index < Frame.Locals.Num())
        {
            Frame.Locals[Index] = Val;
        }
        else if (Index >= Frame.Locals.Num())
        {
            /* 动态扩展局部变量数组 */
            Frame.Locals.SetNum(Index + 1);
            Frame.Locals[Index] = Val;
        }
        break;

    case EIrpOpcode::IrpLdArg:
        /* 载入参数 */
        if (Index >= 0 && Index < Frame.Params.Num())
        {
            StackPush(Frame, Frame.Params[Index]);
        }
        else
        {
            Val.I4 = 0;
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStArg:
        /* 存储参数 */
        Val = StackPop(Frame);
        if (Index >= 0 && Index < Frame.Params.Num())
        {
            Frame.Params[Index] = Val;
        }
        break;

    case EIrpOpcode::IrpLdStaticField:
        /* 载入静态字段 */
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
            if (FieldInfo != nullptr && FieldInfo->bIsStatic)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(FieldInfo->DeclaringTypeIndex);
                if (TypeInfo != nullptr && FieldInfo->StaticFieldIndex >= 0 && FieldInfo->StaticFieldIndex < TypeInfo->StaticFields.Num())
                {
                    StackPush(Frame, TypeInfo->StaticFields[FieldInfo->StaticFieldIndex]);
                    break;
                }
            }
        }
        /* 静态字段未找到或未初始化，压入零值 */
        Val.I4 = 0;
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpStStaticField:
        /* 存储静态字段 */
        Val = StackPop(Frame);
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
            if (FieldInfo != nullptr && FieldInfo->bIsStatic)
            {
                FIrRuntimeTypeInfo* TypeInfo = const_cast<FIrRuntimeTypeInfo*>(TypeRegistry->GetTypeInfo(FieldInfo->DeclaringTypeIndex));
                if (TypeInfo != nullptr)
                {
                    if (FieldInfo->StaticFieldIndex >= 0 && FieldInfo->StaticFieldIndex < TypeInfo->StaticFields.Num())
                    {
                        TypeInfo->StaticFields[FieldInfo->StaticFieldIndex] = Val;
                    }
                    else if (FieldInfo->StaticFieldIndex >= TypeInfo->StaticFields.Num())
                    {
                        TypeInfo->StaticFields.SetNum(FieldInfo->StaticFieldIndex + 1);
                        TypeInfo->StaticFields[FieldInfo->StaticFieldIndex] = Val;
                    }
                }
            }
        }
        break;

    default:
        break;
    }
}

/** 执行对象操作指令 */
void FIrInterpreter::ExecuteObjectOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;
    int32_t Index = Inst.Operands[0];

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpNewObj:
        /* 创建对象 */
        Val = CreateObject(Index);
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpLdFld:
        /* 载入实例字段 */
        {
            FIrRuntimeValue ObjVal = StackPop(Frame);
            if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
            {
                const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
                if (FieldInfo != nullptr)
                {
                    /* 获取对象数据区起始地址（跳过对象头） */
                    uint8* DataPtr = nullptr;
                    if (MemoryManager != nullptr)
                    {
                        DataPtr = MemoryManager->GetObjectData(ObjVal.Obj);
                    }
                    else
                    {
                        /* 无内存管理器时，手动跳过对象头 */
                        DataPtr = reinterpret_cast<uint8*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader);
                    }

                    if (DataPtr != nullptr && FieldInfo->Offset >= 0)
                    {
                        FIrRuntimeValue FieldVal;
                        FMemory::Memcpy(&FieldVal, DataPtr + FieldInfo->Offset, sizeof(FIrRuntimeValue));
                        StackPush(Frame, FieldVal);
                        break;
                    }
                }
            }
            /* 字段载入失败，压入零值 */
            Val.I4 = 0;
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStFld:
        /* 存储实例字段 */
        {
            FIrRuntimeValue FieldVal = StackPop(Frame);
            FIrRuntimeValue ObjVal = StackPop(Frame);
            if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
            {
                const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
                if (FieldInfo != nullptr)
                {
                    uint8* DataPtr = nullptr;
                    if (MemoryManager != nullptr)
                    {
                        DataPtr = MemoryManager->GetObjectData(ObjVal.Obj);
                    }
                    else
                    {
                        DataPtr = reinterpret_cast<uint8*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader);
                    }

                    if (DataPtr != nullptr && FieldInfo->Offset >= 0)
                    {
                        FMemory::Memcpy(DataPtr + FieldInfo->Offset, &FieldVal, sizeof(FIrRuntimeValue));
                    }
                }
            }
        }
        break;

    case EIrpOpcode::IrpLdSFld:
        /* 载入静态字段（同 IrpLdStaticField，保留兼容） */
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
            if (FieldInfo != nullptr && FieldInfo->bIsStatic)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(FieldInfo->DeclaringTypeIndex);
                if (TypeInfo != nullptr && FieldInfo->StaticFieldIndex >= 0 && FieldInfo->StaticFieldIndex < TypeInfo->StaticFields.Num())
                {
                    StackPush(Frame, TypeInfo->StaticFields[FieldInfo->StaticFieldIndex]);
                    break;
                }
            }
        }
        Val.I4 = 0;
        StackPush(Frame, Val);
        break;

    case EIrpOpcode::IrpStSFld:
        /* 存储静态字段（同 IrpStStaticField，保留兼容） */
        Val = StackPop(Frame);
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
            if (FieldInfo != nullptr && FieldInfo->bIsStatic)
            {
                FIrRuntimeTypeInfo* TypeInfo = const_cast<FIrRuntimeTypeInfo*>(TypeRegistry->GetTypeInfo(FieldInfo->DeclaringTypeIndex));
                if (TypeInfo != nullptr)
                {
                    if (FieldInfo->StaticFieldIndex >= 0 && FieldInfo->StaticFieldIndex < TypeInfo->StaticFields.Num())
                    {
                        TypeInfo->StaticFields[FieldInfo->StaticFieldIndex] = Val;
                    }
                    else if (FieldInfo->StaticFieldIndex >= TypeInfo->StaticFields.Num())
                    {
                        TypeInfo->StaticFields.SetNum(FieldInfo->StaticFieldIndex + 1);
                        TypeInfo->StaticFields[FieldInfo->StaticFieldIndex] = Val;
                    }
                }
            }
        }
        break;

    case EIrpOpcode::IrpLdFlda:
        /* 载入字段地址 */
        {
            FIrRuntimeValue ObjVal = StackPop(Frame);
            Val.Ptr = nullptr;
            if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
            {
                const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(Index);
                if (FieldInfo != nullptr)
                {
                    uint8* DataPtr = nullptr;
                    if (MemoryManager != nullptr)
                    {
                        DataPtr = MemoryManager->GetObjectData(ObjVal.Obj);
                    }
                    else
                    {
                        DataPtr = reinterpret_cast<uint8*>(ObjVal.Obj) + sizeof(FIrRuntimeObjectHeader);
                    }

                    if (DataPtr != nullptr && FieldInfo->Offset >= 0)
                    {
                        Val.Ptr = DataPtr + FieldInfo->Offset;
                    }
                }
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpInitObj:
        /* 初始化对象（零填充） */
        {
            FIrRuntimeValue ObjVal = StackPop(Frame);
            if (ObjVal.Ptr != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(Index);
                if (TypeInfo != nullptr && TypeInfo->InstanceSize > 0)
                {
                    FMemory::Memzero(ObjVal.Ptr, TypeInfo->InstanceSize);
                }
            }
        }
        break;

    default:
        break;
    }
}

/** 执行方法调用指令 */
bool FIrInterpreter::ExecuteCall(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpCall:
        /* 直接调用 */
        {
            int32_t MethodIndex = Inst.Operands[0];
            if (TypeRegistry == nullptr)
            {
                Errors.Add(TEXT("ExecuteCall(IrpCall): 类型注册表未设置"));
                return false;
            }

            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
            if (MethodInfo == nullptr)
            {
                Errors.Add(FString::Printf(TEXT("ExecuteCall(IrpCall): 未找到方法索引 %d"), MethodIndex));
                return false;
            }

            /* 从求值栈弹出参数 */
            int32_t ArgCount = MethodInfo->ParamCount;
            /* 非静态方法需要 this 指针 */
            if (!MethodInfo->bIsStatic)
            {
                ArgCount += 1;
            }

            TArray<FIrRuntimeValue> CallArgs;
            CallArgs.SetNum(ArgCount);
            /* 从栈顶依次弹出参数（逆序弹出，正序存储） */
            for (int32_t i = ArgCount - 1; i >= 0; --i)
            {
                CallArgs[i] = StackPop(Frame);
            }

            FIrRuntimeValue RetVal;
            bool bSuccess = Execute(MethodIndex, &RetVal, CallArgs.GetData(), ArgCount);
            if (!bSuccess)
            {
                return false;
            }

            /* 如果方法有返回值，压入栈 */
            if (MethodInfo->ReturnTypeKind != static_cast<uint8_t>(EIrpStackType::ValueType))
            {
                StackPush(Frame, RetVal);
            }
        }
        break;

    case EIrpOpcode::IrpCallVirt:
        /* 虚函数调用 */
        {
            int32_t MethodIndex = Inst.Operands[0];
            if (TypeRegistry == nullptr)
            {
                Errors.Add(TEXT("ExecuteCall(IrpCallVirt): 类型注册表未设置"));
                return false;
            }

            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
            if (MethodInfo == nullptr)
            {
                Errors.Add(FString::Printf(TEXT("ExecuteCall(IrpCallVirt): 未找到方法索引 %d"), MethodIndex));
                return false;
            }

            /* 从求值栈弹出参数 */
            int32_t ArgCount = MethodInfo->ParamCount + 1; // +1 for this
            TArray<FIrRuntimeValue> CallArgs;
            CallArgs.SetNum(ArgCount);
            for (int32_t i = ArgCount - 1; i >= 0; --i)
            {
                CallArgs[i] = StackPop(Frame);
            }

            /* 解析虚调用：根据 this 对象的实际类型和虚表槽位查找实际方法 */
            int32_t ActualMethodIndex = MethodIndex;
            if (MethodInfo->bIsVirtual && MethodInfo->Slot >= 0 && CallArgs[0].Obj != nullptr)
            {
                /* 获取对象的类型索引 */
                int32_t ObjTypeIndex = INDEX_NONE;
                if (MemoryManager != nullptr)
                {
                    ObjTypeIndex = MemoryManager->GetObjectTypeIndex(CallArgs[0].Obj);
                }
                else
                {
                    /* 无内存管理器时，从对象头读取 */
                    FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(CallArgs[0].Obj);
                    ObjTypeIndex = Header->TypeDefIndex;
                }

                if (ObjTypeIndex != INDEX_NONE)
                {
                    int32_t ResolvedIndex = TypeRegistry->ResolveVirtualCall(ObjTypeIndex, MethodInfo->Slot);
                    if (ResolvedIndex != INDEX_NONE)
                    {
                        ActualMethodIndex = ResolvedIndex;
                    }
                }
            }

            FIrRuntimeValue RetVal;
            bool bSuccess = Execute(ActualMethodIndex, &RetVal, CallArgs.GetData(), ArgCount);
            if (!bSuccess)
            {
                return false;
            }

            if (MethodInfo->ReturnTypeKind != static_cast<uint8_t>(EIrpStackType::ValueType))
            {
                StackPush(Frame, RetVal);
            }
        }
        break;

    case EIrpOpcode::IrpNewObjCtor:
        /* 调用构造函数（创建对象并调用 ctor） */
        {
            int32_t MethodIndex = Inst.Operands[0];
            if (TypeRegistry == nullptr)
            {
                Errors.Add(TEXT("ExecuteCall(IrpNewObjCtor): 类型注册表未设置"));
                return false;
            }

            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
            if (MethodInfo == nullptr)
            {
                Errors.Add(FString::Printf(TEXT("ExecuteCall(IrpNewObjCtor): 未找到方法索引 %d"), MethodIndex));
                return false;
            }

            /* 从求值栈弹出 ctor 参数（不含 this） */
            int32_t CtorArgCount = MethodInfo->ParamCount;
            TArray<FIrRuntimeValue> CtorArgs;
            CtorArgs.SetNum(CtorArgCount);
            for (int32_t i = CtorArgCount - 1; i >= 0; --i)
            {
                CtorArgs[i] = StackPop(Frame);
            }

            /* 创建新对象 */
            FIrRuntimeValue ObjVal = CreateObject(MethodInfo->DeclaringTypeIndex);

            /* 构造完整参数列表：this + ctor 参数 */
            int32_t TotalArgCount = CtorArgCount + 1;
            TArray<FIrRuntimeValue> FullArgs;
            FullArgs.SetNum(TotalArgCount);
            FullArgs[0] = ObjVal; // this
            for (int32_t i = 0; i < CtorArgCount; ++i)
            {
                FullArgs[i + 1] = CtorArgs[i];
            }

            /* 调用构造函数 */
            FIrRuntimeValue RetVal;
            bool bSuccess = Execute(MethodIndex, &RetVal, FullArgs.GetData(), TotalArgCount);
            if (!bSuccess)
            {
                return false;
            }

            /* 将新对象引用压入栈 */
            StackPush(Frame, ObjVal);
        }
        break;

    case EIrpOpcode::IrpLdFtn:
        /* 载入函数指针 */
        {
            int32_t MethodIndex = Inst.Operands[0];
            FIrRuntimeValue Val;
            Val.Ptr = nullptr;

            if (TypeRegistry != nullptr)
            {
                const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
                if (MethodInfo != nullptr)
                {
                    if (MethodInfo->bIsAotMethod && MethodInfo->AotFunctionPtr != nullptr)
                    {
                        Val.Ptr = MethodInfo->AotFunctionPtr;
                    }
                    /* IR 方法的函数指针无法直接获取，当前返回空 */
                }
            }

            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpLdVirtFtn:
        /* 载入虚函数指针 */
        {
            int32_t MethodIndex = Inst.Operands[0];
            FIrRuntimeValue ObjVal = StackPop(Frame);
            FIrRuntimeValue Val;
            Val.Ptr = nullptr;

            if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
            {
                const FIrRuntimeMethodInfo* MethodInfoPtr = TypeRegistry->GetMethodInfo(MethodIndex);
                if (MethodInfoPtr != nullptr && MethodInfoPtr->bIsVirtual && MethodInfoPtr->Slot >= 0)
                {
                    int32_t ObjTypeIndex = INDEX_NONE;
                    if (MemoryManager != nullptr)
                    {
                        ObjTypeIndex = MemoryManager->GetObjectTypeIndex(ObjVal.Obj);
                    }
                    else
                    {
                        FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj);
                        ObjTypeIndex = Header->TypeDefIndex;
                    }

                    if (ObjTypeIndex != INDEX_NONE)
                    {
                        int32_t ResolvedIndex = TypeRegistry->ResolveVirtualCall(ObjTypeIndex, MethodInfoPtr->Slot);
                        if (ResolvedIndex != INDEX_NONE)
                        {
                            const FIrRuntimeMethodInfo* ResolvedMethod = TypeRegistry->GetMethodInfo(ResolvedIndex);
                            if (ResolvedMethod != nullptr && ResolvedMethod->bIsAotMethod && ResolvedMethod->AotFunctionPtr != nullptr)
                            {
                                Val.Ptr = ResolvedMethod->AotFunctionPtr;
                            }
                        }
                    }
                }
            }

            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpUeCall:
        /* 调用 Unreal 反射函数（UFunction::Invoke） */
        ExecuteUnrealOp(Inst, Frame);
        break;

    case EIrpOpcode::IrpUeSpawn:
        /* Spawn Unreal 对象 */
        ExecuteUnrealOp(Inst, Frame);
        break;

    default:
        Errors.Add(FString::Printf(TEXT("ExecuteCall: 未知调用操作码 0x%04X"), static_cast<uint16_t>(Inst.Opcode)));
        return false;
    }

    return true;
}

/** 执行控制流指令 */
bool FIrInterpreter::ExecuteControlFlow(const FIrpInstruction& Inst, FIrStackFrame& Frame, bool& bOutJumped)
{
    bOutJumped = false;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpBr:
        /* 无条件跳转 */
        Frame.PC = Inst.Operands[0];
        bOutJumped = true;
        break;

    case EIrpOpcode::IrpBrTrue:
        /* 非零跳转 */
        {
            FIrRuntimeValue Val = StackPop(Frame);
            if (Val.I4 != 0)
            {
                Frame.PC = Inst.Operands[0];
                bOutJumped = true;
            }
        }
        break;

    case EIrpOpcode::IrpBrFalse:
        /* 零跳转 */
        {
            FIrRuntimeValue Val = StackPop(Frame);
            if (Val.I4 == 0)
            {
                Frame.PC = Inst.Operands[0];
                bOutJumped = true;
            }
        }
        break;

    case EIrpOpcode::IrpSwitch:
        /* switch 跳转 */
        {
            FIrRuntimeValue IndexVal = StackPop(Frame);
            int32_t SwitchIndex = IndexVal.I4;
            /* 操作数[0] = 跳转目标数量，后续操作数为各目标地址 */
            int32_t TargetCount = Inst.Operands[0];
            if (SwitchIndex >= 0 && SwitchIndex < TargetCount && Inst.OperandCount > static_cast<uint8_t>(SwitchIndex + 1))
            {
                Frame.PC = Inst.Operands[SwitchIndex + 1];
                bOutJumped = true;
            }
            /* 索引越界时，不跳转，继续执行下一条指令 */
        }
        break;

    case EIrpOpcode::IrpRet:
        /* 返回 */
        {
            if (Frame.EvalStack.Num() > 0)
            {
                Frame.ReturnValue = StackPop(Frame);
            }
            else
            {
                Frame.ReturnValue.I4 = 0;
            }
            /* 设置 PC 到代码末尾以退出执行循环 */
            Frame.PC = MAX_int32;
            bOutJumped = true;
        }
        break;

    case EIrpOpcode::IrpNop:
        /* 空操作 */
        break;

    default:
        Errors.Add(FString::Printf(TEXT("ExecuteControlFlow: 未知控制流操作码 0x%04X"), static_cast<uint16_t>(Inst.Opcode)));
        return false;
    }

    return true;
}

/** 执行类型操作指令 */
void FIrInterpreter::ExecuteTypeOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;
    int32_t TypeIndex = Inst.Operands[0];

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpIsInst:
        /* 类型检查（isinst） */
        {
            FIrRuntimeValue ObjVal = StackPop(Frame);
            Val.Obj = nullptr;
            if (ObjVal.Obj != nullptr && TypeRegistry != nullptr)
            {
                int32_t ObjTypeIndex = INDEX_NONE;
                if (MemoryManager != nullptr)
                {
                    ObjTypeIndex = MemoryManager->GetObjectTypeIndex(ObjVal.Obj);
                }
                else
                {
                    FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj);
                    ObjTypeIndex = Header->TypeDefIndex;
                }

                /* 检查对象类型是否兼容（自身或父类） */
                int32_t CheckTypeIndex = ObjTypeIndex;
                while (CheckTypeIndex != INDEX_NONE)
                {
                    if (CheckTypeIndex == TypeIndex)
                    {
                        Val.Obj = ObjVal.Obj;
                        break;
                    }
                    const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(CheckTypeIndex);
                    if (TypeInfo == nullptr)
                    {
                        break;
                    }
                    CheckTypeIndex = TypeInfo->ParentTypeIndex;
                }
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpCastClass:
        /* 类型转换（castclass） */
        {
            FIrRuntimeValue ObjVal = StackPop(Frame);
            if (ObjVal.Obj == nullptr)
            {
                /* null 引用可以转换为任意类型 */
                Val.Obj = nullptr;
                StackPush(Frame, Val);
            }
            else if (TypeRegistry != nullptr)
            {
                int32_t ObjTypeIndex = INDEX_NONE;
                if (MemoryManager != nullptr)
                {
                    ObjTypeIndex = MemoryManager->GetObjectTypeIndex(ObjVal.Obj);
                }
                else
                {
                    FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(ObjVal.Obj);
                    ObjTypeIndex = Header->TypeDefIndex;
                }

                /* 检查类型兼容性 */
                bool bCompatible = false;
                int32_t CheckTypeIndex = ObjTypeIndex;
                while (CheckTypeIndex != INDEX_NONE)
                {
                    if (CheckTypeIndex == TypeIndex)
                    {
                        bCompatible = true;
                        break;
                    }
                    const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(CheckTypeIndex);
                    if (TypeInfo == nullptr)
                    {
                        break;
                    }
                    CheckTypeIndex = TypeInfo->ParentTypeIndex;
                }

                if (bCompatible)
                {
                    StackPush(Frame, ObjVal);
                }
                else
                {
                    /* 类型不兼容，压入 null（简化处理，实际应抛出 InvalidCastException） */
                    Val.Obj = nullptr;
                    StackPush(Frame, Val);
                }
            }
            else
            {
                Val.Obj = nullptr;
                StackPush(Frame, Val);
            }
        }
        break;

    case EIrpOpcode::IrpBox:
        /* 装箱 */
        {
            FIrRuntimeValue ValToBox = StackPop(Frame);
            /* 简化实现：创建一个对象来存储值类型 */
            FIrRuntimeValue BoxedObj = CreateObject(TypeIndex);
            if (BoxedObj.Obj != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
                if (TypeInfo != nullptr && TypeInfo->bIsValueType)
                {
                    uint8* DataPtr = nullptr;
                    if (MemoryManager != nullptr)
                    {
                        DataPtr = MemoryManager->GetObjectData(BoxedObj.Obj);
                    }
                    else
                    {
                        DataPtr = reinterpret_cast<uint8*>(BoxedObj.Obj) + sizeof(FIrRuntimeObjectHeader);
                    }
                    if (DataPtr != nullptr)
                    {
                        FMemory::Memcpy(DataPtr, &ValToBox, sizeof(FIrRuntimeValue));
                    }
                }
            }
            StackPush(Frame, BoxedObj);
        }
        break;

    case EIrpOpcode::IrpUnbox:
        /* 拆箱 */
        {
            FIrRuntimeValue BoxedObj = StackPop(Frame);
            Val.I4 = 0;
            if (BoxedObj.Obj != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
                if (TypeInfo != nullptr && TypeInfo->bIsValueType)
                {
                    uint8* DataPtr = nullptr;
                    if (MemoryManager != nullptr)
                    {
                        DataPtr = MemoryManager->GetObjectData(BoxedObj.Obj);
                    }
                    else
                    {
                        DataPtr = reinterpret_cast<uint8*>(BoxedObj.Obj) + sizeof(FIrRuntimeObjectHeader);
                    }
                    if (DataPtr != nullptr)
                    {
                        FMemory::Memcpy(&Val, DataPtr, sizeof(FIrRuntimeValue));
                    }
                }
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpSizeof:
        /* 获取类型大小 */
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
            if (TypeInfo != nullptr)
            {
                Val.I4 = TypeInfo->InstanceSize;
            }
            else
            {
                Val.I4 = 0;
            }
        }
        else
        {
            Val.I4 = 0;
        }
        StackPush(Frame, Val);
        break;

    default:
        Val.I4 = 0;
        StackPush(Frame, Val);
        break;
    }
}

/** 执行数组操作指令 */
void FIrInterpreter::ExecuteArrayOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpNewArr:
        /* 创建数组 */
        {
            int32_t ElementTypeIndex = Inst.Operands[0];
            FIrRuntimeValue LengthVal = StackPop(Frame);
            int32_t Length = LengthVal.I4;

            Val.Ptr = nullptr;
            if (MemoryManager != nullptr && Length >= 0)
            {
                Val.Ptr = MemoryManager->AllocateArray(ElementTypeIndex, Length);
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpLdElem:
        /* 载入数组元素 */
        {
            FIrRuntimeValue IndexVal = StackPop(Frame);
            FIrRuntimeValue ArrVal = StackPop(Frame);
            int32_t ElemIndex = IndexVal.I4;

            Val.I4 = 0;
            if (ArrVal.Ptr != nullptr)
            {
                /* 数组数据区位于数组头之后 */
                uint8* ArrData = reinterpret_cast<uint8*>(ArrVal.Ptr) + sizeof(FIrRuntimeObjectHeader) + sizeof(int32_t); // 跳过对象头和长度字段
                FMemory::Memcpy(&Val, ArrData + ElemIndex * sizeof(FIrRuntimeValue), sizeof(FIrRuntimeValue));
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStElem:
        /* 存储数组元素 */
        {
            FIrRuntimeValue ElemVal = StackPop(Frame);
            FIrRuntimeValue IndexVal = StackPop(Frame);
            FIrRuntimeValue ArrVal = StackPop(Frame);
            int32_t ElemIndex = IndexVal.I4;

            if (ArrVal.Ptr != nullptr)
            {
                uint8* ArrData = reinterpret_cast<uint8*>(ArrVal.Ptr) + sizeof(FIrRuntimeObjectHeader) + sizeof(int32_t);
                FMemory::Memcpy(ArrData + ElemIndex * sizeof(FIrRuntimeValue), &ElemVal, sizeof(FIrRuntimeValue));
            }
        }
        break;

    case EIrpOpcode::IrpLdLen:
        /* 获取数组长度 */
        {
            FIrRuntimeValue ArrVal = StackPop(Frame);
            Val.I4 = 0;
            if (ArrVal.Ptr != nullptr)
            {
                /* 长度存储在对象头之后 */
                int32_t* LenPtr = reinterpret_cast<int32_t*>(reinterpret_cast<uint8*>(ArrVal.Ptr) + sizeof(FIrRuntimeObjectHeader));
                Val.I4 = *LenPtr;
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpLdElemAddr:
        /* 载入数组元素地址 */
        {
            FIrRuntimeValue IndexVal = StackPop(Frame);
            FIrRuntimeValue ArrVal = StackPop(Frame);
            int32_t ElemIndex = IndexVal.I4;

            Val.Ptr = nullptr;
            if (ArrVal.Ptr != nullptr)
            {
                uint8* ArrData = reinterpret_cast<uint8*>(ArrVal.Ptr) + sizeof(FIrRuntimeObjectHeader) + sizeof(int32_t);
                Val.Ptr = ArrData + ElemIndex * sizeof(FIrRuntimeValue);
            }
            StackPush(Frame, Val);
        }
        break;

    default:
        Val.I4 = 0;
        StackPush(Frame, Val);
        break;
    }
}

/** 执行间接访问指令 */
void FIrInterpreter::ExecuteIndirectOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpLdInd:
        /* 间接载入 */
        {
            FIrRuntimeValue AddrVal = StackPop(Frame);
            Val.I4 = 0;
            if (AddrVal.Ptr != nullptr)
            {
                FMemory::Memcpy(&Val, AddrVal.Ptr, sizeof(FIrRuntimeValue));
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStInd:
        /* 间接存储 */
        {
            FIrRuntimeValue ValToStore = StackPop(Frame);
            FIrRuntimeValue AddrVal = StackPop(Frame);
            if (AddrVal.Ptr != nullptr)
            {
                FMemory::Memcpy(AddrVal.Ptr, &ValToStore, sizeof(FIrRuntimeValue));
            }
        }
        break;

    case EIrpOpcode::IrpLdObj:
        /* 载入值类型 */
        {
            int32_t TypeIndex = Inst.Operands[0];
            FIrRuntimeValue AddrVal = StackPop(Frame);
            Val.I4 = 0;
            if (AddrVal.Ptr != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
                if (TypeInfo != nullptr && TypeInfo->InstanceSize > 0)
                {
                    int32_t CopySize = FMath::Min(TypeInfo->InstanceSize, static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                    FMemory::Memcpy(&Val, AddrVal.Ptr, CopySize);
                }
            }
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpStObj:
        /* 存储值类型 */
        {
            int32_t TypeIndex = Inst.Operands[0];
            FIrRuntimeValue ValToStore = StackPop(Frame);
            FIrRuntimeValue AddrVal = StackPop(Frame);
            if (AddrVal.Ptr != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
                if (TypeInfo != nullptr && TypeInfo->InstanceSize > 0)
                {
                    int32_t CopySize = FMath::Min(TypeInfo->InstanceSize, static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                    FMemory::Memcpy(AddrVal.Ptr, &ValToStore, CopySize);
                }
            }
        }
        break;

    case EIrpOpcode::IrpCopyObj:
        /* 复制值类型 */
        {
            int32_t TypeIndex = Inst.Operands[0];
            FIrRuntimeValue DstAddr = StackPop(Frame);
            FIrRuntimeValue SrcAddr = StackPop(Frame);
            if (SrcAddr.Ptr != nullptr && DstAddr.Ptr != nullptr && TypeRegistry != nullptr)
            {
                const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
                if (TypeInfo != nullptr && TypeInfo->InstanceSize > 0)
                {
                    FMemory::Memcpy(DstAddr.Ptr, SrcAddr.Ptr, TypeInfo->InstanceSize);
                }
            }
        }
        break;

    default:
        Val.I4 = 0;
        StackPush(Frame, Val);
        break;
    }
}

/** 执行异常处理指令 */
bool FIrInterpreter::ExecuteExceptionOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpThrow:
        /* 抛出异常 */
        {
            FIrRuntimeValue ExceptionVal = StackPop(Frame);
            /* 当前简化实现：记录异常并返回错误 */
            Errors.Add(FString::Printf(TEXT("ExecuteExceptionOp: 抛出异常，对象指针=%p"), ExceptionVal.Obj));
            return false;
        }

    case EIrpOpcode::IrpLeave:
        /* 离开受保护区域 */
        {
            int32_t TargetOffset = Inst.Operands[0];
            Frame.PC = TargetOffset;
            /* bOutJumped 在 ExecuteInstruction 中处理 */
        }
        break;

    case EIrpOpcode::IrpEndFinally:
        /* 结束 finally */
        /* 当前简化实现：不做特殊处理 */
        break;

    case EIrpOpcode::IrpBeginCatch:
        /* 开始 catch 块 */
        /* 当前简化实现：将异常对象压入求值栈 */
        {
            FIrRuntimeValue Val;
            Val.Obj = nullptr;
            StackPush(Frame, Val);
        }
        break;

    case EIrpOpcode::IrpEndCatch:
        /* 结束 catch 块 */
        /* 当前简化实现：不做特殊处理 */
        break;

    default:
        Errors.Add(FString::Printf(TEXT("ExecuteExceptionOp: 未知异常操作码 0x%04X"), static_cast<uint16_t>(Inst.Opcode)));
        return false;
    }

    return true;
}

/** 执行 Unreal 特有指令 */
void FIrInterpreter::ExecuteUnrealOp(const FIrpInstruction& Inst, FIrStackFrame& Frame)
{
    FIrRuntimeValue Val;
    Val.I4 = 0;

    switch (Inst.Opcode)
    {
    case EIrpOpcode::IrpUeCall:
    {
        /* 调用 Unreal 反射函数（UFunction::Invoke） */
        int32_t MethodIndex = Inst.Operands[0];

        if (CallBridge == nullptr || TypeRegistry == nullptr)
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeCall 桥接层或类型注册表不可用"));
            Val.I4 = 0;
            StackPush(Frame, Val);
            break;
        }

        const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
        if (MethodInfo == nullptr)
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeCall 未找到方法索引 %d"), MethodIndex);
            Val.I4 = 0;
            StackPush(Frame, Val);
            break;
        }

        /* 从求值栈弹出参数 */
        int32_t ArgCount = MethodInfo->ParamCount;
        if (!MethodInfo->bIsStatic)
        {
            ArgCount += 1; /* +1 为 this 指针 */
        }

        TArray<FIrRuntimeValue> CallArgs;
        CallArgs.SetNum(ArgCount);
        for (int32_t i = ArgCount - 1; i >= 0; --i)
        {
            CallArgs[i] = StackPop(Frame);
        }

        FIrRuntimeValue RetVal;
        RetVal.I4 = 0;

        /* 优先使用桥接层的 UE 函数调用 */
        bool bSuccess = CallBridge->CallUeFunction(MethodInfo->MethodName, &RetVal, CallArgs.GetData(), ArgCount);
        if (!bSuccess)
        {
            /* UE 函数调用失败，尝试 AOT 调用作为后备 */
            bSuccess = CallBridge->CallAotFunctionByIndex(MethodIndex, &RetVal, CallArgs.GetData(), ArgCount);
        }

        if (!bSuccess)
        {
            /* 桥接层均失败，尝试直接通过 UE 反射调用 UFunction */
            if (CallArgs.Num() > 0 && CallArgs[0].Obj != nullptr)
            {
                UObject* TargetObj = static_cast<UObject*>(CallArgs[0].Obj);
                UFunction* Func = TargetObj->GetClass()->FindFunctionByName(FName(*MethodInfo->MethodName));
                if (Func == nullptr)
                {
                    /* 尝试在全局范围查找 */
                    Func = FindObject<UFunction>(nullptr, *MethodInfo->MethodName);
                }
                if (Func != nullptr)
                {
                    /* 创建 FFrame 并设置参数 */
                    FFrame StackFrame(Func, TargetObj, nullptr, nullptr);
                    int32_t ParamIdx = 1; /* Args[0] 是 this，从 Args[1] 开始是实际参数 */
                    for (TFieldIterator<FProperty> PropIt(Func); PropIt && (ParamIdx < ArgCount); ++PropIt)
                    {
                        FProperty* Prop = *PropIt;
                        if (Prop->HasAnyPropertyFlags(CPF_Parm) && !Prop->HasAnyPropertyFlags(CPF_ReturnParm))
                        {
                            void* PropData = Prop->ContainerPtrToValuePtr<void>(StackFrame.Locals);
                            if (PropData != nullptr && ParamIdx < ArgCount)
                            {
                                int32_t CopySize = FMath::Min(Prop->GetSize(), static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                                FMemory::Memcpy(PropData, &CallArgs[ParamIdx], CopySize);
                            }
                            ParamIdx++;
                        }
                    }

                    /* 准备返回值缓冲区并调用 */
                    uint8 RetBuf[256] = {0};
                    FMemory::Memzero(RetBuf, sizeof(RetBuf));
                    Func->Invoke(TargetObj, StackFrame, RetBuf);
                    FMemory::Memcpy(&RetVal, RetBuf, sizeof(FIrRuntimeValue));
                    bSuccess = true;
                }
            }

            if (!bSuccess)
            {
                UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeCall 调用方法 %s 失败"), *MethodInfo->MethodName);
            }
        }

        /* 如果方法有返回值，压入栈 */
        if (MethodInfo->ReturnTypeKind != static_cast<uint8_t>(EIrpStackType::ValueType))
        {
            StackPush(Frame, RetVal);
        }
    }
    break;

    case EIrpOpcode::IrpUeSpawn:
    {
        /* Spawn Unreal Actor/Object */
        int32_t TypeIndex = Inst.Operands[0];

        /* 从栈中弹出旋转和位置（作为指针传入） */
        FIrRuntimeValue RotationVal = StackPop(Frame);
        FIrRuntimeValue LocationVal = StackPop(Frame);

        /* 从类型名查找 UClass */
        UClass* SpawnClass = nullptr;
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeIndex);
            if (TypeInfo != nullptr)
            {
                /* 尝试通过完整类型名查找 UClass */
                SpawnClass = FindObject<UClass>(nullptr, *TypeInfo->TypeName);
                if (SpawnClass == nullptr)
                {
                    SpawnClass = LoadObject<UClass>(nullptr, *TypeInfo->TypeName);
                }
                /* 尝试去掉命名空间前缀后查找 */
                if (SpawnClass == nullptr && !TypeInfo->TypeName.IsEmpty())
                {
                    FString ShortName = TypeInfo->TypeName;
                    int32_t DotPos;
                    if (ShortName.FindChar('.', DotPos))
                    {
                        ShortName = ShortName.RightChop(DotPos + 1);
                    }
                    SpawnClass = FindObject<UClass>(nullptr, *ShortName);
                    if (SpawnClass == nullptr)
                    {
                        SpawnClass = LoadObject<UClass>(nullptr, *ShortName);
                    }
                }
            }
        }

        FIrRuntimeValue Result;
        Result.Obj = nullptr;

        if (SpawnClass != nullptr && GWorld != nullptr)
        {
            FVector Location = FVector::ZeroVector;
            FRotator Rotation = FRotator::ZeroRotator;

            /* 从指针读取位置和旋转 */
            if (LocationVal.Ptr != nullptr)
            {
                FMemory::Memcpy(&Location, LocationVal.Ptr, sizeof(FVector));
            }
            if (RotationVal.Ptr != nullptr)
            {
                FMemory::Memcpy(&Rotation, RotationVal.Ptr, sizeof(FRotator));
            }

            FTransform SpawnTransform(Rotation, Location);
            AActor* SpawnedActor = GWorld->SpawnActor(SpawnClass, &SpawnTransform);
            Result.Obj = SpawnedActor;
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeSpawn 未找到类型索引 %d 对应的 UClass 或 GWorld 不可用"), TypeIndex);
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeGetReflected:
    {
        /* 获取反射属性值（通过 FProperty） */
        int32_t FieldIndex = Inst.Operands[0];
        FIrRuntimeValue ObjVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.I4 = 0;

        if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(FieldIndex);
            if (FieldInfo != nullptr)
            {
                UObject* TargetObj = static_cast<UObject*>(ObjVal.Obj);
                UClass* Class = TargetObj->GetClass();
                FProperty* Prop = Class->FindPropertyByName(FName(*FieldInfo->FieldName));
                if (Prop != nullptr)
                {
                    void* PropData = Prop->ContainerPtrToValuePtr<void>(TargetObj);
                    if (PropData != nullptr)
                    {
                        /* 根据属性类型读取值 */
                        if (Prop->IsA<FBoolProperty>())
                        {
                            FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop);
                            Result.I4 = BoolProp->GetPropertyValue(PropData) ? 1 : 0;
                        }
                        else if (Prop->IsA<FIntProperty>())
                        {
                            FIntProperty* IntProp = CastField<FIntProperty>(Prop);
                            Result.I4 = IntProp->GetPropertyValue(PropData);
                        }
                        else if (Prop->IsA<FFloatProperty>())
                        {
                            FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop);
                            Result.R4 = FloatProp->GetPropertyValue(PropData);
                        }
                        else if (Prop->IsA<FDoubleProperty>())
                        {
                            FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop);
                            Result.R8 = DoubleProp->GetPropertyValue(PropData);
                        }
                        else if (Prop->IsA<FInt64Property>())
                        {
                            FInt64Property* Int64Prop = CastField<FInt64Property>(Prop);
                            Result.I8 = Int64Prop->GetPropertyValue(PropData);
                        }
                        else if (Prop->IsA<FObjectProperty>())
                        {
                            FObjectProperty* ObjProp = CastField<FObjectProperty>(Prop);
                            Result.Obj = ObjProp->GetPropertyValue(PropData);
                        }
                        else if (Prop->IsA<FStrProperty>())
                        {
                            /* 字符串属性：返回 FString 数据指针 */
                            FStrProperty* StrProp = CastField<FStrProperty>(Prop);
                            Result.Ptr = StrProp->GetPropertyValuePtr(PropData);
                        }
                        else if (Prop->IsA<FNameProperty>())
                        {
                            /* Name 属性：返回 FName 的 ComparisonIndex 值 */
                            FNameProperty* NameProp = CastField<FNameProperty>(Prop);
                            FName NameVal = NameProp->GetPropertyValue(PropData);
                            Result.I4 = NameVal.GetComparisonIndex().ToUnstableInt();
                        }
                        else if (Prop->IsA<FEnumProperty>())
                        {
                            /* 枚举属性：通过底层整数属性读取 */
                            FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop);
                            FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty();
                            if (UnderlyingProp != nullptr)
                            {
                                Result.I4 = UnderlyingProp->GetSignedIntPropertyValue(PropData);
                            }
                        }
                        else
                        {
                            /* 其他类型：直接内存拷贝 */
                            int32_t CopySize = FMath::Min(Prop->GetSize(), static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                            FMemory::Memcpy(&Result, PropData, CopySize);
                        }
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeGetReflected 未在对象上找到属性 %s"), *FieldInfo->FieldName);
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeGetReflected 对象指针为空或类型注册表不可用"));
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeSetReflected:
    {
        /* 设置反射属性值（通过 FProperty） */
        int32_t FieldIndex = Inst.Operands[0];
        FIrRuntimeValue FieldVal = StackPop(Frame);
        FIrRuntimeValue ObjVal = StackPop(Frame);

        if (TypeRegistry != nullptr && ObjVal.Obj != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(FieldIndex);
            if (FieldInfo != nullptr)
            {
                UObject* TargetObj = static_cast<UObject*>(ObjVal.Obj);
                UClass* Class = TargetObj->GetClass();
                FProperty* Prop = Class->FindPropertyByName(FName(*FieldInfo->FieldName));
                if (Prop != nullptr)
                {
                    void* PropData = Prop->ContainerPtrToValuePtr<void>(TargetObj);
                    if (PropData != nullptr)
                    {
                        /* 根据属性类型写入值 */
                        if (Prop->IsA<FBoolProperty>())
                        {
                            FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop);
                            BoolProp->SetPropertyValue(PropData, FieldVal.I4 != 0);
                        }
                        else if (Prop->IsA<FIntProperty>())
                        {
                            FIntProperty* IntProp = CastField<FIntProperty>(Prop);
                            IntProp->SetPropertyValue(PropData, FieldVal.I4);
                        }
                        else if (Prop->IsA<FFloatProperty>())
                        {
                            FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop);
                            FloatProp->SetPropertyValue(PropData, FieldVal.R4);
                        }
                        else if (Prop->IsA<FDoubleProperty>())
                        {
                            FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop);
                            DoubleProp->SetPropertyValue(PropData, FieldVal.R8);
                        }
                        else if (Prop->IsA<FInt64Property>())
                        {
                            FInt64Property* Int64Prop = CastField<FInt64Property>(Prop);
                            Int64Prop->SetPropertyValue(PropData, FieldVal.I8);
                        }
                        else if (Prop->IsA<FObjectProperty>())
                        {
                            FObjectProperty* ObjProp = CastField<FObjectProperty>(Prop);
                            ObjProp->SetPropertyValue(PropData, static_cast<UObject*>(FieldVal.Obj));
                        }
                        else if (Prop->IsA<FNameProperty>())
                        {
                            /* Name 属性：通过 ComparisonIndex 还原 FName */
                            FNameProperty* NameProp = CastField<FNameProperty>(Prop);
                            FName NameVal(FName::EFindName::FName_ComparisonIndex, FieldVal.I4);
                            NameProp->SetPropertyValue(PropData, NameVal);
                        }
                        else if (Prop->IsA<FEnumProperty>())
                        {
                            /* 枚举属性：通过底层整数属性写入 */
                            FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop);
                            FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty();
                            if (UnderlyingProp != nullptr)
                            {
                                UnderlyingProp->SetIntPropertyValue(PropData, FieldVal.I4);
                            }
                        }
                        else
                        {
                            /* 其他类型：直接内存拷贝 */
                            int32_t CopySize = FMath::Min(Prop->GetSize(), static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                            FMemory::Memcpy(PropData, &FieldVal, CopySize);
                        }
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeSetReflected 未在对象上找到属性 %s"), *FieldInfo->FieldName);
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeSetReflected 对象指针为空或类型注册表不可用"));
        }
    }
    break;

    case EIrpOpcode::IrpUeBindDelegate:
    {
        /* 绑定 UE 委托 */
        int32_t FieldIndex = Inst.Operands[0];
        FIrRuntimeValue FuncVal = StackPop(Frame);
        FIrRuntimeValue DelegateOwnerVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.I4 = 0;

        if (TypeRegistry != nullptr && DelegateOwnerVal.Obj != nullptr)
        {
            const FIrRuntimeFieldInfo* FieldInfo = TypeRegistry->GetFieldInfo(FieldIndex);
            if (FieldInfo != nullptr)
            {
                UObject* OwnerObj = static_cast<UObject*>(DelegateOwnerVal.Obj);
                UClass* Class = OwnerObj->GetClass();
                FProperty* Prop = Class->FindPropertyByName(FName(*FieldInfo->FieldName));
                if (Prop != nullptr)
                {
                    /* 获取要绑定的 UFunction 名称 */
                    FName FuncName = NAME_None;
                    if (FuncVal.Obj != nullptr)
                    {
                        UFunction* BindFunc = static_cast<UFunction*>(FuncVal.Obj);
                        FuncName = BindFunc->GetFName();
                    }
                    else if (FuncVal.Ptr != nullptr)
                    {
                        /* FuncVal 可能是函数名字符串指针 */
                        FString* FuncNameStr = static_cast<FString*>(FuncVal.Ptr);
                        if (FuncNameStr != nullptr)
                        {
                            FuncName = FName(**FuncNameStr);
                        }
                    }

                    if (Prop->IsA<FDelegateProperty>())
                    {
                        /* 单播委托绑定 */
                        FDelegateProperty* DelProp = CastField<FDelegateProperty>(Prop);
                        FScriptDelegate* ScriptDel = DelProp->GetPropertyValuePtr(OwnerObj);
                        if (ScriptDel != nullptr)
                        {
                            ScriptDel->BindUFunction(OwnerObj, FuncName);
                            Result.I4 = 1;
                        }
                    }
                    else if (Prop->IsA<FMulticastDelegateProperty>())
                    {
                        /* 多播委托绑定 */
                        FMulticastDelegateProperty* DelProp = CastField<FMulticastDelegateProperty>(Prop);
                        FMulticastScriptDelegate* ScriptDel = DelProp->GetPropertyValuePtr(OwnerObj);
                        if (ScriptDel != nullptr)
                        {
                            ScriptDel->AddUFunction(OwnerObj, FuncName);
                            Result.I4 = 1;
                        }
                    }
                    else
                    {
                        UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeBindDelegate 属性 %s 不是委托类型"), *FieldInfo->FieldName);
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeBindDelegate 未在对象上找到属性 %s"), *FieldInfo->FieldName);
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeBindDelegate 对象指针为空或类型注册表不可用"));
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeTArrayAdd:
    {
        /* TArray::Add */
        int32_t ElementTypeIndex = Inst.Operands[0];
        FIrRuntimeValue ElementVal = StackPop(Frame);
        FIrRuntimeValue ArrayVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.I4 = INDEX_NONE;

        if (ArrayVal.Ptr != nullptr)
        {
            /* 获取元素大小 */
            int32_t ElementSize = sizeof(FIrRuntimeValue);
            if (TypeRegistry != nullptr && ElementTypeIndex >= 0)
            {
                const FIrRuntimeTypeInfo* ElemTypeInfo = TypeRegistry->GetTypeInfo(ElementTypeIndex);
                if (ElemTypeInfo != nullptr && ElemTypeInfo->InstanceSize > 0)
                {
                    ElementSize = ElemTypeInfo->InstanceSize;
                }
            }

            /* 使用 FScriptArray 接口操作 TArray */
            FScriptArray* ScriptArray = static_cast<FScriptArray*>(ArrayVal.Ptr);
            int32_t AddIndex = ScriptArray->Add(1, ElementSize);
            if (AddIndex >= 0)
            {
                /* 将元素数据拷贝到新添加的位置 */
                uint8* DataPtr = static_cast<uint8*>(ScriptArray->GetData()) + AddIndex * ElementSize;
                int32_t CopySize = FMath::Min(ElementSize, static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                FMemory::Memcpy(DataPtr, &ElementVal, CopySize);
                Result.I4 = AddIndex;
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeTArrayAdd 数组指针为空"));
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeTArrayRemove:
    {
        /* TArray::Remove - 需要元素比较，通过 FScriptArray 遍历移除 */
        int32_t ElementTypeIndex = Inst.Operands[0];
        FIrRuntimeValue ElementVal = StackPop(Frame);
        FIrRuntimeValue ArrayVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.I4 = 0;

        if (ArrayVal.Ptr != nullptr)
        {
            /* 获取元素大小 */
            int32_t ElementSize = sizeof(FIrRuntimeValue);
            if (TypeRegistry != nullptr && ElementTypeIndex >= 0)
            {
                const FIrRuntimeTypeInfo* ElemTypeInfo = TypeRegistry->GetTypeInfo(ElementTypeIndex);
                if (ElemTypeInfo != nullptr && ElemTypeInfo->InstanceSize > 0)
                {
                    ElementSize = ElemTypeInfo->InstanceSize;
                }
            }

            FScriptArray* ScriptArray = static_cast<FScriptArray*>(ArrayVal.Ptr);
            int32_t NumElements = ScriptArray->Num();
            int32_t RemoveCount = 0;

            /* 从后向前遍历，找到匹配元素并移除 */
            for (int32_t i = NumElements - 1; i >= 0; --i)
            {
                uint8* ElemPtr = static_cast<uint8*>(ScriptArray->GetData()) + i * ElementSize;
                /* 简单的内存比较（适用于值类型和指针类型） */
                int32_t CompareSize = FMath::Min(ElementSize, static_cast<int32_t>(sizeof(FIrRuntimeValue)));
                if (FMemory::Memcmp(ElemPtr, &ElementVal, CompareSize) == 0)
                {
                    ScriptArray->RemoveAt(i, 1, ElementSize);
                    ++RemoveCount;
                }
            }

            Result.I4 = RemoveCount;
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeTArrayRemove 数组指针为空"));
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeTArrayNum:
    {
        /* TArray::Num */
        FIrRuntimeValue ArrayVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.I4 = 0;

        if (ArrayVal.Ptr != nullptr)
        {
            /* 使用 FScriptArray::Num() 获取元素数量 */
            FScriptArray* ScriptArray = static_cast<FScriptArray*>(ArrayVal.Ptr);
            Result.I4 = ScriptArray->Num();
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeTArrayNum 数组指针为空"));
        }

        StackPush(Frame, Result);
    }
    break;

    case EIrpOpcode::IrpUeSharedPtrGet:
    {
        /* TSharedPtr::Get - 从共享指针内存布局中提取原始指针 */
        FIrRuntimeValue SharedPtrVal = StackPop(Frame);
        FIrRuntimeValue Result;
        Result.Ptr = nullptr;

        if (SharedPtrVal.Ptr != nullptr)
        {
            /* TSharedPtr 的内存布局：第一个成员为对象指针（ObjectPtr） */
            void** PtrData = static_cast<void**>(SharedPtrVal.Ptr);
            Result.Ptr = PtrData[0];
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: IrpUeSharedPtrGet 共享指针为空"));
        }

        StackPush(Frame, Result);
    }
    break;

    default:
        UE_LOG(LogTemp, Warning, TEXT("IrInterpreter: 未知 Unreal 操作码 0x%04X"), static_cast<uint16_t>(Inst.Opcode));
        StackPush(Frame, Val);
        break;
    }
}

/** 调用 AOT 原生方法 */
bool FIrInterpreter::CallAotMethod(const FIrRuntimeMethodInfo& MethodInfo, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    /* 优先使用桥接层 */
    if (CallBridge != nullptr)
    {
        return CallBridge->CallAotFunctionByIndex(MethodInfo.MethodDefIndex, RetValue, Args, ArgCount);
    }

    /* 备用：直接使用方法信息中的 AOT 函数指针 */
    if (MethodInfo.AotFunctionPtr != nullptr)
    {
        /* 构建调用上下文 */
        typedef void(*AotFuncType)(void*);
        AotFuncType AotFunc = reinterpret_cast<AotFuncType>(MethodInfo.AotFunctionPtr);

        struct FIrCallContext
        {
            FIrRuntimeValue* Args;
            int32_t ArgCount;
            FIrRuntimeValue* RetValue;
        };

        FIrCallContext Context;
        Context.Args = Args;
        Context.ArgCount = ArgCount;
        Context.RetValue = RetValue;

        if (Args != nullptr && ArgCount > 0)
        {
            AotFunc(&Context);
        }
        else
        {
            AotFunc(nullptr);
        }

        return true;
    }

    Errors.Add(FString::Printf(TEXT("CallAotMethod: 方法 %s 无 AOT 函数指针且桥接层不可用"), *MethodInfo.MethodName));
    return false;
}

/** 创建新对象 */
FIrRuntimeValue FIrInterpreter::CreateObject(int32_t TypeDefIndex)
{
    FIrRuntimeValue Result;
    Result.Obj = nullptr;

    if (TypeDefIndex == INDEX_NONE)
    {
        return Result;
    }

    /* 使用内存管理器分配对象 */
    if (MemoryManager != nullptr && TypeRegistry != nullptr)
    {
        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeDefIndex);
        if (TypeInfo != nullptr)
        {
            int32_t AllocSize = TypeInfo->InstanceSize;
            if (AllocSize <= 0)
            {
                AllocSize = sizeof(FIrRuntimeValue); // 最小分配
            }

            void* ObjPtr = MemoryManager->AllocateObject(TypeDefIndex, AllocSize);
            Result.Obj = ObjPtr;
        }
    }
    else if (TypeRegistry != nullptr)
    {
        /* 无内存管理器时，使用 FMemory 分配 */
        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeDefIndex);
        if (TypeInfo != nullptr)
        {
            int32_t AllocSize = sizeof(FIrRuntimeObjectHeader) + TypeInfo->InstanceSize;
            if (TypeInfo->InstanceSize <= 0)
            {
                AllocSize = sizeof(FIrRuntimeObjectHeader) + sizeof(FIrRuntimeValue);
            }

            void* RawPtr = FMemory::Malloc(AllocSize, TypeInfo->Alignment);
            FMemory::Memzero(RawPtr, AllocSize);

            /* 初始化对象头 */
            FIrRuntimeObjectHeader* Header = reinterpret_cast<FIrRuntimeObjectHeader*>(RawPtr);
            Header->TypeDefIndex = TypeDefIndex;
            Header->VTablePtr = nullptr;
            Header->MonitorLock = 0;
            Header->RefCount = 1;

            Result.Obj = RawPtr;
        }
    }

    return Result;
}

/** 获取解释执行错误信息 */
const TArray<FString>& FIrInterpreter::GetErrors() const
{
    return Errors;
}
