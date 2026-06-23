#include "ir2cpp_runtime/IrDeserializer.h"
#include <cstring>

namespace ir2cpp_runtime
{

    // ============================================================
    // 小端序读取辅助函数
    // ============================================================

    /** 从数据中读取int8_t */
    static int8_t ReadInt8(const uint8_t* Data, size_t& Pos)
    {
        int8_t Val = static_cast<int8_t>(Data[Pos]);
        Pos += sizeof(int8_t);
        return Val;
    }

    /** 从数据中读取uint8_t */
    static uint8_t ReadUInt8(const uint8_t* Data, size_t& Pos)
    {
        uint8_t Val = Data[Pos];
        Pos += sizeof(uint8_t);
        return Val;
    }

    /** 从数据中读取int16_t（小端序） */
    static int16_t ReadInt16(const uint8_t* Data, size_t& Pos)
    {
        int16_t Val = static_cast<int16_t>(
            static_cast<uint16_t>(Data[Pos]) |
            (static_cast<uint16_t>(Data[Pos + 1]) << 8)
        );
        Pos += sizeof(int16_t);
        return Val;
    }

    /** 从数据中读取uint16_t（小端序） */
    static uint16_t ReadUInt16(const uint8_t* Data, size_t& Pos)
    {
        uint16_t Val = static_cast<uint16_t>(Data[Pos]) |
            (static_cast<uint16_t>(Data[Pos + 1]) << 8);
        Pos += sizeof(uint16_t);
        return Val;
    }

    /** 从数据中读取int32_t（小端序） */
    static int32_t ReadInt32(const uint8_t* Data, size_t& Pos)
    {
        int32_t Val = static_cast<int32_t>(
            static_cast<uint32_t>(Data[Pos]) |
            (static_cast<uint32_t>(Data[Pos + 1]) << 8) |
            (static_cast<uint32_t>(Data[Pos + 2]) << 16) |
            (static_cast<uint32_t>(Data[Pos + 3]) << 24)
        );
        Pos += sizeof(int32_t);
        return Val;
    }

    /** 从数据中读取uint32_t（小端序） */
    static uint32_t ReadUInt32(const uint8_t* Data, size_t& Pos)
    {
        uint32_t Val = static_cast<uint32_t>(Data[Pos]) |
            (static_cast<uint32_t>(Data[Pos + 1]) << 8) |
            (static_cast<uint32_t>(Data[Pos + 2]) << 16) |
            (static_cast<uint32_t>(Data[Pos + 3]) << 24);
        Pos += sizeof(uint32_t);
        return Val;
    }

    /** 从数据中读取int64_t（小端序） */
    static int64_t ReadInt64(const uint8_t* Data, size_t& Pos)
    {
        int64_t Val = 0;
        for (int i = 0; i < 8; ++i)
        {
            Val |= static_cast<int64_t>(static_cast<uint64_t>(Data[Pos + i]) << (i * 8));
        }
        Pos += sizeof(int64_t);
        return Val;
    }

    /** 从数据中读取uint64_t（小端序） */
    static uint64_t ReadUInt64(const uint8_t* Data, size_t& Pos)
    {
        uint64_t Val = 0;
        for (int i = 0; i < 8; ++i)
        {
            Val |= static_cast<uint64_t>(Data[Pos + i]) << (i * 8);
        }
        Pos += sizeof(uint64_t);
        return Val;
    }

    /** 检查读取是否越界 */
    static bool CheckBounds(size_t Pos, size_t ReadSize, size_t DataSize)
    {
        return (Pos + ReadSize) <= DataSize;
    }

    // ============================================================
    // FIrDeserializer 公共方法
    // ============================================================

    bool FIrDeserializer::Deserialize(const TArray<uint8_t>& DllData, FIrRuntimeDllData& OutData)
    {
        // 清空输出数据
        OutData.Header.clear();
        OutData.TypeDefs.clear();
        OutData.MethodDefs.clear();
        OutData.FieldDefs.clear();
        OutData.ExHandlers.clear();
        OutData.GenericInfos.clear();
        OutData.AotMethodRefs.clear();
        OutData.StringTable.clear();
        OutData.IrCodeData.clear();
        OutData.TypeFieldIndices.clear();
        OutData.TypeMethodIndices.clear();
        OutData.TypeInterfaceIndices.clear();
        OutData.TypeGenericArgIndices.clear();
        OutData.MethodParameterTypeIndices.clear();
        // 版本 3 新增：清空字段类型索引和字段偏移数组
        OutData.TypeFieldTypeIndices.clear();
        OutData.TypeFieldOffsets.clear();
        // 版本 4 新增：清空字段大小和字段对齐数组
        OutData.TypeFieldSizes.clear();
        OutData.TypeFieldAlignments.clear();

        if (DllData.empty())
        {
            return false;
        }

        const uint8_t* Data = DllData.data();
        size_t DataSize = DllData.size();

        // 步骤1：解析文件头
        if (!ParseHeader(Data, DataSize, OutData))
        {
            return false;
        }

        const FIrpDllHeader& Header = OutData.Header[0];

        // 步骤2：解析元数据段
        if (!ParseMetadataSection(Data, DataSize, Header, OutData))
        {
            return false;
        }

        // 步骤3：解析IR代码段
        if (!ParseIrCodeSection(Data, DataSize, Header, OutData))
        {
            return false;
        }

        // 步骤4：解析字符串表段
        if (!ParseStringTableSection(Data, DataSize, Header, OutData))
        {
            return false;
        }

        return true;
    }

    // ============================================================
    // FIrDeserializer 私有方法 - ParseHeader
    // ============================================================

    bool FIrDeserializer::ParseHeader(const uint8_t* Data, size_t DataSize, FIrRuntimeDllData& OutData)
    {
        // 文件头大小检查
        size_t HeaderSize = sizeof(FIrpDllHeader);
        if (DataSize < HeaderSize)
        {
            return false;
        }

        size_t Pos = 0;

        FIrpDllHeader Header;
        Header.Magic = ReadUInt32(Data, Pos);
        Header.Version = ReadUInt32(Data, Pos);
        Header.AotSignatureHash = ReadUInt64(Data, Pos);
        Header.MetadataOffset = ReadUInt32(Data, Pos);
        Header.MetadataSize = ReadUInt32(Data, Pos);
        Header.IrCodeOffset = ReadUInt32(Data, Pos);
        Header.IrCodeSize = ReadUInt32(Data, Pos);
        Header.StringTableOffset = ReadUInt32(Data, Pos);
        Header.StringTableSize = ReadUInt32(Data, Pos);
        Header.TotalSize = ReadUInt32(Data, Pos);
        Header.TypeDefCount = ReadUInt32(Data, Pos);
        Header.MethodDefCount = ReadUInt32(Data, Pos);
        Header.FieldDefCount = ReadUInt32(Data, Pos);
        Header.ExTableCount = ReadUInt32(Data, Pos);
        Header.GenericInfoCount = ReadUInt32(Data, Pos);
        Header.AotMethodCount = ReadUInt32(Data, Pos);
        Header.DheFlag = ReadUInt32(Data, Pos);

        // 校验魔数
        if (Header.Magic != IR2CPP_DLL_MAGIC)
        {
            return false;
        }

        // 校验版本号（支持版本 2、3、4，版本 2 缺少 HFA/字段类型偏移池等新字段，版本 4 新增字段布局信息）
        if (Header.Version != 2 && Header.Version != 3 && Header.Version != 4)
        {
            return false;
        }

        // 校验文件总大小
        if (Header.TotalSize > DataSize)
        {
            return false;
        }

        OutData.Header.push_back(Header);
        return true;
    }

    // ============================================================
    // FIrDeserializer 私有方法 - ParseMetadataSection
    // ============================================================

    bool FIrDeserializer::ParseMetadataSection(const uint8_t* Data, size_t DataSize,
        const FIrpDllHeader& Header, FIrRuntimeDllData& OutData)
    {
        // 检查元数据段偏移和大小
        if (Header.MetadataOffset == 0 || Header.MetadataSize == 0)
        {
            return true; // 无元数据段
        }

        if (!CheckBounds(Header.MetadataOffset, Header.MetadataSize, DataSize))
        {
            return false;
        }

        // 元数据段基址
        size_t MetaBase = Header.MetadataOffset;

        // 版本号决定元数据段头字段数量
        // 版本 2：16 个 uint32_t 字段
        // 版本 3：20 个 uint32_t 字段（新增 FieldTypePool/FieldOffsetPool 各 2 个字段）
        // 版本 4：24 个 uint32_t 字段（新增 FieldSizePool/FieldAlignmentPool 各 2 个字段）
        uint32_t SectionHeaderFieldCount = 16;
        if (Header.Version >= 4)
        {
            SectionHeaderFieldCount = 24;
        }
        else if (Header.Version >= 3)
        {
            SectionHeaderFieldCount = 20;
        }

        // 步骤1：读取完整的元数据段头
        size_t MetaPos = MetaBase;

        if (!CheckBounds(MetaPos, SectionHeaderFieldCount * sizeof(uint32_t), DataSize))
        {
            return false;
        }

        FIrpMetadataSectionHeader MetaHeader;
        MetaHeader.TypeDefsOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.MethodDefsOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.FieldDefsOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.ExTablesOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.GenericInfosOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.AotMethodsOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.FieldIndexPoolOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.FieldIndexPoolCount = ReadUInt32(Data, MetaPos);
        MetaHeader.MethodIndexPoolOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.MethodIndexPoolCount = ReadUInt32(Data, MetaPos);
        MetaHeader.InterfaceIndexPoolOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.InterfaceIndexPoolCount = ReadUInt32(Data, MetaPos);
        MetaHeader.GenericArgPoolOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.GenericArgPoolCount = ReadUInt32(Data, MetaPos);
        MetaHeader.ParamTypePoolOffset = ReadUInt32(Data, MetaPos);
        MetaHeader.ParamTypePoolCount = ReadUInt32(Data, MetaPos);
        // 版本 3 新增：字段类型索引池和字段偏移池
        if (Header.Version >= 3)
        {
            MetaHeader.FieldTypePoolOffset = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldTypePoolCount = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldOffsetPoolOffset = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldOffsetPoolCount = ReadUInt32(Data, MetaPos);
        }
        else
        {
            // 版本 2 缺省值
            MetaHeader.FieldTypePoolOffset = 0;
            MetaHeader.FieldTypePoolCount = 0;
            MetaHeader.FieldOffsetPoolOffset = 0;
            MetaHeader.FieldOffsetPoolCount = 0;
        }
        // 版本 4 新增：字段大小池和字段对齐池
        if (Header.Version >= 4)
        {
            MetaHeader.FieldSizePoolOffset = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldSizePoolCount = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldAlignmentPoolOffset = ReadUInt32(Data, MetaPos);
            MetaHeader.FieldAlignmentPoolCount = ReadUInt32(Data, MetaPos);
        }
        else
        {
            // 版本 2/3 缺省值
            MetaHeader.FieldSizePoolOffset = 0;
            MetaHeader.FieldSizePoolCount = 0;
            MetaHeader.FieldAlignmentPoolOffset = 0;
            MetaHeader.FieldAlignmentPoolCount = 0;
        }

        // TypeDef 记录大小：版本 2 = 65 字节，版本 3 = 74 字节，版本 4 = 90 字节
        size_t TypeDefRecordSize = 65;
        if (Header.Version >= 4)
        {
            TypeDefRecordSize = 90;
        }
        else if (Header.Version >= 3)
        {
            TypeDefRecordSize = 74;
        }
        // MethodDef 记录大小：版本 2 = 49 字节，版本 3 = 53 字节
        size_t MethodDefRecordSize = (Header.Version >= 3) ? 53 : 49;
        // FieldDef 记录大小：版本 2/3 = 20 字节，版本 4 = 28 字节
        size_t FieldDefRecordSize = (Header.Version >= 4) ? 28 : 20;

        // 步骤2：解析类型定义（固定记录，无内联变长数组）
        if (Header.TypeDefCount > 0)
        {
            size_t TypeDefPos = MetaBase + MetaHeader.TypeDefsOffset;
            OutData.TypeDefs.reserve(Header.TypeDefCount);

            for (uint32_t i = 0; i < Header.TypeDefCount; ++i)
            {
                if (!CheckBounds(TypeDefPos, TypeDefRecordSize, DataSize))
                {
                    return false;
                }

                FIrpSerializedTypeDef TypeDef;

                // 读取固定字段（16个int32/uint32）
                TypeDef.NameStringRef = ReadInt32(Data, TypeDefPos);
                TypeDef.NamespaceStringRef = ReadInt32(Data, TypeDefPos);
                TypeDef.ParentTypeIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.OuterTypeIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.FieldStartIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.FieldCount = ReadInt32(Data, TypeDefPos);
                TypeDef.MethodStartIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.MethodCount = ReadInt32(Data, TypeDefPos);
                TypeDef.InterfaceStartIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.InterfaceCount = ReadInt32(Data, TypeDefPos);
                TypeDef.GenericArgStartIndex = ReadInt32(Data, TypeDefPos);
                TypeDef.GenericArgCount = ReadInt32(Data, TypeDefPos);
                TypeDef.InstanceSize = ReadInt32(Data, TypeDefPos);
                TypeDef.Alignment = ReadInt32(Data, TypeDefPos);
                TypeDef.Flags = ReadUInt32(Data, TypeDefPos);
                TypeDef.VirtualMethodCount = ReadInt32(Data, TypeDefPos);

                // 版本 3 新增：字段类型索引池起始索引和字段偏移池起始索引
                if (Header.Version >= 3)
                {
                    TypeDef.FieldTypeStartIndex = ReadInt32(Data, TypeDefPos);
                    TypeDef.FieldOffsetStartIndex = ReadInt32(Data, TypeDefPos);
                }
                else
                {
                    // 版本 2 缺省值：-1 表示无字段类型/偏移信息
                    TypeDef.FieldTypeStartIndex = -1;
                    TypeDef.FieldOffsetStartIndex = -1;
                }

                // 版本 4 新增：字段大小池起始索引、字段对齐池起始索引、StructLayout 布局信息
                if (Header.Version >= 4)
                {
                    TypeDef.FieldSizeStartIndex = ReadInt32(Data, TypeDefPos);
                    TypeDef.FieldAlignmentStartIndex = ReadInt32(Data, TypeDefPos);
                    TypeDef.PackSize = ReadInt32(Data, TypeDefPos);
                    TypeDef.ClassSize = ReadInt32(Data, TypeDefPos);
                }
                else
                {
                    // 版本 2/3 缺省值：-1 表示无字段大小/对齐信息，布局信息为默认值
                    TypeDef.FieldSizeStartIndex = -1;
                    TypeDef.FieldAlignmentStartIndex = -1;
                    TypeDef.PackSize = 0;
                    TypeDef.ClassSize = 0;
                }

                // 读取位域字节 1
                uint8_t Bitfield1 = ReadUInt8(Data, TypeDefPos);
                TypeDef.bIsValueType = (Bitfield1 >> 0) & 0x01;
                TypeDef.bIsAbstract = (Bitfield1 >> 1) & 0x01;
                TypeDef.bIsInterface = (Bitfield1 >> 2) & 0x01;
                TypeDef.bIsSealed = (Bitfield1 >> 3) & 0x01;
                TypeDef.bIsEnum = (Bitfield1 >> 4) & 0x01;
                TypeDef.bIsDelegate = (Bitfield1 >> 5) & 0x01;
                TypeDef.bIsDheHotUpdate = (Bitfield1 >> 6) & 0x01;
                // 版本 3 新增：bIsHfa 位于位域字节 1 的 bit 7
                if (Header.Version >= 3)
                {
                    TypeDef.bIsHfa = (Bitfield1 >> 7) & 0x01;
                }
                else
                {
                    TypeDef.bIsHfa = 0;
                }

                // 版本 3 新增：读取位域字节 2（HFA 详细信息）
                if (Header.Version >= 3)
                {
                    uint8_t Bitfield2 = ReadUInt8(Data, TypeDefPos);
                    TypeDef.HfaElementType = (Bitfield2 >> 0) & 0x03;
                    TypeDef.HfaElementCount = (Bitfield2 >> 2) & 0x07;
                    // 版本 4 新增：原 HfaPadding 位域已替换为 LayoutKind
                    if (Header.Version >= 4)
                    {
                        TypeDef.LayoutKind = (Bitfield2 >> 5) & 0x07;
                    }
                    else
                    {
                        // 版本 3 缺省值：默认 Sequential 布局
                        TypeDef.LayoutKind = 0;
                    }
                }
                else
                {
                    // 版本 2 缺省值：无 HFA 信息
                    TypeDef.HfaElementType = 0;
                    TypeDef.HfaElementCount = 0;
                    TypeDef.LayoutKind = 0;
                }

                // FieldStartIndex/MethodStartIndex/InterfaceStartIndex/GenericArgStartIndex
                // 已经指向池数组中的索引，不需要重新映射
                OutData.TypeDefs.push_back(TypeDef);
            }
        }

        // 步骤3：解析方法定义（固定记录，无内联变长数组）
        if (Header.MethodDefCount > 0)
        {
            size_t MethodDefPos = MetaBase + MetaHeader.MethodDefsOffset;
            OutData.MethodDefs.reserve(Header.MethodDefCount);

            for (uint32_t i = 0; i < Header.MethodDefCount; ++i)
            {
                // 读取固定字段
                if (!CheckBounds(MethodDefPos, MethodDefRecordSize, DataSize))
                {
                    return false;
                }

                FIrpSerializedMethodDef MethodDef;

                MethodDef.NameStringRef = ReadInt32(Data, MethodDefPos);
                MethodDef.DeclaringTypeIndex = ReadInt32(Data, MethodDefPos);
                MethodDef.ReturnTypeIndex = ReadInt32(Data, MethodDefPos);
                MethodDef.ParamTypeStartIndex = ReadInt32(Data, MethodDefPos);
                MethodDef.ParamCount = ReadInt32(Data, MethodDefPos);
                MethodDef.IrCodeOffset = ReadInt32(Data, MethodDefPos);
                MethodDef.IrCodeSize = ReadInt32(Data, MethodDefPos);
                MethodDef.LocalCount = ReadInt32(Data, MethodDefPos);
                MethodDef.RegCount = ReadInt32(Data, MethodDefPos);
                MethodDef.Slot = ReadInt16(Data, MethodDefPos);
                MethodDef.Flags = ReadUInt16(Data, MethodDefPos);
                MethodDef.ExHandlerStartIndex = ReadInt32(Data, MethodDefPos);
                MethodDef.ExHandlerCount = ReadInt32(Data, MethodDefPos);

                // 版本 3 新增：返回类型大小
                if (Header.Version >= 3)
                {
                    MethodDef.ReturnTypeSize = ReadInt32(Data, MethodDefPos);
                }
                else
                {
                    // 版本 2 缺省值：0 表示无 struct 返回值
                    MethodDef.ReturnTypeSize = 0;
                }

                // 读取位域字节
                uint8_t Bitfield = ReadUInt8(Data, MethodDefPos);
                MethodDef.bIsDheReplaced = (Bitfield >> 0) & 0x01;
                MethodDef.bIsDheAdded = (Bitfield >> 1) & 0x01;
                // 版本 3 新增：bIsVarArg 位于位域字节 bit 2
                if (Header.Version >= 3)
                {
                    MethodDef.bIsVarArg = (Bitfield >> 2) & 0x01;
                    MethodDef.DhePadding = (Bitfield >> 3) & 0x1F;
                }
                else
                {
                    // 版本 2 缺省值：无变参标志
                    MethodDef.bIsVarArg = 0;
                    MethodDef.DhePadding = (Bitfield >> 2) & 0x3F;
                }

                // ParamTypeStartIndex已经指向ParamTypePool中的索引，不需要重新映射
                OutData.MethodDefs.push_back(MethodDef);
            }
        }

        // 步骤4：解析字段定义（版本 2/3 固定20字节记录，版本 4 固定28字节记录）
        if (Header.FieldDefCount > 0)
        {
            size_t FieldDefPos = MetaBase + MetaHeader.FieldDefsOffset;
            OutData.FieldDefs.reserve(Header.FieldDefCount);

            for (uint32_t i = 0; i < Header.FieldDefCount; ++i)
            {
                if (!CheckBounds(FieldDefPos, FieldDefRecordSize, DataSize))
                {
                    return false;
                }

                FIrpSerializedFieldDef FieldDef;
                FieldDef.NameStringRef = ReadInt32(Data, FieldDefPos);
                FieldDef.DeclaringTypeIndex = ReadInt32(Data, FieldDefPos);
                FieldDef.FieldTypeIndex = ReadInt32(Data, FieldDefPos);
                FieldDef.Offset = ReadInt32(Data, FieldDefPos);
                FieldDef.Flags = ReadUInt32(Data, FieldDefPos);

                // 版本 4 新增：字段大小和对齐要求
                if (Header.Version >= 4)
                {
                    FieldDef.Size = ReadInt32(Data, FieldDefPos);
                    FieldDef.Alignment = ReadInt32(Data, FieldDefPos);
                }
                else
                {
                    // 版本 2/3 缺省值：使用指针大小作为默认值
                    FieldDef.Size = static_cast<int32_t>(sizeof(void*));
                    FieldDef.Alignment = static_cast<int32_t>(sizeof(void*));
                }

                OutData.FieldDefs.push_back(FieldDef);
            }
        }

        // 步骤5：解析异常处理表（固定25字节记录）
        if (Header.ExTableCount > 0)
        {
            size_t ExPos = MetaBase + MetaHeader.ExTablesOffset;
            OutData.ExHandlers.reserve(Header.ExTableCount);

            for (uint32_t i = 0; i < Header.ExTableCount; ++i)
            {
                if (!CheckBounds(ExPos, 25, DataSize))
                {
                    return false;
                }

                FIrpSerializedExHandler ExHandler;
                ExHandler.TryStart = ReadInt32(Data, ExPos);
                ExHandler.TryEnd = ReadInt32(Data, ExPos);
                ExHandler.HandlerStart = ReadInt32(Data, ExPos);
                ExHandler.HandlerEnd = ReadInt32(Data, ExPos);
                ExHandler.FilterStart = ReadInt32(Data, ExPos);
                ExHandler.CatchTypeIndex = ReadInt32(Data, ExPos);
                ExHandler.HandlerKind = ReadUInt8(Data, ExPos);

                OutData.ExHandlers.push_back(ExHandler);
            }
        }

        // 步骤6：解析泛型信息（固定12字节记录）
        if (Header.GenericInfoCount > 0)
        {
            size_t GenPos = MetaBase + MetaHeader.GenericInfosOffset;
            OutData.GenericInfos.reserve(Header.GenericInfoCount);

            for (uint32_t i = 0; i < Header.GenericInfoCount; ++i)
            {
                if (!CheckBounds(GenPos, 12, DataSize))
                {
                    return false;
                }

                FIrpSerializedGenericInfo GenericInfo;
                GenericInfo.GenericTypeIndex = ReadInt32(Data, GenPos);
                GenericInfo.Arity = ReadInt32(Data, GenPos);
                GenericInfo.ArgStartIndex = ReadInt32(Data, GenPos);

                OutData.GenericInfos.push_back(GenericInfo);
            }
        }

        // 步骤7：解析AOT方法桥接信息（固定24字节记录）
        if (Header.AotMethodCount > 0)
        {
            size_t AotPos = MetaBase + MetaHeader.AotMethodsOffset;
            OutData.AotMethodRefs.reserve(Header.AotMethodCount);

            for (uint32_t i = 0; i < Header.AotMethodCount; ++i)
            {
                if (!CheckBounds(AotPos, 24, DataSize))
                {
                    return false;
                }

                FIrpSerializedAotMethodRef AotRef;
                AotRef.MethodNameStringRef = ReadInt32(Data, AotPos);
                AotRef.TypeNameStringRef = ReadInt32(Data, AotPos);
                AotRef.TypeNamespaceStringRef = ReadInt32(Data, AotPos);
                AotRef.MethodSignatureRef = ReadInt32(Data, AotPos);
                AotRef.MethodToken = ReadUInt32(Data, AotPos);
                AotRef.bIsVirtual = ReadUInt8(Data, AotPos);
                AotRef.bIsStatic = ReadUInt8(Data, AotPos);
                AotRef.AotPadding[0] = ReadUInt8(Data, AotPos);
                AotRef.AotPadding[1] = ReadUInt8(Data, AotPos);

                OutData.AotMethodRefs.push_back(AotRef);
            }
        }

        // 步骤8：从字段索引池读取TypeDef字段索引
        if (MetaHeader.FieldIndexPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.FieldIndexPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.FieldIndexPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeFieldIndices.reserve(MetaHeader.FieldIndexPoolCount);
            for (uint32_t i = 0; i < MetaHeader.FieldIndexPoolCount; ++i)
            {
                OutData.TypeFieldIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤9：从方法索引池读取TypeDef方法索引
        if (MetaHeader.MethodIndexPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.MethodIndexPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.MethodIndexPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeMethodIndices.reserve(MetaHeader.MethodIndexPoolCount);
            for (uint32_t i = 0; i < MetaHeader.MethodIndexPoolCount; ++i)
            {
                OutData.TypeMethodIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤10：从接口索引池读取TypeDef接口索引
        if (MetaHeader.InterfaceIndexPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.InterfaceIndexPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.InterfaceIndexPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeInterfaceIndices.reserve(MetaHeader.InterfaceIndexPoolCount);
            for (uint32_t i = 0; i < MetaHeader.InterfaceIndexPoolCount; ++i)
            {
                OutData.TypeInterfaceIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤11：从泛型参数池读取TypeDef泛型参数索引
        if (MetaHeader.GenericArgPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.GenericArgPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.GenericArgPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeGenericArgIndices.reserve(MetaHeader.GenericArgPoolCount);
            for (uint32_t i = 0; i < MetaHeader.GenericArgPoolCount; ++i)
            {
                OutData.TypeGenericArgIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤12：从参数类型池读取MethodDef参数类型索引
        if (MetaHeader.ParamTypePoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.ParamTypePoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.ParamTypePoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.MethodParameterTypeIndices.reserve(MetaHeader.ParamTypePoolCount);
            for (uint32_t i = 0; i < MetaHeader.ParamTypePoolCount; ++i)
            {
                OutData.MethodParameterTypeIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤13（版本 3 新增）：从字段类型索引池读取TypeDef字段类型索引
        if (Header.Version >= 3 && MetaHeader.FieldTypePoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.FieldTypePoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.FieldTypePoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeFieldTypeIndices.reserve(MetaHeader.FieldTypePoolCount);
            for (uint32_t i = 0; i < MetaHeader.FieldTypePoolCount; ++i)
            {
                OutData.TypeFieldTypeIndices.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤14（版本 3 新增）：从字段偏移池读取TypeDef字段偏移
        if (Header.Version >= 3 && MetaHeader.FieldOffsetPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.FieldOffsetPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.FieldOffsetPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeFieldOffsets.reserve(MetaHeader.FieldOffsetPoolCount);
            for (uint32_t i = 0; i < MetaHeader.FieldOffsetPoolCount; ++i)
            {
                OutData.TypeFieldOffsets.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤15（版本 4 新增）：从字段大小池读取TypeDef字段大小
        if (Header.Version >= 4 && MetaHeader.FieldSizePoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.FieldSizePoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.FieldSizePoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeFieldSizes.reserve(MetaHeader.FieldSizePoolCount);
            for (uint32_t i = 0; i < MetaHeader.FieldSizePoolCount; ++i)
            {
                OutData.TypeFieldSizes.push_back(ReadInt32(Data, PoolPos));
            }
        }

        // 步骤16（版本 4 新增）：从字段对齐池读取TypeDef字段对齐
        if (Header.Version >= 4 && MetaHeader.FieldAlignmentPoolCount > 0)
        {
            size_t PoolPos = MetaBase + MetaHeader.FieldAlignmentPoolOffset;
            size_t PoolSize = static_cast<size_t>(MetaHeader.FieldAlignmentPoolCount) * sizeof(int32_t);
            if (!CheckBounds(PoolPos, PoolSize, DataSize))
            {
                return false;
            }

            OutData.TypeFieldAlignments.reserve(MetaHeader.FieldAlignmentPoolCount);
            for (uint32_t i = 0; i < MetaHeader.FieldAlignmentPoolCount; ++i)
            {
                OutData.TypeFieldAlignments.push_back(ReadInt32(Data, PoolPos));
            }
        }

        return true;
    }

    // ============================================================
    // FIrDeserializer 私有方法 - ParseIrCodeSection
    // ============================================================

    bool FIrDeserializer::ParseIrCodeSection(const uint8_t* Data, size_t DataSize,
        const FIrpDllHeader& Header, FIrRuntimeDllData& OutData)
    {
        // 检查IR代码段偏移和大小
        if (Header.IrCodeOffset == 0 || Header.IrCodeSize == 0)
        {
            return true; // 无IR代码段
        }

        if (!CheckBounds(Header.IrCodeOffset, Header.IrCodeSize, DataSize))
        {
            return false;
        }

        // IR代码段是原始字节块，编译器将所有方法的IR字节连续拼接写入，
        // 没有全局MethodCount前缀。各方法的边界由MethodDef中的
        // IrCodeOffset和IrCodeSize字段确定，运行时通过这两个字段定位方法体。
        size_t IrPos = Header.IrCodeOffset;
        if (Header.IrCodeSize > 0)
        {
            OutData.IrCodeData.resize(Header.IrCodeSize);
            std::memcpy(OutData.IrCodeData.data(), Data + IrPos, Header.IrCodeSize);
        }

        return true;
    }

    // ============================================================
    // FIrDeserializer 私有方法 - ParseStringTableSection
    // ============================================================

    bool FIrDeserializer::ParseStringTableSection(const uint8_t* Data, size_t DataSize,
        const FIrpDllHeader& Header, FIrRuntimeDllData& OutData)
    {
        // 检查字符串表偏移和大小
        if (Header.StringTableOffset == 0 || Header.StringTableSize == 0)
        {
            return true; // 无字符串表
        }

        if (!CheckBounds(Header.StringTableOffset, Header.StringTableSize, DataSize))
        {
            return false;
        }

        size_t StrPos = Header.StringTableOffset;
        size_t StrEnd = Header.StringTableOffset + Header.StringTableSize;

        // 读取字符串数量前缀
        if (!CheckBounds(StrPos, sizeof(uint32_t), DataSize))
        {
            return false;
        }
        uint32_t StringCount = ReadUInt32(Data, StrPos);

        OutData.StringTable.reserve(StringCount);

        // 读取字符串偏移数组（每个元素为该字符串在数据区中的偏移）
        size_t OffsetsArraySize = static_cast<size_t>(StringCount) * sizeof(uint32_t);
        if (!CheckBounds(StrPos, OffsetsArraySize, DataSize))
        {
            return false;
        }
        TArray<uint32_t> StringOffsets;
        StringOffsets.resize(StringCount);
        for (uint32_t i = 0; i < StringCount; ++i)
        {
            StringOffsets[i] = ReadUInt32(Data, StrPos);
        }

        // 记录字符串数据区起始位置
        size_t StringDataStart = StrPos;

        // 根据偏移数组定位并读取每个以null结尾的字符串
        for (uint32_t i = 0; i < StringCount; ++i)
        {
            size_t StringPos = StringDataStart + StringOffsets[i];
            if (StringPos >= StrEnd)
            {
                return false;
            }

            // 查找null终止符
            size_t StartPos = StringPos;
            while (StringPos < StrEnd && Data[StringPos] != '\0')
            {
                ++StringPos;
            }

            if (StringPos >= StrEnd)
            {
                return false; // 未找到null终止符
            }

            // 提取字符串
            FString Str(reinterpret_cast<const char*>(Data + StartPos), StringPos - StartPos);
            OutData.StringTable.push_back(Str);
        }

        return true;
    }

} // namespace ir2cpp_runtime
