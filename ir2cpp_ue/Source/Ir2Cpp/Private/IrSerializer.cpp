#include "IrSerializer.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "IrOpcodes.h"
#include "IrStackType.h"

/**
 * 构造函数 
 */
FIrSerializer::FIrSerializer()
{
}

/**
 * 析构函数 
 */
FIrSerializer::~FIrSerializer()
{
}

/**
 * 写入 int32（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 int32 值 
 */
void FIrSerializer::WriteInt32(TArray<uint8>& Data, int32_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 4; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 uint32（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 uint32 值 
 */
void FIrSerializer::WriteUInt32(TArray<uint8>& Data, uint32_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 4; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 int16（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 int16 值 
 */
void FIrSerializer::WriteInt16(TArray<uint8>& Data, int16_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 2; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 uint16（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 uint16 值 
 */
void FIrSerializer::WriteUInt16(TArray<uint8>& Data, uint16_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 2; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 int64（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 int64 值 
 */
void FIrSerializer::WriteInt64(TArray<uint8>& Data, int64_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 8; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 uint64（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 uint64 值 
 */
void FIrSerializer::WriteUInt64(TArray<uint8>& Data, uint64_t Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 8; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 float（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 float 值 
 */
void FIrSerializer::WriteFloat(TArray<uint8>& Data, float Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 4; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 double（小端序） 
 * @param Data 目标字节数组 
 * @param Value 待写入的 double 值 
 */
void FIrSerializer::WriteDouble(TArray<uint8>& Data, double Value)
{
    const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Value);
    for (int32_t i = 0; i < 8; ++i)
    {
        Data.Add(Bytes[i]);
    }
}

/**
 * 写入 UTF-8 字符串（null 终止） 
 * 将 FString 转换为 UTF-8 编码并追加 null 终止符 
 * @param Data 目标字节数组 
 * @param Value 待写入的字符串 
 */
void FIrSerializer::WriteString(TArray<uint8>& Data, const FString& Value)
{
    /* 将 FString 转换为 UTF-8 字节数组 */
    FTCHARToUTF8 Converter(*Value);
    const UTF8CHAR* Utf8Str = Converter.Get();
    int32_t Utf8Len = Converter.Length();

    for (int32_t i = 0; i < Utf8Len; ++i)
    {
        Data.Add(static_cast<uint8>(Utf8Str[i]));
    }
    /* 追加 null 终止符 */
    Data.Add(0);
}

/**
 * 序列化类型定义列表
 * 将 FIrpTypeDefinition 数组序列化为与运行时 FIrpSerializedTypeDef 对齐的固定大小二进制格式
 * 变长索引数组（FieldIndices/MethodIndices/InterfaceIndices/GenericArgIndices）通过全局偏移表间接引用
 * @param TypeDefs 类型定义数组
 * @param OutData 输出的二进制数据
 * @return true 表示序列化成功
 */
bool FIrSerializer::SerializeTypeDefs(const TArray<FIrpTypeDefinition>& TypeDefs, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* 第一遍：收集所有变长索引数组，计算全局偏移 */
    TArray<int32_t> AllFieldIndices;
    TArray<int32_t> AllMethodIndices;
    TArray<int32_t> AllInterfaceIndices;
    TArray<int32_t> AllGenericArgIndices;

    /* 为每个类型定义记录其变长数组在全局表中的起始索引和数量 */
    struct FTypeVarArrayInfo
    {
        int32_t FieldStartIndex;
        int32_t FieldCount;
        int32_t MethodStartIndex;
        int32_t MethodCount;
        int32_t InterfaceStartIndex;
        int32_t InterfaceCount;
        int32_t GenericArgStartIndex;
        int32_t GenericArgCount;
    };
    TArray<FTypeVarArrayInfo> VarArrayInfos;
    VarArrayInfos.SetNum(TypeDefs.Num());

    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        const FIrpTypeDefinition& Def = TypeDefs[i];

        VarArrayInfos[i].FieldStartIndex = Def.FieldIndices.Num() > 0 ? AllFieldIndices.Num() : -1;
        VarArrayInfos[i].FieldCount = Def.FieldIndices.Num();
        for (int32_t j = 0; j < Def.FieldIndices.Num(); ++j)
        {
            AllFieldIndices.Add(Def.FieldIndices[j]);
        }

        VarArrayInfos[i].MethodStartIndex = Def.MethodIndices.Num() > 0 ? AllMethodIndices.Num() : -1;
        VarArrayInfos[i].MethodCount = Def.MethodIndices.Num();
        for (int32_t j = 0; j < Def.MethodIndices.Num(); ++j)
        {
            AllMethodIndices.Add(Def.MethodIndices[j]);
        }

        VarArrayInfos[i].InterfaceStartIndex = Def.InterfaceIndices.Num() > 0 ? AllInterfaceIndices.Num() : -1;
        VarArrayInfos[i].InterfaceCount = Def.InterfaceIndices.Num();
        for (int32_t j = 0; j < Def.InterfaceIndices.Num(); ++j)
        {
            AllInterfaceIndices.Add(Def.InterfaceIndices[j]);
        }

        VarArrayInfos[i].GenericArgStartIndex = Def.GenericArgIndices.Num() > 0 ? AllGenericArgIndices.Num() : -1;
        VarArrayInfos[i].GenericArgCount = Def.GenericArgIndices.Num();
        for (int32_t j = 0; j < Def.GenericArgIndices.Num(); ++j)
        {
            AllGenericArgIndices.Add(Def.GenericArgIndices[j]);
        }
    }

    /* 写入类型定义数量 */
    WriteInt32(OutData, TypeDefs.Num());

    /* 第二遍：写入每个类型定义，使用 FIrpSerializedTypeDef 结构体直接写入
     * 确保与运行时端 FMemory::Memcpy 读取格式完全一致 */
    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        const FIrpTypeDefinition& Def = TypeDefs[i];
        const FTypeVarArrayInfo& Info = VarArrayInfos[i];

        /* 构造 FIrpSerializedTypeDef 结构体并填充字段 */
        FIrpSerializedTypeDef Serialized;
        FMemory::Memzero(&Serialized, sizeof(FIrpSerializedTypeDef));

        Serialized.NameStringRef = Def.NameStringRef;
        Serialized.NamespaceStringRef = Def.NamespaceStringRef;
        Serialized.ParentTypeIndex = Def.ParentTypeIndex;
        Serialized.OuterTypeIndex = Def.OuterTypeIndex;
        Serialized.FieldStartIndex = Info.FieldStartIndex;
        Serialized.FieldCount = Info.FieldCount;
        Serialized.MethodStartIndex = Info.MethodStartIndex;
        Serialized.MethodCount = Info.MethodCount;
        Serialized.InterfaceStartIndex = Info.InterfaceStartIndex;
        Serialized.InterfaceCount = Info.InterfaceCount;
        Serialized.GenericArgStartIndex = Info.GenericArgStartIndex;
        Serialized.GenericArgCount = Info.GenericArgCount;
        Serialized.InstanceSize = Def.InstanceSize;
        Serialized.Alignment = Def.Alignment;
        Serialized.Flags = Def.Flags;
        Serialized.VirtualMethodCount = Def.VirtualMethodCount;

        /* 布尔标志通过位域赋值（与运行时端位域读取对齐） */
        Serialized.bIsValueType = Def.bIsValueType ? 1 : 0;
        Serialized.bIsAbstract = Def.bIsAbstract ? 1 : 0;
        Serialized.bIsInterface = Def.bIsInterface ? 1 : 0;
        Serialized.bIsSealed = Def.bIsSealed ? 1 : 0;
        Serialized.bIsEnum = Def.bIsEnum ? 1 : 0;
        Serialized.bIsDelegate = Def.bIsDelegate ? 1 : 0;

        /* 直接写入结构体字节 */
        const uint8_t* StructBytes = reinterpret_cast<const uint8_t*>(&Serialized);
        for (int32_t j = 0; j < static_cast<int32_t>(sizeof(FIrpSerializedTypeDef)); ++j)
        {
            OutData.Add(StructBytes[j]);
        }
    }

    /* 写入全局索引表（供运行时通过 StartIndex+Count 引用） */
    WriteInt32(OutData, AllFieldIndices.Num());
    for (int32_t i = 0; i < AllFieldIndices.Num(); ++i)
    {
        WriteInt32(OutData, AllFieldIndices[i]);
    }

    WriteInt32(OutData, AllMethodIndices.Num());
    for (int32_t i = 0; i < AllMethodIndices.Num(); ++i)
    {
        WriteInt32(OutData, AllMethodIndices[i]);
    }

    WriteInt32(OutData, AllInterfaceIndices.Num());
    for (int32_t i = 0; i < AllInterfaceIndices.Num(); ++i)
    {
        WriteInt32(OutData, AllInterfaceIndices[i]);
    }

    WriteInt32(OutData, AllGenericArgIndices.Num());
    for (int32_t i = 0; i < AllGenericArgIndices.Num(); ++i)
    {
        WriteInt32(OutData, AllGenericArgIndices[i]);
    }

    return true;
}

/**
 * 序列化方法定义列表
 * 将 FIrpMethodDefinition 数组序列化为与运行时 FIrpSerializedMethodDef 对齐的固定大小二进制格式
 * 变长数组（ParameterTypeIndices/ExHandlers）通过全局偏移表间接引用
 * @param MethodDefs 方法定义数组
 * @param OutData 输出的二进制数据
 * @return true 表示序列化成功
 */
bool FIrSerializer::SerializeMethodDefs(const TArray<FIrpMethodDefinition>& MethodDefs, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* 第一遍：收集所有变长索引数组，计算全局偏移 */
    TArray<int32_t> AllParamTypeIndices;
    TArray<FIrpExHandler> AllExHandlers;

    /* 为每个方法定义记录其变长数组在全局表中的起始索引和数量 */
    struct FMethodVarArrayInfo
    {
        int32_t ParamTypeStartIndex;
        int32_t ParamCount;
        int32_t ExHandlerStartIndex;
        int32_t ExHandlerCount;
    };
    TArray<FMethodVarArrayInfo> VarArrayInfos;
    VarArrayInfos.SetNum(MethodDefs.Num());

    for (int32_t i = 0; i < MethodDefs.Num(); ++i)
    {
        const FIrpMethodDefinition& Def = MethodDefs[i];

        VarArrayInfos[i].ParamTypeStartIndex = Def.ParameterTypeIndices.Num() > 0 ? AllParamTypeIndices.Num() : -1;
        VarArrayInfos[i].ParamCount = Def.ParamCount;
        for (int32_t j = 0; j < Def.ParameterTypeIndices.Num(); ++j)
        {
            AllParamTypeIndices.Add(Def.ParameterTypeIndices[j]);
        }

        VarArrayInfos[i].ExHandlerStartIndex = Def.ExHandlers.Num() > 0 ? AllExHandlers.Num() : -1;
        VarArrayInfos[i].ExHandlerCount = Def.ExHandlers.Num();
        for (int32_t j = 0; j < Def.ExHandlers.Num(); ++j)
        {
            AllExHandlers.Add(Def.ExHandlers[j]);
        }
    }

    /* 写入方法定义数量 */
    WriteInt32(OutData, MethodDefs.Num());

    /* 第二遍：写入每个方法定义，使用 FIrpSerializedMethodDef 结构体直接写入
     * 确保与运行时端 FMemory::Memcpy 读取格式完全一致 */
    for (int32_t i = 0; i < MethodDefs.Num(); ++i)
    {
        const FIrpMethodDefinition& Def = MethodDefs[i];
        const FMethodVarArrayInfo& Info = VarArrayInfos[i];

        /* 构造 FIrpSerializedMethodDef 结构体并填充字段 */
        FIrpSerializedMethodDef Serialized;
        FMemory::Memzero(&Serialized, sizeof(FIrpSerializedMethodDef));

        Serialized.NameStringRef = Def.NameStringRef;
        Serialized.DeclaringTypeIndex = Def.DeclaringTypeIndex;
        Serialized.ReturnTypeIndex = Def.ReturnTypeIndex;
        Serialized.ParamTypeStartIndex = Info.ParamTypeStartIndex;
        Serialized.ParamCount = Info.ParamCount;
        Serialized.IrCodeOffset = Def.IrCodeOffset;
        Serialized.IrCodeSize = Def.IrCodeSize;
        Serialized.LocalCount = Def.LocalCount;
        Serialized.RegCount = Def.RegCount;
        Serialized.Slot = Def.Slot;
        Serialized.Flags = Def.Flags;
        Serialized.ExHandlerStartIndex = Info.ExHandlerStartIndex;
        Serialized.ExHandlerCount = Info.ExHandlerCount;

        /* 直接写入结构体字节 */
        const uint8_t* StructBytes = reinterpret_cast<const uint8_t*>(&Serialized);
        for (int32_t j = 0; j < static_cast<int32_t>(sizeof(FIrpSerializedMethodDef)); ++j)
        {
            OutData.Add(StructBytes[j]);
        }
    }

    /* 写入全局参数类型索引表 */
    WriteInt32(OutData, AllParamTypeIndices.Num());
    for (int32_t i = 0; i < AllParamTypeIndices.Num(); ++i)
    {
        WriteInt32(OutData, AllParamTypeIndices[i]);
    }

    /* 写入全局异常处理器表 */
    WriteInt32(OutData, AllExHandlers.Num());
    for (int32_t i = 0; i < AllExHandlers.Num(); ++i)
    {
        const FIrpExHandler& Ex = AllExHandlers[i];
        WriteInt32(OutData, Ex.TryStart);
        WriteInt32(OutData, Ex.TryEnd);
        WriteInt32(OutData, Ex.HandlerStart);
        WriteInt32(OutData, Ex.HandlerEnd);
        WriteInt32(OutData, Ex.FilterStart);
        WriteInt32(OutData, Ex.CatchTypeIndex);
        OutData.Add(Ex.HandlerKind);
    }

    return true;
}

/**
 * 序列化字段定义列表 
 * 将 FIrpFieldDefinition 数组序列化为 FIrpSerializedFieldDef 紧凑二进制格式 
 * @param FieldDefs 字段定义数组 
 * @param OutData 输出的二进制数据 
 * @return true 表示序列化成功 
 */
bool FIrSerializer::SerializeFieldDefs(const TArray<FIrpFieldDefinition>& FieldDefs, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* 写入字段定义数量 */
    WriteInt32(OutData, FieldDefs.Num());

    for (int32_t i = 0; i < FieldDefs.Num(); ++i)
    {
        const FIrpFieldDefinition& Def = FieldDefs[i];

        /* 写入 FIrpSerializedFieldDef 固定字段 */
        WriteInt32(OutData, Def.NameStringRef);
        WriteInt32(OutData, Def.DeclaringTypeIndex);
        WriteInt32(OutData, Def.FieldTypeIndex);
        WriteInt32(OutData, Def.Offset);
        WriteUInt32(OutData, Def.Flags);
    }

    return true;
}

/**
 * 序列化异常处理表 
 * 将 FIrpExHandler 数组序列化为 FIrpSerializedExHandler 紧凑二进制格式 
 * @param ExHandlers 异常处理器数组 
 * @param OutData 输出的二进制数据 
 * @return true 表示序列化成功 
 */
bool FIrSerializer::SerializeExHandlers(const TArray<FIrpExHandler>& ExHandlers, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* 写入异常处理器数量 */
    WriteInt32(OutData, ExHandlers.Num());

    for (int32_t i = 0; i < ExHandlers.Num(); ++i)
    {
        const FIrpExHandler& Ex = ExHandlers[i];

        /* 写入 FIrpSerializedExHandler 字段 */
        WriteInt32(OutData, Ex.TryStart);
        WriteInt32(OutData, Ex.TryEnd);
        WriteInt32(OutData, Ex.HandlerStart);
        WriteInt32(OutData, Ex.HandlerEnd);
        WriteInt32(OutData, Ex.FilterStart);
        WriteInt32(OutData, Ex.CatchTypeIndex);
        OutData.Add(Ex.HandlerKind);
    }

    return true;
}

/**
 * 序列化 IR 方法体 
 * 将 FIrpMethod 的指令序列化为变长字节码格式 
 *
 * 方法体二进制布局： 
 *   [Header]
 *     LocalCount   : int32
 *     ParamCount   : int32
 *     RegCount     : int32
 *     ReturnType   : uint8 (EIrpStackType)
 *     InstrCount   : int32
 *     ExHandlerCnt : int32
 *   [LocalTypes]   : uint8 * LocalCount
 *   [ParamTypes]   : uint8 * ParamCount
 *   [Instructions] : 变长字节码（每条指令格式见下方） 
 *   [ExHandlers]   : 异常处理器紧凑格式 
 *
 * 每条指令编码： 
 *   Opcode        : uint16
 *   ResultType    : uint8
 *   OperandCount  : uint8
 *   Operands      : int32 * OperandCount
 *   额外载荷（仅常量载入指令）： 
 *     IrpLdcI4  : int32
 *     IrpLdcI8  : int64
 *     IrpLdcR4  : float (4 bytes)
 *     IrpLdcR8  : double (8 bytes)
 *     IrpLdStr  : int32 (字符串表索引，已包含在 Operands[0] 中，无额外载荷)
 *
 * @param Method IR 方法 
 * @param OutData 输出的二进制数据 
 * @return true 表示序列化成功 
 */
bool FIrSerializer::SerializeIrMethod(const FIrpMethod& Method, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* ===== 写入方法体头部 ===== */
    WriteInt32(OutData, Method.LocalCount);
    WriteInt32(OutData, Method.ParamCount);
    WriteInt32(OutData, Method.RegCount);
    OutData.Add(static_cast<uint8>(Method.ReturnType));
    WriteInt32(OutData, Method.Instructions.Num());
    WriteInt32(OutData, Method.ExHandlers.Num());

    /* ===== 写入局部变量类型数组 ===== */
    for (int32_t i = 0; i < Method.LocalTypes.Num(); ++i)
    {
        OutData.Add(static_cast<uint8>(Method.LocalTypes[i]));
    }

    /* ===== 写入参数类型数组 ===== */
    for (int32_t i = 0; i < Method.ParamTypes.Num(); ++i)
    {
        OutData.Add(static_cast<uint8>(Method.ParamTypes[i]));
    }

    /* ===== 计算每条指令的字节偏移（用于跳转指令的目标转换） ===== */
    TArray<int32_t> InstrByteOffsets;
    InstrByteOffsets.SetNum(Method.Instructions.Num());
    {
        /* 计算指令区域起始偏移（头部 + LocalTypes + ParamTypes） */
        int32_t CodeStartOffset = 22 + Method.LocalTypes.Num() + Method.ParamTypes.Num();
        int32_t CurrentOffset = CodeStartOffset;
        for (int32_t i = 0; i < Method.Instructions.Num(); ++i)
        {
            InstrByteOffsets[i] = CurrentOffset;
            const FIrpInstruction& Instr = Method.Instructions[i];

            /* 计算当前指令的字节大小 */
            int32_t InstrSize = 2 + 1 + 1; /* Opcode(uint16) + ResultType(uint8) + OperandCount(uint8) */
            InstrSize += Instr.OperandCount * 4; /* Operands */

            const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);
            if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcI4))
            {
                InstrSize += 4; /* int32 常量 */
            }
            else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcI8))
            {
                InstrSize += 8; /* int64 常量 */
            }
            else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcR4))
            {
                InstrSize += 4; /* float 常量 */
            }
            else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcR8))
            {
                InstrSize += 8; /* double 常量 */
            }

            CurrentOffset += InstrSize;
        }
    }

    /* ===== 写入指令字节码 ===== */
    for (int32_t i = 0; i < Method.Instructions.Num(); ++i)
    {
        const FIrpInstruction& Instr = Method.Instructions[i];

        /* 指令头：操作码 + 结果类型 + 操作数数量 */
        WriteUInt16(OutData, static_cast<uint16_t>(Instr.Opcode));
        OutData.Add(static_cast<uint8>(Instr.ResultType));
        OutData.Add(Instr.OperandCount);

        /* 写入操作数（跳转指令的目标从指令索引转换为字节偏移） */
        const uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);
        bool bIsBranch = (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpBr)
            || OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpBrTrue)
            || OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpBrFalse)
            || OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLeave));

        for (uint8_t j = 0; j < Instr.OperandCount && j < 4; ++j)
        {
            if (bIsBranch)
            {
                /* 跳转目标：将指令索引转换为字节偏移 */
                int32_t TargetIdx = Instr.Operands[j];
                if (TargetIdx >= 0 && TargetIdx < InstrByteOffsets.Num())
                {
                    WriteInt32(OutData, InstrByteOffsets[TargetIdx]);
                }
                else
                {
                    WriteInt32(OutData, Instr.Operands[j]);
                }
            }
            else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpSwitch) && j > 0)
            {
                /* switch 的跳转表目标也需要转换 */
                int32_t TargetIdx = Instr.Operands[j];
                if (TargetIdx >= 0 && TargetIdx < InstrByteOffsets.Num())
                {
                    WriteInt32(OutData, InstrByteOffsets[TargetIdx]);
                }
                else
                {
                    WriteInt32(OutData, Instr.Operands[j]);
                }
            }
            else
            {
                WriteInt32(OutData, Instr.Operands[j]);
            }
        }

        /* 根据操作码写入额外常量载荷 */

        if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcI4))
        {
            /* 32 位整数常量：写入低 32 位 */
            WriteInt32(OutData, static_cast<int32_t>(Instr.IntConstant));
        }
        else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcI8))
        {
            /* 64 位整数常量 */
            WriteInt64(OutData, Instr.IntConstant);
        }
        else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcR4))
        {
            /* 32 位浮点常量 */
            WriteFloat(OutData, static_cast<float>(Instr.FloatConstant));
        }
        else if (OpCodeVal == static_cast<uint16_t>(EIrpOpcode::IrpLdcR8))
        {
            /* 64 位浮点常量 */
            WriteDouble(OutData, Instr.FloatConstant);
        }
        /* IrpLdStr 的字符串表索引已在 Operands[0] 中，无需额外载荷 */
    }

    /* ===== 写入异常处理器（偏移从指令索引转换为字节偏移） ===== */
    for (int32_t i = 0; i < Method.ExHandlers.Num(); ++i)
    {
        const FIrpExHandler& Ex = Method.ExHandlers[i];

        /* 将指令索引转换为字节偏移 */
        auto ConvertIdx = [&](int32_t Idx) -> int32_t
        {
            if (Idx >= 0 && Idx < InstrByteOffsets.Num())
            {
                return InstrByteOffsets[Idx];
            }
            return Idx;
        };

        WriteInt32(OutData, ConvertIdx(Ex.TryStart));
        WriteInt32(OutData, ConvertIdx(Ex.TryEnd));
        WriteInt32(OutData, ConvertIdx(Ex.HandlerStart));
        WriteInt32(OutData, ConvertIdx(Ex.HandlerEnd));
        WriteInt32(OutData, ConvertIdx(Ex.FilterStart));
        WriteInt32(OutData, Ex.CatchTypeIndex);
        OutData.Add(Ex.HandlerKind);
    }

    return true;
}

/**
 * 序列化字符串表 
 * 格式：[Count:int32] [String0\0] [String1\0] ...
 * 每个字符串以 null 终止的 UTF-8 编码存储 
 * @param Strings 字符串数组 
 * @param OutData 输出的二进制数据 
 * @return true 表示序列化成功 
 */
bool FIrSerializer::SerializeStringTable(const TArray<FString>& Strings, TArray<uint8>& OutData)
{
    Errors.Reset();

    /* 写入字符串数量 */
    WriteInt32(OutData, Strings.Num());

    /* 逐个写入 null 终止的 UTF-8 字符串 */
    for (int32_t i = 0; i < Strings.Num(); ++i)
    {
        WriteString(OutData, Strings[i]);
    }

    return true;
}

/**
 * 获取序列化错误信息 
 * @return 错误信息列表 
 */
const TArray<FString>& FIrSerializer::GetErrors() const
{
    return Errors;
}
