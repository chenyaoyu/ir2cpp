#include "ir2cpp/IrSerializer.h"

namespace ir2cpp
{

    // ===== 辅助写入函数 =====

    void FIrSerializer::WriteUint8(uint8_t Value, TArray<uint8_t>& OutBuffer)
    {
        OutBuffer.push_back(Value);
    }

    void FIrSerializer::WriteUint16(uint16_t Value, TArray<uint8_t>& OutBuffer)
    {
        // 小端序写入 
        OutBuffer.push_back(static_cast<uint8_t>(Value & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((Value >> 8) & 0xFF));
    }

    void FIrSerializer::WriteInt32(int32_t Value, TArray<uint8_t>& OutBuffer)
    {
        uint32_t UVal = static_cast<uint32_t>(Value);
        OutBuffer.push_back(static_cast<uint8_t>(UVal & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((UVal >> 8) & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((UVal >> 16) & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((UVal >> 24) & 0xFF));
    }

    void FIrSerializer::WriteUint32(uint32_t Value, TArray<uint8_t>& OutBuffer)
    {
        OutBuffer.push_back(static_cast<uint8_t>(Value & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((Value >> 8) & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((Value >> 16) & 0xFF));
        OutBuffer.push_back(static_cast<uint8_t>((Value >> 24) & 0xFF));
    }

    void FIrSerializer::WriteInt64(int64_t Value, TArray<uint8_t>& OutBuffer)
    {
        uint64_t UVal = static_cast<uint64_t>(Value);
        for (int i = 0; i < 8; ++i)
        {
            OutBuffer.push_back(static_cast<uint8_t>((UVal >> (i * 8)) & 0xFF));
        }
    }

    void FIrSerializer::WriteFloat(float Value, TArray<uint8_t>& OutBuffer)
    {
        uint32_t UVal = 0;
        std::memcpy(&UVal, &Value, sizeof(float));
        WriteUint32(UVal, OutBuffer);
    }

    void FIrSerializer::WriteDouble(double Value, TArray<uint8_t>& OutBuffer)
    {
        uint64_t UVal = 0;
        std::memcpy(&UVal, &Value, sizeof(double));
        for (int i = 0; i < 8; ++i)
        {
            OutBuffer.push_back(static_cast<uint8_t>((UVal >> (i * 8)) & 0xFF));
        }
    }

    void FIrSerializer::WriteBytes(const void* Data, size_t Size, TArray<uint8_t>& OutBuffer)
    {
        const uint8_t* Bytes = static_cast<const uint8_t*>(Data);
        OutBuffer.insert(OutBuffer.end(), Bytes, Bytes + Size);
    }

    // ===== 标志位打包函数 =====

    uint8_t FIrSerializer::PackTypeDefFlags(bool bIsValueType, bool bIsAbstract,
        bool bIsInterface, bool bIsSealed, bool bIsEnum,
        bool bIsDelegate, bool bIsDheHotUpdate, bool bIsHfa)
    {
        uint8_t Flags = 0;
        if (bIsValueType)   Flags |= (1 << 0);
        if (bIsAbstract)    Flags |= (1 << 1);
        if (bIsInterface)   Flags |= (1 << 2);
        if (bIsSealed)      Flags |= (1 << 3);
        if (bIsEnum)        Flags |= (1 << 4);
        if (bIsDelegate)    Flags |= (1 << 5);
        if (bIsDheHotUpdate) Flags |= (1 << 6);
        if (bIsHfa)         Flags |= (1 << 7);
        return Flags;
    }

    uint8_t FIrSerializer::PackTypeDefHfaAndLayoutInfo(uint8_t HfaElementType, uint8_t HfaElementCount, uint8_t LayoutKind)
    {
        // 位布局：HfaElementType(0-1) | HfaElementCount(2-4) | LayoutKind(5-7)
        uint8_t Flags = 0;
        // HfaElementType 占 2 位（bit 0-1），取低 2 位
        Flags |= (HfaElementType & 0x03) << 0;
        // HfaElementCount 占 3 位（bit 2-4），取低 3 位
        Flags |= (HfaElementCount & 0x07) << 2;
        // 版本 4 新增：LayoutKind 占 3 位（bit 5-7），取低 3 位
        Flags |= (LayoutKind & 0x07) << 5;
        return Flags;
    }

    uint8_t FIrSerializer::PackMethodDefDheFlags(bool bIsDheReplaced, bool bIsDheAdded, bool bIsVarArg)
    {
        uint8_t Flags = 0;
        if (bIsDheReplaced) Flags |= (1 << 0);
        if (bIsDheAdded)    Flags |= (1 << 1);
        if (bIsVarArg)      Flags |= (1 << 2);
        return Flags;
    }

    // ===== 序列化结构体写入函数 =====

    void FIrSerializer::WriteSerializedTypeDef(const FIrpSerializedTypeDef& TypeDef,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(TypeDef.NameStringRef, OutBuffer);
        WriteInt32(TypeDef.NamespaceStringRef, OutBuffer);
        WriteInt32(TypeDef.ParentTypeIndex, OutBuffer);
        WriteInt32(TypeDef.OuterTypeIndex, OutBuffer);
        WriteInt32(TypeDef.FieldStartIndex, OutBuffer);
        WriteInt32(TypeDef.FieldCount, OutBuffer);
        WriteInt32(TypeDef.MethodStartIndex, OutBuffer);
        WriteInt32(TypeDef.MethodCount, OutBuffer);
        WriteInt32(TypeDef.InterfaceStartIndex, OutBuffer);
        WriteInt32(TypeDef.InterfaceCount, OutBuffer);
        WriteInt32(TypeDef.GenericArgStartIndex, OutBuffer);
        WriteInt32(TypeDef.GenericArgCount, OutBuffer);
        WriteInt32(TypeDef.InstanceSize, OutBuffer);
        WriteInt32(TypeDef.Alignment, OutBuffer);
        WriteUint32(TypeDef.Flags, OutBuffer);
        WriteInt32(TypeDef.VirtualMethodCount, OutBuffer);
        // 版本 3 新增：字段类型索引池起始索引和字段偏移池起始索引
        WriteInt32(TypeDef.FieldTypeStartIndex, OutBuffer);
        WriteInt32(TypeDef.FieldOffsetStartIndex, OutBuffer);
        // 版本 4 新增：字段大小池起始索引和字段对齐池起始索引
        WriteInt32(TypeDef.FieldSizeStartIndex, OutBuffer);
        WriteInt32(TypeDef.FieldAlignmentStartIndex, OutBuffer);
        // 版本 4 新增：StructLayout 布局信息
        WriteInt32(TypeDef.PackSize, OutBuffer);
        WriteInt32(TypeDef.ClassSize, OutBuffer);
        // 位域字节 1 打包：原有标志位 + bIsHfa
        WriteUint8(PackTypeDefFlags(
            TypeDef.bIsValueType != 0,
            TypeDef.bIsAbstract != 0,
            TypeDef.bIsInterface != 0,
            TypeDef.bIsSealed != 0,
            TypeDef.bIsEnum != 0,
            TypeDef.bIsDelegate != 0,
            TypeDef.bIsDheHotUpdate != 0,
            TypeDef.bIsHfa != 0), OutBuffer);
        // 版本 4 新增：位域字节 2 打包 HFA 详细信息 + LayoutKind
        WriteUint8(PackTypeDefHfaAndLayoutInfo(
            static_cast<uint8_t>(TypeDef.HfaElementType),
            static_cast<uint8_t>(TypeDef.HfaElementCount),
            static_cast<uint8_t>(TypeDef.LayoutKind)), OutBuffer);
    }

    void FIrSerializer::WriteSerializedMethodDef(const FIrpSerializedMethodDef& MethodDef,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(MethodDef.NameStringRef, OutBuffer);
        WriteInt32(MethodDef.DeclaringTypeIndex, OutBuffer);
        WriteInt32(MethodDef.ReturnTypeIndex, OutBuffer);
        WriteInt32(MethodDef.ParamTypeStartIndex, OutBuffer);
        WriteInt32(MethodDef.ParamCount, OutBuffer);
        WriteInt32(MethodDef.IrCodeOffset, OutBuffer);
        WriteInt32(MethodDef.IrCodeSize, OutBuffer);
        WriteInt32(MethodDef.LocalCount, OutBuffer);
        WriteInt32(MethodDef.RegCount, OutBuffer);
        // int16_t Slot按小端序写入2字节
        WriteUint16(static_cast<uint16_t>(MethodDef.Slot), OutBuffer);
        WriteUint16(MethodDef.Flags, OutBuffer);
        WriteInt32(MethodDef.ExHandlerStartIndex, OutBuffer);
        WriteInt32(MethodDef.ExHandlerCount, OutBuffer);
        // 版本 3 新增：返回类型大小
        WriteInt32(MethodDef.ReturnTypeSize, OutBuffer);
        // 位域打包为单个uint8_t（含版本 3 新增 bIsVarArg）
        WriteUint8(PackMethodDefDheFlags(
            MethodDef.bIsDheReplaced != 0,
            MethodDef.bIsDheAdded != 0,
            MethodDef.bIsVarArg != 0), OutBuffer);
    }

    void FIrSerializer::WriteSerializedFieldDef(const FIrpSerializedFieldDef& FieldDef,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(FieldDef.NameStringRef, OutBuffer);
        WriteInt32(FieldDef.DeclaringTypeIndex, OutBuffer);
        WriteInt32(FieldDef.FieldTypeIndex, OutBuffer);
        WriteInt32(FieldDef.Offset, OutBuffer);
        WriteUint32(FieldDef.Flags, OutBuffer);
        // 版本 4 新增：字段大小和对齐要求
        WriteInt32(FieldDef.Size, OutBuffer);
        WriteInt32(FieldDef.Alignment, OutBuffer);
    }

    void FIrSerializer::WriteSerializedExHandler(const FIrpSerializedExHandler& ExHandler,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(ExHandler.TryStart, OutBuffer);
        WriteInt32(ExHandler.TryEnd, OutBuffer);
        WriteInt32(ExHandler.HandlerStart, OutBuffer);
        WriteInt32(ExHandler.HandlerEnd, OutBuffer);
        WriteInt32(ExHandler.FilterStart, OutBuffer);
        WriteInt32(ExHandler.CatchTypeIndex, OutBuffer);
        WriteUint8(ExHandler.HandlerKind, OutBuffer);
    }

    void FIrSerializer::WriteSerializedGenericInfo(const FIrpSerializedGenericInfo& GenericInfo,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(GenericInfo.GenericTypeIndex, OutBuffer);
        WriteInt32(GenericInfo.Arity, OutBuffer);
        WriteInt32(GenericInfo.ArgStartIndex, OutBuffer);
    }

    void FIrSerializer::WriteSerializedAotMethodRef(const FIrpSerializedAotMethodRef& AotMethodRef,
        TArray<uint8_t>& OutBuffer)
    {
        WriteInt32(AotMethodRef.MethodNameStringRef, OutBuffer);
        WriteInt32(AotMethodRef.TypeNameStringRef, OutBuffer);
        WriteInt32(AotMethodRef.TypeNamespaceStringRef, OutBuffer);
        WriteInt32(AotMethodRef.MethodSignatureRef, OutBuffer);
        WriteUint32(AotMethodRef.MethodToken, OutBuffer);
        WriteUint8(AotMethodRef.bIsVirtual, OutBuffer);
        WriteUint8(AotMethodRef.bIsStatic, OutBuffer);
        WriteUint8(AotMethodRef.AotPadding[0], OutBuffer);
        WriteUint8(AotMethodRef.AotPadding[1], OutBuffer);
    }

    // ===== 核心序列化函数 =====

    int32_t FIrSerializer::CalculateInstrByteSize(const FIrpInstruction& Instr)
    {
        // 基础大小：Opcode(2) + ResultType(1) + OperandCount(1) 
        int32_t Size = 4;
        // 操作数：每个int32_t占4字节，序列化时OperandCount截断为uint8_t（最大255） 
        int32_t SerializedOpCount = Instr.OperandCount > 255 ? 255 : Instr.OperandCount;
        Size += SerializedOpCount * 4;

        // 额外常量数据 
        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpLdcI4:
            // 32位整数常量 
            Size += 4;
            break;
        case EIrpOpcode::IrpLdcI8:
            // 64位整数常量 
            Size += 8;
            break;
        case EIrpOpcode::IrpLdcR4:
            // 32位浮点常量 
            Size += 4;
            break;
        case EIrpOpcode::IrpLdcR8:
            // 64位浮点常量
            Size += 8;
            break;
        case EIrpOpcode::IrpSwitch:
            // Switch跳转目标数量(4字节) + 跳转目标数组(SwitchTargetCount * 4字节)
            Size += 4 + Instr.SwitchTargetCount * 4;
            break;
        default:
            break;
        }

        return Size;
    }

    bool FIrSerializer::BuildInstrByteOffsetTable(const FIrpMethod& Method,
        TArray<int32_t>& OutOffsetTable, int32_t StartOffset)
    {
        int32_t InstrCount = static_cast<int32_t>(Method.Instructions.size());
        OutOffsetTable.clear();
        OutOffsetTable.resize(InstrCount, 0);

        int32_t CurrentOffset = StartOffset;
        for (int32_t i = 0; i < InstrCount; ++i)
        {
            OutOffsetTable[i] = CurrentOffset;
            CurrentOffset += CalculateInstrByteSize(Method.Instructions[i]);
        }

        return true;
    }

    void FIrSerializer::SerializeInstruction(const FIrpInstruction& Instr,
        const TArray<int32_t>& ByteOffsetTable, TArray<uint8_t>& OutBuffer)
    {
        // 写入Opcode（uint16_t）
        WriteUint16(static_cast<uint16_t>(Instr.Opcode), OutBuffer);
        // 写入ResultType（uint8_t）
        WriteUint8(static_cast<uint8_t>(Instr.ResultType), OutBuffer);
        // 写入OperandCount（uint8_t，超过255时截断为255） 
        uint8_t SerializedOpCount = static_cast<uint8_t>(
            Instr.OperandCount > 255 ? 255 : Instr.OperandCount);
        WriteUint8(SerializedOpCount, OutBuffer);

        // 写入操作数，分支指令需要将指令索引转换为字节偏移 
        // 前4个操作数从Operands[4]读取，超过4个从ExtraOperands读取 
        for (uint8_t i = 0; i < SerializedOpCount; ++i)
        {
            int32_t OperandValue;
            if (i < 4)
            {
                OperandValue = Instr.Operands[i];
            }
            else
            {
                /* 从ExtraOperands读取第5个及之后的操作数 */
                int32_t ExtraIdx = i - 4;
                if (ExtraIdx < static_cast<int32_t>(Instr.ExtraOperands.size()))
                {
                    OperandValue = Instr.ExtraOperands[ExtraIdx];
                }
                else
                {
                    OperandValue = 0;
                }
            }

            if (IsBranchOpcode(Instr.Opcode))
            {
                // 分支指令：操作数为跳转目标指令索引，转换为字节偏移 
                if (OperandValue >= 0 && OperandValue < static_cast<int32_t>(ByteOffsetTable.size()))
                {
                    OperandValue = ByteOffsetTable[OperandValue];
                }
            }

            WriteInt32(OperandValue, OutBuffer);
        }

        // 写入额外常量数据 
        switch (Instr.Opcode)
        {
        case EIrpOpcode::IrpLdcI4:
            // 32位整数常量，截取低32位 
            WriteInt32(static_cast<int32_t>(Instr.IntConstant), OutBuffer);
            break;
        case EIrpOpcode::IrpLdcI8:
            // 64位整数常量 
            WriteInt64(Instr.IntConstant, OutBuffer);
            break;
        case EIrpOpcode::IrpLdcR4:
            // 32位浮点常量 
            WriteFloat(static_cast<float>(Instr.FloatConstant), OutBuffer);
            break;
        case EIrpOpcode::IrpLdcR8:
            // 64位浮点常量
            WriteDouble(Instr.FloatConstant, OutBuffer);
            break;
        case EIrpOpcode::IrpSwitch:
        {
            // 写入Switch跳转目标数量
            WriteInt32(Instr.SwitchTargetCount, OutBuffer);
            // 写入Switch跳转目标数组（指令索引转换为字节偏移）
            for (int32_t i = 0; i < Instr.SwitchTargetCount; ++i)
            {
                int32_t TargetValue = Instr.SwitchTargets[i];
                if (TargetValue >= 0 && TargetValue < static_cast<int32_t>(ByteOffsetTable.size()))
                {
                    TargetValue = ByteOffsetTable[TargetValue];
                }
                WriteInt32(TargetValue, OutBuffer);
            }
            break;
        }
        default:
            break;
        }
    }

    bool FIrSerializer::SerializeIrMethod(const FIrpMethod& Method, TArray<uint8_t>& OutBuffer)
    {
        // 方法体头部格式（与运行时 ParseMethodBodyHeader 对应）：
        // LocalCount(4) + ParamCount(4) + RegCount(4) + ReturnType(1) + InstrCount(4) + ExHandlerCnt(4) + Reserved(1)
        // + LocalTypes(LocalCount * 1) + ParamTypes(ParamCount * 1)
        // 指令区起始偏移 = 22 + LocalCount + ParamCount

        // 计算方法体头部大小
        int32_t HeaderSize = 22 + Method.LocalCount + Method.ParamCount;

        // 写入 LocalCount（4字节）
        WriteInt32(Method.LocalCount, OutBuffer);
        // 写入 ParamCount（4字节）
        WriteInt32(Method.ParamCount, OutBuffer);
        // 写入 RegCount（4字节）
        WriteInt32(Method.RegCount, OutBuffer);
        // 写入 ReturnType（1字节）
        WriteUint8(static_cast<uint8_t>(Method.ReturnType), OutBuffer);
        // 写入 InstrCount（4字节）
        WriteInt32(static_cast<int32_t>(Method.Instructions.size()), OutBuffer);
        // 写入 ExHandlerCnt（4字节）
        WriteInt32(static_cast<int32_t>(Method.ExHandlers.size()), OutBuffer);
        // 写入保留字节（1字节，对齐填充）
        WriteUint8(0, OutBuffer);

        // 写入 LocalTypes 数组（每个元素1字节）
        for (int32_t i = 0; i < Method.LocalCount && i < static_cast<int32_t>(Method.LocalTypes.size()); ++i)
        {
            WriteUint8(static_cast<uint8_t>(Method.LocalTypes[i]), OutBuffer);
        }
        // 若 LocalTypes 数组不足 LocalCount 个，用 I4(0) 填充
        for (int32_t i = static_cast<int32_t>(Method.LocalTypes.size()); i < Method.LocalCount; ++i)
        {
            WriteUint8(static_cast<uint8_t>(EIrpStackType::I4), OutBuffer);
        }

        // 写入 ParamTypes 数组（每个元素1字节）
        for (int32_t i = 0; i < Method.ParamCount && i < static_cast<int32_t>(Method.ParamTypes.size()); ++i)
        {
            WriteUint8(static_cast<uint8_t>(Method.ParamTypes[i]), OutBuffer);
        }
        // 若 ParamTypes 数组不足 ParamCount 个，用 I4(0) 填充
        for (int32_t i = static_cast<int32_t>(Method.ParamTypes.size()); i < Method.ParamCount; ++i)
        {
            WriteUint8(static_cast<uint8_t>(EIrpStackType::I4), OutBuffer);
        }

        if (Method.Instructions.empty())
        {
            // 空方法体，头部已写入完毕
            return true;
        }

        // 构建字节偏移表，起始偏移为头部大小
        TArray<int32_t> ByteOffsetTable;
        if (!BuildInstrByteOffsetTable(Method, ByteOffsetTable, HeaderSize))
        {
            return false;
        }

        // 逐条序列化指令
        for (const auto& Instr : Method.Instructions)
        {
            SerializeInstruction(Instr, ByteOffsetTable, OutBuffer);
        }

        return true;
    }

    bool FIrSerializer::SerializeMetadata(const FIrpCompileContext& Context,
        TArray<uint8_t>& OutBuffer,
        const TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap)
    {
        // ===== 第一遍：构建变长索引池和全局异常表 =====

        // 字段索引池：将所有TypeDef的FieldIndices拼接
        TArray<int32_t> FieldIndexPool;
        // 方法索引池：将所有TypeDef的MethodIndices拼接
        TArray<int32_t> MethodIndexPool;
        // 接口索引池：将所有TypeDef的InterfaceIndices拼接
        TArray<int32_t> InterfaceIndexPool;
        // 泛型参数池：将所有TypeDef的GenericArgIndices拼接
        TArray<int32_t> GenericArgPool;
        // 参数类型池：将所有MethodDef的ParameterTypeIndices拼接
        TArray<int32_t> ParamTypePool;
        // 版本 3 新增：字段类型索引池，将所有TypeDef的FieldTypeIndices拼接
        TArray<int32_t> FieldTypePool;
        // 版本 3 新增：字段偏移池，将所有TypeDef的FieldOffsets拼接
        TArray<int32_t> FieldOffsetPool;
        // 版本 4 新增：字段大小池，将所有TypeDef的FieldSizes拼接（与FieldIndices一一对应）
        TArray<int32_t> FieldSizePool;
        // 版本 4 新增：字段对齐池，将所有TypeDef的FieldAlignments拼接（与FieldIndices一一对应）
        TArray<int32_t> FieldAlignmentPool;
        // 全局异常处理表：将所有方法的异常处理器拼接
        TArray<FIrpSerializedExHandler> GlobalExHandlers;
        // 泛型信息列表
        TArray<FIrpSerializedGenericInfo> GenericInfos;

        // 为每个TypeDef记录其在各池中的起始索引
        TArray<int32_t> TypeDefFieldStartIndices(Context.TypeDefs.size(), 0);
        TArray<int32_t> TypeDefMethodStartIndices(Context.TypeDefs.size(), 0);
        TArray<int32_t> TypeDefInterfaceStartIndices(Context.TypeDefs.size(), 0);
        TArray<int32_t> TypeDefGenericArgStartIndices(Context.TypeDefs.size(), 0);
        // 版本 3 新增：字段类型索引池和字段偏移池的起始索引
        TArray<int32_t> TypeDefFieldTypeStartIndices(Context.TypeDefs.size(), 0);
        TArray<int32_t> TypeDefFieldOffsetStartIndices(Context.TypeDefs.size(), 0);
        // 版本 4 新增：字段大小池和字段对齐池的起始索引
        TArray<int32_t> TypeDefFieldSizeStartIndices(Context.TypeDefs.size(), 0);
        TArray<int32_t> TypeDefFieldAlignmentStartIndices(Context.TypeDefs.size(), 0);

        // 为每个MethodDef记录其在参数类型池中的起始索引和异常表起始索引
        TArray<int32_t> MethodDefParamTypeStartIndices(Context.MethodDefs.size(), 0);
        TArray<int32_t> MethodDefExHandlerStartIndices(Context.MethodDefs.size(), 0);

        // 构建字段索引池、方法索引池、接口索引池、泛型参数池、字段类型索引池、字段偏移池
        for (size_t i = 0; i < Context.TypeDefs.size(); ++i)
        {
            const auto& TypeDef = Context.TypeDefs[i];

            TypeDefFieldStartIndices[i] = static_cast<int32_t>(FieldIndexPool.size());
            for (int32_t FieldIdx : TypeDef.FieldIndices)
            {
                FieldIndexPool.push_back(FieldIdx);
            }

            TypeDefMethodStartIndices[i] = static_cast<int32_t>(MethodIndexPool.size());
            for (int32_t MethodIdx : TypeDef.MethodIndices)
            {
                MethodIndexPool.push_back(MethodIdx);
            }

            TypeDefInterfaceStartIndices[i] = static_cast<int32_t>(InterfaceIndexPool.size());
            for (int32_t InterfaceIdx : TypeDef.InterfaceIndices)
            {
                InterfaceIndexPool.push_back(InterfaceIdx);
            }

            TypeDefGenericArgStartIndices[i] = static_cast<int32_t>(GenericArgPool.size());
            for (int32_t GenericArgIdx : TypeDef.GenericArgIndices)
            {
                GenericArgPool.push_back(GenericArgIdx);
            }

            // 版本 3 新增：构建字段类型索引池
            // FieldTypeIndices 应与 FieldIndices 一一对应，若不足则用 -1 填充
            TypeDefFieldTypeStartIndices[i] = static_cast<int32_t>(FieldTypePool.size());
            int32_t FieldTypeCount = static_cast<int32_t>(TypeDef.FieldTypeIndices.size());
            int32_t FieldCount = static_cast<int32_t>(TypeDef.FieldIndices.size());
            for (int32_t j = 0; j < FieldCount; ++j)
            {
                if (j < FieldTypeCount)
                {
                    FieldTypePool.push_back(TypeDef.FieldTypeIndices[j]);
                }
                else
                {
                    // 字段类型索引缺失时用 -1 填充，运行时按未知类型处理
                    FieldTypePool.push_back(-1);
                }
            }

            // 版本 3 新增：构建字段偏移池
            // FieldOffsets 应与 FieldIndices 一一对应，若不足则用 0 填充
            TypeDefFieldOffsetStartIndices[i] = static_cast<int32_t>(FieldOffsetPool.size());
            int32_t FieldOffsetCount = static_cast<int32_t>(TypeDef.FieldOffsets.size());
            for (int32_t j = 0; j < FieldCount; ++j)
            {
                if (j < FieldOffsetCount)
                {
                    FieldOffsetPool.push_back(TypeDef.FieldOffsets[j]);
                }
                else
                {
                    // 字段偏移缺失时用 0 填充
                    FieldOffsetPool.push_back(0);
                }
            }

            // 版本 4 新增：构建字段大小池和对齐池
            // 通过 FieldIndices 索引到 Context.FieldDefs 获取每个字段的 Size 和 Alignment
            // 与 FieldIndices 一一对应，若字段索引越界则用默认值填充
            TypeDefFieldSizeStartIndices[i] = static_cast<int32_t>(FieldSizePool.size());
            TypeDefFieldAlignmentStartIndices[i] = static_cast<int32_t>(FieldAlignmentPool.size());
            for (int32_t j = 0; j < FieldCount; ++j)
            {
                int32_t FieldIdx = TypeDef.FieldIndices[j];
                if (FieldIdx >= 0 && FieldIdx < static_cast<int32_t>(Context.FieldDefs.size()))
                {
                    const auto& FieldDef = Context.FieldDefs[FieldIdx];
                    FieldSizePool.push_back(FieldDef.Size);
                    FieldAlignmentPool.push_back(FieldDef.Alignment);
                }
                else
                {
                    // 字段索引越界时用指针大小作为默认值
                    FieldSizePool.push_back(static_cast<int32_t>(sizeof(void*)));
                    FieldAlignmentPool.push_back(static_cast<int32_t>(sizeof(void*)));
                }
            }

            // 构建泛型信息（仅对有泛型参数的类型）
            if (!TypeDef.GenericArgIndices.empty())
            {
                FIrpSerializedGenericInfo GenericInfo;
                GenericInfo.GenericTypeIndex = TypeDef.TypeIndex;
                GenericInfo.Arity = static_cast<int32_t>(TypeDef.GenericArgIndices.size());
                GenericInfo.ArgStartIndex = TypeDefGenericArgStartIndices[i];
                GenericInfos.push_back(GenericInfo);
            }
        }

        // 构建参数类型池和全局异常表 
        // 需要为每个方法构建字节偏移表以转换异常处理器偏移 
        // 首先建立方法索引到IrMethod的映射 
        TMap<int32_t, const FIrpMethod*> MethodIndexToIrMethod;
        for (const auto& IrMethod : Context.IrMethods)
        {
            MethodIndexToIrMethod[IrMethod.MethodDefIndex] = &IrMethod;
        }

        for (size_t i = 0; i < Context.MethodDefs.size(); ++i)
        {
            const auto& MethodDef = Context.MethodDefs[i];

            MethodDefParamTypeStartIndices[i] = static_cast<int32_t>(ParamTypePool.size());
            for (int32_t ParamTypeIdx : MethodDef.ParameterTypeIndices)
            {
                ParamTypePool.push_back(ParamTypeIdx);
            }

            MethodDefExHandlerStartIndices[i] = static_cast<int32_t>(GlobalExHandlers.size());

            // 转换异常处理器偏移（指令索引→字节偏移）
            // 字节偏移需要包含方法体头部大小，使偏移相对于方法体起始位置
            if (!MethodDef.ExHandlers.empty())
            {
                // 查找对应的IR方法体以构建字节偏移表
                TArray<int32_t> ByteOffsetTable;
                auto It = MethodIndexToIrMethod.find(MethodDef.MethodIndex);
                if (It != MethodIndexToIrMethod.end())
                {
                    // 计算方法体头部大小：22 + LocalCount + ParamCount
                    const FIrpMethod* IrMethod = It->second;
                    int32_t MethodHeaderSize = 22 + IrMethod->LocalCount + IrMethod->ParamCount;
                    BuildInstrByteOffsetTable(*IrMethod, ByteOffsetTable, MethodHeaderSize);
                }

                for (const auto& ExHandler : MethodDef.ExHandlers)
                {
                    FIrpSerializedExHandler SerializedExHandler;
                    // 将指令索引转换为字节偏移 
                    if (!ByteOffsetTable.empty())
                    {
                        SerializedExHandler.TryStart =
                            (ExHandler.TryStart >= 0 && ExHandler.TryStart < static_cast<int32_t>(ByteOffsetTable.size()))
                            ? ByteOffsetTable[ExHandler.TryStart] : ExHandler.TryStart;
                        SerializedExHandler.TryEnd =
                            (ExHandler.TryEnd >= 0 && ExHandler.TryEnd < static_cast<int32_t>(ByteOffsetTable.size()))
                            ? ByteOffsetTable[ExHandler.TryEnd] : ExHandler.TryEnd;
                        SerializedExHandler.HandlerStart =
                            (ExHandler.HandlerStart >= 0 && ExHandler.HandlerStart < static_cast<int32_t>(ByteOffsetTable.size()))
                            ? ByteOffsetTable[ExHandler.HandlerStart] : ExHandler.HandlerStart;
                        SerializedExHandler.HandlerEnd =
                            (ExHandler.HandlerEnd >= 0 && ExHandler.HandlerEnd < static_cast<int32_t>(ByteOffsetTable.size()))
                            ? ByteOffsetTable[ExHandler.HandlerEnd] : ExHandler.HandlerEnd;
                        SerializedExHandler.FilterStart =
                            (ExHandler.FilterStart >= 0 && ExHandler.FilterStart < static_cast<int32_t>(ByteOffsetTable.size()))
                            ? ByteOffsetTable[ExHandler.FilterStart] : ExHandler.FilterStart;
                    }
                    else
                    {
                        // 无字节偏移表时直接使用原始值（可能已经是字节偏移） 
                        SerializedExHandler.TryStart = ExHandler.TryStart;
                        SerializedExHandler.TryEnd = ExHandler.TryEnd;
                        SerializedExHandler.HandlerStart = ExHandler.HandlerStart;
                        SerializedExHandler.HandlerEnd = ExHandler.HandlerEnd;
                        SerializedExHandler.FilterStart = ExHandler.FilterStart;
                    }
                    SerializedExHandler.CatchTypeIndex = ExHandler.CatchTypeIndex;
                    SerializedExHandler.HandlerKind = ExHandler.HandlerKind;
                    GlobalExHandlers.push_back(SerializedExHandler);
                }
            }
        }

        // ===== 第二遍：构建序列化结构体 =====

        // 构建FIrpSerializedTypeDef数组
        TArray<FIrpSerializedTypeDef> SerializedTypeDefs;
        SerializedTypeDefs.reserve(Context.TypeDefs.size());
        for (size_t i = 0; i < Context.TypeDefs.size(); ++i)
        {
            const auto& TypeDef = Context.TypeDefs[i];
            FIrpSerializedTypeDef Serialized;
            Serialized.NameStringRef = TypeDef.NameStringRef;
            Serialized.NamespaceStringRef = TypeDef.NamespaceStringRef;
            Serialized.ParentTypeIndex = TypeDef.ParentTypeIndex;
            Serialized.OuterTypeIndex = TypeDef.OuterTypeIndex;
            Serialized.FieldStartIndex = TypeDefFieldStartIndices[i];
            Serialized.FieldCount = static_cast<int32_t>(TypeDef.FieldIndices.size());
            Serialized.MethodStartIndex = TypeDefMethodStartIndices[i];
            Serialized.MethodCount = static_cast<int32_t>(TypeDef.MethodIndices.size());
            Serialized.InterfaceStartIndex = TypeDefInterfaceStartIndices[i];
            Serialized.InterfaceCount = static_cast<int32_t>(TypeDef.InterfaceIndices.size());
            Serialized.GenericArgStartIndex = TypeDefGenericArgStartIndices[i];
            Serialized.GenericArgCount = static_cast<int32_t>(TypeDef.GenericArgIndices.size());
            Serialized.InstanceSize = TypeDef.InstanceSize;
            Serialized.Alignment = TypeDef.Alignment;
            Serialized.Flags = TypeDef.Flags;
            Serialized.VirtualMethodCount = TypeDef.VirtualMethodCount;
            // 版本 3 新增：字段类型索引池和字段偏移池起始索引
            Serialized.FieldTypeStartIndex = TypeDefFieldTypeStartIndices[i];
            Serialized.FieldOffsetStartIndex = TypeDefFieldOffsetStartIndices[i];
            // 版本 4 新增：字段大小池和字段对齐池起始索引
            Serialized.FieldSizeStartIndex = TypeDefFieldSizeStartIndices[i];
            Serialized.FieldAlignmentStartIndex = TypeDefFieldAlignmentStartIndices[i];
            // 版本 4 新增：StructLayout 布局信息
            Serialized.PackSize = TypeDef.PackSize;
            Serialized.ClassSize = TypeDef.ClassSize;
            Serialized.LayoutKind = static_cast<uint8_t>(TypeDef.LayoutKind);
            // 位域赋值
            Serialized.bIsValueType = TypeDef.bIsValueType ? 1 : 0;
            Serialized.bIsAbstract = TypeDef.bIsAbstract ? 1 : 0;
            Serialized.bIsInterface = TypeDef.bIsInterface ? 1 : 0;
            Serialized.bIsSealed = TypeDef.bIsSealed ? 1 : 0;
            Serialized.bIsEnum = TypeDef.bIsEnum ? 1 : 0;
            Serialized.bIsDelegate = TypeDef.bIsDelegate ? 1 : 0;
            Serialized.bIsDheHotUpdate = TypeDef.bIsDheHotUpdate ? 1 : 0;
            // 版本 3 新增：HFA 信息
            Serialized.bIsHfa = TypeDef.bIsHfa ? 1 : 0;
            Serialized.HfaElementType = static_cast<uint8_t>(TypeDef.HfaElementType);
            Serialized.HfaElementCount = TypeDef.HfaElementCount;
            // 版本 4 注：原 HfaPadding 位域已替换为 LayoutKind，上方已赋值
            SerializedTypeDefs.push_back(Serialized);
        }

        // 构建FIrpSerializedMethodDef数组
        TArray<FIrpSerializedMethodDef> SerializedMethodDefs;
        SerializedMethodDefs.reserve(Context.MethodDefs.size());
        for (size_t i = 0; i < Context.MethodDefs.size(); ++i)
        {
            const auto& MethodDef = Context.MethodDefs[i];
            FIrpSerializedMethodDef Serialized;
            Serialized.NameStringRef = MethodDef.NameStringRef;
            Serialized.DeclaringTypeIndex = MethodDef.DeclaringTypeIndex;
            Serialized.ReturnTypeIndex = MethodDef.ReturnTypeIndex;
            Serialized.ParamTypeStartIndex = MethodDefParamTypeStartIndices[i];
            Serialized.ParamCount = MethodDef.ParamCount;

            // 从MethodCodeInfoMap获取IR代码偏移和大小
            auto CodeInfoIt = MethodCodeInfoMap.find(MethodDef.MethodIndex);
            if (CodeInfoIt != MethodCodeInfoMap.end())
            {
                Serialized.IrCodeOffset = CodeInfoIt->second.IrCodeOffset;
                Serialized.IrCodeSize = CodeInfoIt->second.IrCodeSize;
            }
            else
            {
                // AOT方法或无IR代码的方法
                Serialized.IrCodeOffset = -1;
                Serialized.IrCodeSize = 0;
            }

            Serialized.LocalCount = MethodDef.LocalCount;
            Serialized.RegCount = MethodDef.RegCount;
            Serialized.Slot = MethodDef.Slot;
            Serialized.Flags = MethodDef.Flags;
            Serialized.ExHandlerStartIndex = MethodDefExHandlerStartIndices[i];
            Serialized.ExHandlerCount = static_cast<int32_t>(MethodDef.ExHandlers.size());
            // 版本 3 新增：返回类型大小和变参标志
            Serialized.ReturnTypeSize = MethodDef.ReturnTypeSize;
            // 位域赋值
            Serialized.bIsDheReplaced = MethodDef.bIsDheReplaced ? 1 : 0;
            Serialized.bIsDheAdded = MethodDef.bIsDheAdded ? 1 : 0;
            Serialized.bIsVarArg = MethodDef.bIsVarArg ? 1 : 0;
            Serialized.DhePadding = 0;
            SerializedMethodDefs.push_back(Serialized);
        }

        // 构建FIrpSerializedFieldDef数组 
        TArray<FIrpSerializedFieldDef> SerializedFieldDefs;
        SerializedFieldDefs.reserve(Context.FieldDefs.size());
        for (const auto& FieldDef : Context.FieldDefs)
        {
            FIrpSerializedFieldDef Serialized;
            Serialized.NameStringRef = FieldDef.NameStringRef;
            Serialized.DeclaringTypeIndex = FieldDef.DeclaringTypeIndex;
            Serialized.FieldTypeIndex = FieldDef.FieldTypeIndex;
            Serialized.Offset = FieldDef.Offset;
            Serialized.Flags = FieldDef.Flags;
            // 版本 4 新增：字段大小和对齐要求
            Serialized.Size = FieldDef.Size;
            Serialized.Alignment = FieldDef.Alignment;
            SerializedFieldDefs.push_back(Serialized);
        }

        // 构建FIrpSerializedAotMethodRef数组 
        TArray<FIrpSerializedAotMethodRef> SerializedAotMethodRefs;
        SerializedAotMethodRefs.reserve(Context.AotMethodRefs.size());
        for (const auto& AotRef : Context.AotMethodRefs)
        {
            FIrpSerializedAotMethodRef Serialized;
            Serialized.MethodNameStringRef = AotRef.MethodNameStringRef;
            Serialized.TypeNameStringRef = AotRef.TypeNameStringRef;
            Serialized.TypeNamespaceStringRef = AotRef.TypeNamespaceStringRef;
            Serialized.MethodSignatureRef = AotRef.MethodSignatureRef;
            Serialized.MethodToken = AotRef.MethodToken;
            Serialized.bIsVirtual = AotRef.bIsVirtual ? 1 : 0;
            Serialized.bIsStatic = AotRef.bIsStatic ? 1 : 0;
            Serialized.AotPadding[0] = 0;
            Serialized.AotPadding[1] = 0;
            SerializedAotMethodRefs.push_back(Serialized);
        }

        // ===== 第三遍：计算偏移并写入缓冲区 =====

        // 计算元数据段头大小
        // 版本 3：20个uint32_t字段 = 80字节
        // 版本 4 新增 FieldSizePool/FieldAlignmentPool 各 2 个字段 = 4 个 uint32_t = 16字节
        // 版本 4 总计：24 个 uint32_t = 96 字节
        uint32_t SectionHeaderSize = 24 * 4;

        // 各子段起始偏移（相对于元数据段起始）
        uint32_t TypeDefsOffset = SectionHeaderSize;
        uint32_t TypeDefsSize = static_cast<uint32_t>(SerializedTypeDefs.size()) *
            // 版本 4 每个FIrpSerializedTypeDef的序列化大小（逐字段写入，非sizeof）
            // 16个int32/uint32 = 64字节
            // + FieldTypeStartIndex(4) + FieldOffsetStartIndex(4) = 8字节（版本 3 新增）
            // + FieldSizeStartIndex(4) + FieldAlignmentStartIndex(4) + PackSize(4) + ClassSize(4) = 16字节（版本 4 新增）
            // + 位域字节1(1) + 位域字节2(1) = 2字节
            // Total = 64 + 8 + 16 + 2 = 90
            90;
        uint32_t MethodDefsOffset = TypeDefsOffset + TypeDefsSize;
        uint32_t MethodDefsSize = static_cast<uint32_t>(SerializedMethodDefs.size()) *
            // 版本 3 每个FIrpSerializedMethodDef的序列化大小
            // NameStringRef(4)+DeclaringTypeIndex(4)+ReturnTypeIndex(4)+ParamTypeStartIndex(4)+
            // ParamCount(4)+IrCodeOffset(4)+IrCodeSize(4)+LocalCount(4)+RegCount(4) = 36
            // Slot(2)+Flags(2) = 4
            // ExHandlerStartIndex(4)+ExHandlerCount(4) = 8
            // ReturnTypeSize(4) = 4（版本 3 新增）
            // DheFlagsByte(1) = 1
            // Total = 36+4+8+4+1 = 53
            53;
        uint32_t FieldDefsOffset = MethodDefsOffset + MethodDefsSize;
        uint32_t FieldDefsSize = static_cast<uint32_t>(SerializedFieldDefs.size()) *
            // 版本 4 每个FIrpSerializedFieldDef的序列化大小
            // NameStringRef(4)+DeclaringTypeIndex(4)+FieldTypeIndex(4)+Offset(4)+Flags(4) = 20
            // Size(4)+Alignment(4) = 8（版本 4 新增）
            // Total = 20 + 8 = 28
            28;
        uint32_t ExTablesOffset = FieldDefsOffset + FieldDefsSize;
        uint32_t ExTablesSize = static_cast<uint32_t>(GlobalExHandlers.size()) *
            // TryStart(4)+TryEnd(4)+HandlerStart(4)+HandlerEnd(4)+FilterStart(4)+
            // CatchTypeIndex(4)+HandlerKind(1) = 25
            25;
        uint32_t GenericInfosOffset = ExTablesOffset + ExTablesSize;
        uint32_t GenericInfosSize = static_cast<uint32_t>(GenericInfos.size()) *
            // GenericTypeIndex(4)+Arity(4)+ArgStartIndex(4) = 12
            12;
        uint32_t AotMethodsOffset = GenericInfosOffset + GenericInfosSize;
        uint32_t AotMethodsSize = static_cast<uint32_t>(SerializedAotMethodRefs.size()) *
            // MethodNameStringRef(4)+TypeNameStringRef(4)+TypeNamespaceStringRef(4)+
            // MethodSignatureRef(4)+MethodToken(4)+bIsVirtual(1)+bIsStatic(1)+Padding(2) = 24
            24;

        // 变长索引池偏移
        uint32_t FieldIndexPoolOffset = AotMethodsOffset + AotMethodsSize;
        uint32_t FieldIndexPoolCount = static_cast<uint32_t>(FieldIndexPool.size());
        uint32_t MethodIndexPoolOffset = FieldIndexPoolOffset + FieldIndexPoolCount * 4;
        uint32_t MethodIndexPoolCount = static_cast<uint32_t>(MethodIndexPool.size());
        uint32_t InterfaceIndexPoolOffset = MethodIndexPoolOffset + MethodIndexPoolCount * 4;
        uint32_t InterfaceIndexPoolCount = static_cast<uint32_t>(InterfaceIndexPool.size());
        uint32_t GenericArgPoolOffset = InterfaceIndexPoolOffset + InterfaceIndexPoolCount * 4;
        uint32_t GenericArgPoolCount = static_cast<uint32_t>(GenericArgPool.size());
        uint32_t ParamTypePoolOffset = GenericArgPoolOffset + GenericArgPoolCount * 4;
        uint32_t ParamTypePoolCount = static_cast<uint32_t>(ParamTypePool.size());
        // 版本 3 新增：字段类型索引池和字段偏移池偏移
        uint32_t FieldTypePoolOffset = ParamTypePoolOffset + ParamTypePoolCount * 4;
        uint32_t FieldTypePoolCount = static_cast<uint32_t>(FieldTypePool.size());
        uint32_t FieldOffsetPoolOffset = FieldTypePoolOffset + FieldTypePoolCount * 4;
        uint32_t FieldOffsetPoolCount = static_cast<uint32_t>(FieldOffsetPool.size());
        // 版本 4 新增：字段大小池和字段对齐池偏移
        uint32_t FieldSizePoolOffset = FieldOffsetPoolOffset + FieldOffsetPoolCount * 4;
        uint32_t FieldSizePoolCount = static_cast<uint32_t>(FieldSizePool.size());
        uint32_t FieldAlignmentPoolOffset = FieldSizePoolOffset + FieldSizePoolCount * 4;
        uint32_t FieldAlignmentPoolCount = static_cast<uint32_t>(FieldAlignmentPool.size());

        // 构建元数据段头
        FIrpMetadataSectionHeader SectionHeader;
        SectionHeader.TypeDefsOffset = TypeDefsOffset;
        SectionHeader.MethodDefsOffset = MethodDefsOffset;
        SectionHeader.FieldDefsOffset = FieldDefsOffset;
        SectionHeader.ExTablesOffset = ExTablesOffset;
        SectionHeader.GenericInfosOffset = GenericInfosOffset;
        SectionHeader.AotMethodsOffset = AotMethodsOffset;
        SectionHeader.FieldIndexPoolOffset = FieldIndexPoolOffset;
        SectionHeader.FieldIndexPoolCount = FieldIndexPoolCount;
        SectionHeader.MethodIndexPoolOffset = MethodIndexPoolOffset;
        SectionHeader.MethodIndexPoolCount = MethodIndexPoolCount;
        SectionHeader.InterfaceIndexPoolOffset = InterfaceIndexPoolOffset;
        SectionHeader.InterfaceIndexPoolCount = InterfaceIndexPoolCount;
        SectionHeader.GenericArgPoolOffset = GenericArgPoolOffset;
        SectionHeader.GenericArgPoolCount = GenericArgPoolCount;
        SectionHeader.ParamTypePoolOffset = ParamTypePoolOffset;
        SectionHeader.ParamTypePoolCount = ParamTypePoolCount;
        // 版本 3 新增：字段类型索引池和字段偏移池
        SectionHeader.FieldTypePoolOffset = FieldTypePoolOffset;
        SectionHeader.FieldTypePoolCount = FieldTypePoolCount;
        SectionHeader.FieldOffsetPoolOffset = FieldOffsetPoolOffset;
        SectionHeader.FieldOffsetPoolCount = FieldOffsetPoolCount;
        // 版本 4 新增：字段大小池和字段对齐池
        SectionHeader.FieldSizePoolOffset = FieldSizePoolOffset;
        SectionHeader.FieldSizePoolCount = FieldSizePoolCount;
        SectionHeader.FieldAlignmentPoolOffset = FieldAlignmentPoolOffset;
        SectionHeader.FieldAlignmentPoolCount = FieldAlignmentPoolCount;

        // ===== 写入缓冲区 =====

        // 写入元数据段头（逐字段写入以确保一致性，版本 4 共 24 个 uint32_t）
        WriteUint32(SectionHeader.TypeDefsOffset, OutBuffer);
        WriteUint32(SectionHeader.MethodDefsOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldDefsOffset, OutBuffer);
        WriteUint32(SectionHeader.ExTablesOffset, OutBuffer);
        WriteUint32(SectionHeader.GenericInfosOffset, OutBuffer);
        WriteUint32(SectionHeader.AotMethodsOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldIndexPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldIndexPoolCount, OutBuffer);
        WriteUint32(SectionHeader.MethodIndexPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.MethodIndexPoolCount, OutBuffer);
        WriteUint32(SectionHeader.InterfaceIndexPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.InterfaceIndexPoolCount, OutBuffer);
        WriteUint32(SectionHeader.GenericArgPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.GenericArgPoolCount, OutBuffer);
        WriteUint32(SectionHeader.ParamTypePoolOffset, OutBuffer);
        WriteUint32(SectionHeader.ParamTypePoolCount, OutBuffer);
        // 版本 3 新增：字段类型索引池和字段偏移池
        WriteUint32(SectionHeader.FieldTypePoolOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldTypePoolCount, OutBuffer);
        WriteUint32(SectionHeader.FieldOffsetPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldOffsetPoolCount, OutBuffer);
        // 版本 4 新增：字段大小池和字段对齐池
        WriteUint32(SectionHeader.FieldSizePoolOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldSizePoolCount, OutBuffer);
        WriteUint32(SectionHeader.FieldAlignmentPoolOffset, OutBuffer);
        WriteUint32(SectionHeader.FieldAlignmentPoolCount, OutBuffer);

        // 写入类型定义数组
        for (const auto& TypeDef : SerializedTypeDefs)
        {
            WriteSerializedTypeDef(TypeDef, OutBuffer);
        }

        // 写入方法定义数组
        for (const auto& MethodDef : SerializedMethodDefs)
        {
            WriteSerializedMethodDef(MethodDef, OutBuffer);
        }

        // 写入字段定义数组
        for (const auto& FieldDef : SerializedFieldDefs)
        {
            WriteSerializedFieldDef(FieldDef, OutBuffer);
        }

        // 写入异常处理表
        for (const auto& ExHandler : GlobalExHandlers)
        {
            WriteSerializedExHandler(ExHandler, OutBuffer);
        }

        // 写入泛型信息数组
        for (const auto& GenericInfo : GenericInfos)
        {
            WriteSerializedGenericInfo(GenericInfo, OutBuffer);
        }

        // 写入AOT方法引用数组
        for (const auto& AotMethodRef : SerializedAotMethodRefs)
        {
            WriteSerializedAotMethodRef(AotMethodRef, OutBuffer);
        }

        // 写入变长索引池
        for (int32_t Index : FieldIndexPool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : MethodIndexPool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : InterfaceIndexPool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : GenericArgPool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : ParamTypePool)
        {
            WriteInt32(Index, OutBuffer);
        }
        // 版本 3 新增：写入字段类型索引池和字段偏移池
        for (int32_t Index : FieldTypePool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : FieldOffsetPool)
        {
            WriteInt32(Index, OutBuffer);
        }
        // 版本 4 新增：写入字段大小池和字段对齐池
        for (int32_t Index : FieldSizePool)
        {
            WriteInt32(Index, OutBuffer);
        }
        for (int32_t Index : FieldAlignmentPool)
        {
            WriteInt32(Index, OutBuffer);
        }

        return true;
    }

    bool FIrSerializer::SerializeStringTable(const FIrpCompileContext& Context,
        TArray<uint8_t>& OutBuffer)
    {
        uint32_t StringCount = static_cast<uint32_t>(Context.StringTable.size());

        // 写入字符串数量 
        WriteUint32(StringCount, OutBuffer);

        if (StringCount == 0)
        {
            return true;
        }

        // 计算每个字符串的偏移（相对于字符串数据区起始） 
        TArray<uint32_t> StringOffsets(StringCount, 0);
        uint32_t CurrentOffset = 0;
        for (uint32_t i = 0; i < StringCount; ++i)
        {
            StringOffsets[i] = CurrentOffset;
            // 字符串数据包含末尾的\0终止符 
            CurrentOffset += static_cast<uint32_t>(Context.StringTable[i].size()) + 1;
        }

        // 写入字符串偏移数组 
        for (uint32_t i = 0; i < StringCount; ++i)
        {
            WriteUint32(StringOffsets[i], OutBuffer);
        }

        // 写入字符串数据（每个字符串带\0终止符） 
        for (uint32_t i = 0; i < StringCount; ++i)
        {
            const FString& Str = Context.StringTable[i];
            WriteBytes(Str.c_str(), Str.size() + 1, OutBuffer);
        }

        return true;
    }

} // namespace ir2cpp
