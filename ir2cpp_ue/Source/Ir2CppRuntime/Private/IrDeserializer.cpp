#include "IrDeserializer.h"
#include "IrDllFormat.h"
#include "Misc/FileHelper.h"

/** FIrpDllHeader 的二进制大小（字节） */
static constexpr int32_t DLL_HEADER_SIZE = 96;

/** FIrpMetadataSectionHeader 的二进制大小（字节） */
static constexpr int32_t METADATA_SECTION_HEADER_SIZE = 20;

/**
 * 构造函数
 */
FIrDeserializer::FIrDeserializer()
{
    FMemory::Memzero(&Header, sizeof(Header));
    FMemory::Memzero(&MetadataSectionHeader, sizeof(MetadataSectionHeader));
}

/**
 * 析构函数
 */
FIrDeserializer::~FIrDeserializer()
{
    Reset();
}

/**
 * 从文件加载 IR DLL
 * @param DllPath DLL 文件路径
 * @return true 表示加载成功
 */
bool FIrDeserializer::LoadFromFile(const FString& DllPath)
{
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *DllPath))
    {
        Errors.Add(FString::Printf(TEXT("无法读取文件: %s"), *DllPath));
        return false;
    }

    if (FileData.Num() == 0)
    {
        Errors.Add(TEXT("文件为空"));
        return false;
    }

    return LoadFromMemory(FileData);
}

/**
 * 从内存缓冲区加载 IR DLL
 * @param Data 内存数据
 * @return true 表示加载成功
 */
bool FIrDeserializer::LoadFromMemory(const TArray<uint8>& Data)
{
    Reset();

    const uint8* RawData = Data.GetData();
    int32_t DataSize = Data.Num();

    /* 第 1 步：解析文件头 */
    if (!ParseHeader(RawData, DataSize))
    {
        return false;
    }

    /* 第 2 步：解析元数据段 */
    if (!ParseMetadataSection(RawData, DataSize))
    {
        return false;
    }

    /* 第 3 步：解析 IR 代码段 */
    if (!ParseIrCodeSection(RawData, DataSize))
    {
        return false;
    }

    /* 第 4 步：解析字符串表段 */
    if (!ParseStringTableSection(RawData, DataSize))
    {
        return false;
    }

    return true;
}

/**
 * 释放加载的数据
 */
void FIrDeserializer::Reset()
{
    FMemory::Memzero(&Header, sizeof(Header));
    FMemory::Memzero(&MetadataSectionHeader, sizeof(MetadataSectionHeader));
    SerializedTypeDefs.Empty();
    SerializedMethodDefs.Empty();
    SerializedFieldDefs.Empty();
    SerializedExHandlers.Empty();
    SerializedGenericInfos.Empty();
    IrCodeSection.Empty();
    StringTable.Empty();
    ParamTypeIndices.Empty();
    GenericArgIndices.Empty();
    Errors.Empty();
}

/**
 * 获取 DLL 文件头
 */
const FIrpDllHeader& FIrDeserializer::GetHeader() const
{
    return Header;
}

/**
 * 获取类型定义数量
 */
int32_t FIrDeserializer::GetTypeDefCount() const
{
    return static_cast<int32_t>(Header.TypeDefCount);
}

/**
 * 获取方法定义数量
 */
int32_t FIrDeserializer::GetMethodDefCount() const
{
    return static_cast<int32_t>(Header.MethodDefCount);
}

/**
 * 获取字段定义数量
 */
int32_t FIrDeserializer::GetFieldDefCount() const
{
    return static_cast<int32_t>(Header.FieldDefCount);
}

/**
 * 获取字符串表
 */
const TArray<FString>& FIrDeserializer::GetStringTable() const
{
    return StringTable;
}

/**
 * 通过索引获取字符串
 * @param StringRef 字符串索引
 * @return 字符串内容，索引无效时返回空字符串
 */
FString FIrDeserializer::GetString(int32_t StringRef) const
{
    if (StringRef < 0 || StringRef >= StringTable.Num())
    {
        return FString();
    }
    return StringTable[StringRef];
}

/**
 * 获取类型定义的序列化数据（按索引）
 * @param Index 类型定义索引
 * @param OutTypeDef 输出的类型定义数据
 * @return true 表示获取成功
 */
bool FIrDeserializer::GetSerializedTypeDef(int32_t Index, FIrpSerializedTypeDef& OutTypeDef) const
{
    if (Index < 0 || Index >= SerializedTypeDefs.Num())
    {
        return false;
    }
    OutTypeDef = SerializedTypeDefs[Index];
    return true;
}

/**
 * 获取方法定义的序列化数据（按索引）
 * @param Index 方法定义索引
 * @param OutMethodDef 输出的方法定义数据
 * @return true 表示获取成功
 */
bool FIrDeserializer::GetSerializedMethodDef(int32_t Index, FIrpSerializedMethodDef& OutMethodDef) const
{
    if (Index < 0 || Index >= SerializedMethodDefs.Num())
    {
        return false;
    }
    OutMethodDef = SerializedMethodDefs[Index];
    return true;
}

/**
 * 获取字段定义的序列化数据（按索引）
 * @param Index 字段定义索引
 * @param OutFieldDef 输出的字段定义数据
 * @return true 表示获取成功
 */
bool FIrDeserializer::GetSerializedFieldDef(int32_t Index, FIrpSerializedFieldDef& OutFieldDef) const
{
    if (Index < 0 || Index >= SerializedFieldDefs.Num())
    {
        return false;
    }
    OutFieldDef = SerializedFieldDefs[Index];
    return true;
}

/**
 * 获取异常处理表项
 * @param Index 异常处理表索引
 * @param OutExHandler 输出的异常处理数据
 * @return true 表示获取成功
 */
bool FIrDeserializer::GetSerializedExHandler(int32_t Index, FIrpSerializedExHandler& OutExHandler) const
{
    if (Index < 0 || Index >= SerializedExHandlers.Num())
    {
        return false;
    }
    OutExHandler = SerializedExHandlers[Index];
    return true;
}

/**
 * 获取 IR 代码段的原始数据
 */
const TArray<uint8>& FIrDeserializer::GetIrCodeSection() const
{
    return IrCodeSection;
}

/**
 * 获取 IR 方法体数据（按偏移和大小）
 * @param Offset IR 代码段内偏移
 * @param Size 数据大小
 * @param OutData 输出的方法体数据
 * @return true 表示获取成功
 */
bool FIrDeserializer::GetIrMethodBody(int32_t Offset, int32_t Size, TArray<uint8>& OutData) const
{
    if (Offset < 0 || Size <= 0 || (Offset + Size) > IrCodeSection.Num())
    {
        return false;
    }
    OutData.SetNumUninitialized(Size);
    FMemory::Memcpy(OutData.GetData(), IrCodeSection.GetData() + Offset, Size);
    return true;
}

/**
 * 获取 AOT 签名哈希
 */
uint64_t FIrDeserializer::GetAotSignatureHash() const
{
    return Header.AotSignatureHash;
}

/**
 * 获取反序列化错误信息
 */
const TArray<FString>& FIrDeserializer::GetErrors() const
{
    return Errors;
}

/**
 * 解析 DLL 文件头
 * @param Data 原始数据指针
 * @param DataSize 数据总大小
 * @return true 表示解析成功
 */
bool FIrDeserializer::ParseHeader(const uint8* Data, int32_t DataSize)
{
    if (DataSize < DLL_HEADER_SIZE)
    {
        Errors.Add(FString::Printf(TEXT("数据太小，无法包含文件头: %d < %d"), DataSize, DLL_HEADER_SIZE));
        return false;
    }

    /* 读取文件头各字段 */
    Header.Magic = ReadUInt32(Data + 0);
    Header.Version = ReadUInt32(Data + 4);
    Header.AotSignatureHash = ReadUInt64(Data + 8);
    Header.MetadataOffset = ReadUInt32(Data + 16);
    Header.MetadataSize = ReadUInt32(Data + 20);
    Header.IrCodeOffset = ReadUInt32(Data + 24);
    Header.IrCodeSize = ReadUInt32(Data + 28);
    Header.StringTableOffset = ReadUInt32(Data + 32);
    Header.StringTableSize = ReadUInt32(Data + 36);
    Header.TotalSize = ReadUInt32(Data + 40);
    Header.TypeDefCount = ReadUInt32(Data + 44);
    Header.MethodDefCount = ReadUInt32(Data + 48);
    Header.FieldDefCount = ReadUInt32(Data + 52);
    Header.ExTableCount = ReadUInt32(Data + 56);
    Header.GenericInfoCount = ReadUInt32(Data + 60);
    Header.PatchType = static_cast<EIrDllPatchType>(Data[64]);
    /* 字节 65~71 为对齐填充 */
    Header.BaselineVersionHash = ReadUInt64(Data + 72);
    Header.ChangedMethodCount = ReadUInt32(Data + 80);
    Header.ChangedTypeCount = ReadUInt32(Data + 84);
    Header.ChangedFieldCount = ReadUInt32(Data + 88);

    /* 验证魔数 */
    if (Header.Magic != IR2CPP_DLL_MAGIC)
    {
        Errors.Add(FString::Printf(TEXT("无效的魔数: 0x%08X, 期望: 0x%08X"), Header.Magic, IR2CPP_DLL_MAGIC));
        return false;
    }

    /* 验证版本号 */
    if (Header.Version != IR2CPP_DLL_VERSION)
    {
        Errors.Add(FString::Printf(TEXT("不支持的版本号: %u, 期望: %u"), Header.Version, IR2CPP_DLL_VERSION));
        return false;
    }

    /* 验证数据大小 */
    if (Header.TotalSize > static_cast<uint32_t>(DataSize))
    {
        Errors.Add(FString::Printf(TEXT("文件头声明的总大小(%u)超过实际数据大小(%d)"), Header.TotalSize, DataSize));
        return false;
    }

    /* 验证各段偏移和大小的合理性 */
    auto ValidateSection = [&](const TCHAR* Name, uint32_t Offset, uint32_t Size) -> bool
    {
        if (Offset + Size > static_cast<uint32_t>(DataSize))
        {
            Errors.Add(FString::Printf(TEXT("%s 段超出数据范围: 偏移=%u, 大小=%u, 数据总大小=%d"),
                Name, Offset, Size, DataSize));
            return false;
        }
        return true;
    };

    if (!ValidateSection(TEXT("元数据"), Header.MetadataOffset, Header.MetadataSize))
    {
        return false;
    }
    if (!ValidateSection(TEXT("IR 代码"), Header.IrCodeOffset, Header.IrCodeSize))
    {
        return false;
    }
    if (!ValidateSection(TEXT("字符串表"), Header.StringTableOffset, Header.StringTableSize))
    {
        return false;
    }

    return true;
}

/**
 * 解析元数据段
 * 格式与编辑器端 IrSerializer 输出一致： 
 *   段头(FIrpMetadataSectionHeader) + 各子段（每个子段前有 Count:int32） 
 *   TypeDef 为变长记录：固定字段(65B) + 变长数组(FieldIndices + MethodIndices + InterfaceIndices + GenericArgIndices) 
 *   MethodDef 为变长记录：固定字段(44B) + 变长数组(ParameterTypeIndices + ExHandlers) 
 *   FieldDef 为固定大小记录(20B) 
 *   ExHandler 为固定大小记录(25B) 
 * @param Data 原始数据指针
 * @param DataSize 数据总大小
 * @return true 表示解析成功
 */
bool FIrDeserializer::ParseMetadataSection(const uint8* Data, int32_t DataSize)
{
    const uint8* MetaStart = Data + Header.MetadataOffset;
    int32_t MetaSize = static_cast<int32_t>(Header.MetadataSize);

    /* 读取元数据段头 */
    if (MetaSize < METADATA_SECTION_HEADER_SIZE)
    {
        Errors.Add(FString::Printf(TEXT("元数据段太小，无法包含段头: %d < %d"), MetaSize, METADATA_SECTION_HEADER_SIZE));
        return false;
    }

    MetadataSectionHeader.TypeDefsOffset = ReadUInt32(MetaStart + 0);
    MetadataSectionHeader.MethodDefsOffset = ReadUInt32(MetaStart + 4);
    MetadataSectionHeader.FieldDefsOffset = ReadUInt32(MetaStart + 8);
    MetadataSectionHeader.ExTablesOffset = ReadUInt32(MetaStart + 12);
    MetadataSectionHeader.GenericInfosOffset = ReadUInt32(MetaStart + 16);

    /* 辅助函数：检查读取是否越界 */
    auto CheckBounds = [&](int32_t Offset, int32_t Size, const TCHAR* Name) -> bool
    {
        if (Offset < 0 || Offset + Size > MetaSize)
        {
            Errors.Add(FString::Printf(TEXT("%s 数据超出元数据段范围: offset=%d, size=%d, metaSize=%d"),
                Name, Offset, Size, MetaSize));
            return false;
        }
        return true;
    };

    /* ===== 解析类型定义数组（变长记录格式） ===== */
    {
        int32_t ReadPos = static_cast<int32_t>(MetadataSectionHeader.TypeDefsOffset);

        /* 读取类型定义数量（序列化器先写入 Count） */
        if (!CheckBounds(ReadPos, 4, TEXT("TypeDefs Count")))
        {
            return false;
        }
        int32_t Count = ReadInt32(MetaStart + ReadPos);
        ReadPos += 4;

        if (Count != static_cast<int32_t>(Header.TypeDefCount))
        {
            /* 数量不一致时以段内实际数量为准 */
        }

        SerializedTypeDefs.SetNum(Count);
        for (int32_t i = 0; i < Count; ++i)
        {
            /* TypeDef 固定字段：16 个 int32/uint32 + 1 个 uint8 = 65 字节 */
            if (!CheckBounds(ReadPos, 65, TEXT("TypeDef fixed fields")))
            {
                return false;
            }

            FIrpSerializedTypeDef& TypeDef = SerializedTypeDefs[i];
            const uint8* Ptr = MetaStart + ReadPos;

            TypeDef.NameStringRef = ReadInt32(Ptr + 0);
            TypeDef.NamespaceStringRef = ReadInt32(Ptr + 4);
            TypeDef.ParentTypeIndex = ReadInt32(Ptr + 8);
            TypeDef.OuterTypeIndex = ReadInt32(Ptr + 12);
            TypeDef.FieldStartIndex = ReadInt32(Ptr + 16);
            TypeDef.FieldCount = ReadInt32(Ptr + 20);
            TypeDef.MethodStartIndex = ReadInt32(Ptr + 24);
            TypeDef.MethodCount = ReadInt32(Ptr + 28);
            TypeDef.InterfaceStartIndex = ReadInt32(Ptr + 32);
            TypeDef.InterfaceCount = ReadInt32(Ptr + 36);
            TypeDef.GenericArgStartIndex = ReadInt32(Ptr + 40);
            TypeDef.GenericArgCount = ReadInt32(Ptr + 44);
            TypeDef.InstanceSize = ReadInt32(Ptr + 48);
            TypeDef.Alignment = ReadInt32(Ptr + 52);
            TypeDef.Flags = ReadUInt32(Ptr + 56);
            TypeDef.VirtualMethodCount = ReadInt32(Ptr + 60);

            /* 读取位域字节并提取各标志位 */
            uint8_t BitfieldByte = Ptr[64];
            TypeDef.bIsValueType = (BitfieldByte >> 0) & 0x01;
            TypeDef.bIsAbstract = (BitfieldByte >> 1) & 0x01;
            TypeDef.bIsInterface = (BitfieldByte >> 2) & 0x01;
            TypeDef.bIsSealed = (BitfieldByte >> 3) & 0x01;
            TypeDef.bIsEnum = (BitfieldByte >> 4) & 0x01;
            TypeDef.bIsDelegate = (BitfieldByte >> 5) & 0x01;
            TypeDef.Padding = (BitfieldByte >> 6) & 0x03;

            ReadPos += 65;

            /* 读取变长数组：FieldIndices */
            int32_t FieldIndicesCount = TypeDef.FieldCount;
            if (FieldIndicesCount > 0)
            {
                if (!CheckBounds(ReadPos, FieldIndicesCount * 4, TEXT("TypeDef FieldIndices")))
                {
                    return false;
                }
                /* FieldIndices 存入 ParamTypeIndices 的临时区域（运行时不需要单独存储） */
                ReadPos += FieldIndicesCount * 4;
            }

            /* 读取变长数组：MethodIndices */
            int32_t MethodIndicesCount = TypeDef.MethodCount;
            if (MethodIndicesCount > 0)
            {
                if (!CheckBounds(ReadPos, MethodIndicesCount * 4, TEXT("TypeDef MethodIndices")))
                {
                    return false;
                }
                ReadPos += MethodIndicesCount * 4;
            }

            /* 读取变长数组：InterfaceIndices */
            int32_t InterfaceIndicesCount = TypeDef.InterfaceCount;
            if (InterfaceIndicesCount > 0)
            {
                if (!CheckBounds(ReadPos, InterfaceIndicesCount * 4, TEXT("TypeDef InterfaceIndices")))
                {
                    return false;
                }
                ReadPos += InterfaceIndicesCount * 4;
            }

            /* 读取变长数组：GenericArgIndices */
            int32_t GenericArgCount = TypeDef.GenericArgCount;
            if (GenericArgCount > 0)
            {
                if (!CheckBounds(ReadPos, GenericArgCount * 4, TEXT("TypeDef GenericArgIndices")))
                {
                    return false;
                }
                /* 将泛型参数索引存入连续存储区 */
                int32_t StartIdx = GenericArgIndices.Num();
                GenericArgIndices.SetNum(StartIdx + GenericArgCount);
                for (int32_t j = 0; j < GenericArgCount; ++j)
                {
                    GenericArgIndices[StartIdx + j] = ReadInt32(MetaStart + ReadPos + j * 4);
                }
                /* 更新起始索引指向连续存储区 */
                TypeDef.GenericArgStartIndex = StartIdx;
                ReadPos += GenericArgCount * 4;
            }
        }
    }

    /* ===== 解析方法定义数组（变长记录格式） ===== */
    {
        int32_t ReadPos = static_cast<int32_t>(MetadataSectionHeader.MethodDefsOffset);

        /* 读取方法定义数量 */
        if (!CheckBounds(ReadPos, 4, TEXT("MethodDefs Count")))
        {
            return false;
        }
        int32_t Count = ReadInt32(MetaStart + ReadPos);
        ReadPos += 4;

        SerializedMethodDefs.SetNum(Count);
        for (int32_t i = 0; i < Count; ++i)
        {
            /* MethodDef 固定字段：9 个 int32 + 1 个 int16 + 1 个 uint16 + 2 个 int32 = 44 字节 */
            if (!CheckBounds(ReadPos, 44, TEXT("MethodDef fixed fields")))
            {
                return false;
            }

            FIrpSerializedMethodDef& MethodDef = SerializedMethodDefs[i];
            const uint8* Ptr = MetaStart + ReadPos;

            MethodDef.NameStringRef = ReadInt32(Ptr + 0);
            MethodDef.DeclaringTypeIndex = ReadInt32(Ptr + 4);
            MethodDef.ReturnTypeIndex = ReadInt32(Ptr + 8);
            MethodDef.ParamTypeStartIndex = ReadInt32(Ptr + 12);
            MethodDef.ParamCount = ReadInt32(Ptr + 16);
            MethodDef.IrCodeOffset = ReadInt32(Ptr + 20);
            MethodDef.IrCodeSize = ReadInt32(Ptr + 24);
            MethodDef.LocalCount = ReadInt32(Ptr + 28);
            MethodDef.RegCount = ReadInt32(Ptr + 32);
            MethodDef.Slot = ReadInt16(Ptr + 36);
            MethodDef.Flags = ReadUInt16(Ptr + 38);
            MethodDef.ExHandlerStartIndex = ReadInt32(Ptr + 40);
            MethodDef.ExHandlerCount = ReadInt32(Ptr + 44);

            ReadPos += 44;

            /* 读取变长数组：ParameterTypeIndices */
            int32_t ParamCount = MethodDef.ParamCount;
            if (ParamCount > 0)
            {
                if (!CheckBounds(ReadPos, ParamCount * 4, TEXT("MethodDef ParamTypeIndices")))
                {
                    return false;
                }
                /* 将参数类型索引存入连续存储区 */
                int32_t StartIdx = ParamTypeIndices.Num();
                ParamTypeIndices.SetNum(StartIdx + ParamCount);
                for (int32_t j = 0; j < ParamCount; ++j)
                {
                    ParamTypeIndices[StartIdx + j] = ReadInt32(MetaStart + ReadPos + j * 4);
                }
                /* 更新起始索引指向连续存储区 */
                MethodDef.ParamTypeStartIndex = StartIdx;
                ReadPos += ParamCount * 4;
            }

            /* 读取变长数组：ExHandlers（内联在每个方法定义后） */
            int32_t ExHandlerCount = MethodDef.ExHandlerCount;
            if (ExHandlerCount > 0)
            {
                /* 每个 ExHandler: 6 个 int32 + 1 个 uint8 = 25 字节 */
                if (!CheckBounds(ReadPos, ExHandlerCount * 25, TEXT("MethodDef ExHandlers")))
                {
                    return false;
                }
                int32_t StartIdx = SerializedExHandlers.Num();
                MethodDef.ExHandlerStartIndex = StartIdx;
                for (int32_t j = 0; j < ExHandlerCount; ++j)
                {
                    const uint8* ExPtr = MetaStart + ReadPos + j * 25;
                    FIrpSerializedExHandler ExHandler;
                    ExHandler.TryStart = ReadInt32(ExPtr + 0);
                    ExHandler.TryEnd = ReadInt32(ExPtr + 4);
                    ExHandler.HandlerStart = ReadInt32(ExPtr + 8);
                    ExHandler.HandlerEnd = ReadInt32(ExPtr + 12);
                    ExHandler.FilterStart = ReadInt32(ExPtr + 16);
                    ExHandler.CatchTypeIndex = ReadInt32(ExPtr + 20);
                    ExHandler.HandlerKind = ExPtr[24];
                    SerializedExHandlers.Add(ExHandler);
                }
                ReadPos += ExHandlerCount * 25;
            }
        }
    }

    /* ===== 解析字段定义数组（固定大小记录） ===== */
    {
        int32_t ReadPos = static_cast<int32_t>(MetadataSectionHeader.FieldDefsOffset);

        /* 读取字段定义数量 */
        if (!CheckBounds(ReadPos, 4, TEXT("FieldDefs Count")))
        {
            return false;
        }
        int32_t Count = ReadInt32(MetaStart + ReadPos);
        ReadPos += 4;

        SerializedFieldDefs.SetNum(Count);
        for (int32_t i = 0; i < Count; ++i)
        {
            if (!CheckBounds(ReadPos, 20, TEXT("FieldDef")))
            {
                return false;
            }

            const uint8* Ptr = MetaStart + ReadPos;
            FIrpSerializedFieldDef& FieldDef = SerializedFieldDefs[i];

            FieldDef.NameStringRef = ReadInt32(Ptr + 0);
            FieldDef.DeclaringTypeIndex = ReadInt32(Ptr + 4);
            FieldDef.FieldTypeIndex = ReadInt32(Ptr + 8);
            FieldDef.Offset = ReadInt32(Ptr + 12);
            FieldDef.Flags = ReadUInt32(Ptr + 16);

            ReadPos += 20;
        }
    }

    /* ===== 解析异常处理表（固定大小记录，全局段） ===== */
    {
        int32_t ReadPos = static_cast<int32_t>(MetadataSectionHeader.ExTablesOffset);

        /* 读取异常处理器数量 */
        if (!CheckBounds(ReadPos, 4, TEXT("ExHandlers Count")))
        {
            return false;
        }
        int32_t Count = ReadInt32(MetaStart + ReadPos);
        ReadPos += 4;

        /* 全局异常处理表可能与方法内联的有重复，以全局段为准 */
        int32_t StartIdx = SerializedExHandlers.Num();
        for (int32_t i = 0; i < Count; ++i)
        {
            if (!CheckBounds(ReadPos, 25, TEXT("ExHandler")))
            {
                return false;
            }

            const uint8* Ptr = MetaStart + ReadPos;
            FIrpSerializedExHandler ExHandler;
            ExHandler.TryStart = ReadInt32(Ptr + 0);
            ExHandler.TryEnd = ReadInt32(Ptr + 4);
            ExHandler.HandlerStart = ReadInt32(Ptr + 8);
            ExHandler.HandlerEnd = ReadInt32(Ptr + 12);
            ExHandler.FilterStart = ReadInt32(Ptr + 16);
            ExHandler.CatchTypeIndex = ReadInt32(Ptr + 20);
            ExHandler.HandlerKind = Ptr[24];
            SerializedExHandlers.Add(ExHandler);

            ReadPos += 25;
        }
    }

    /* ===== 解析泛型信息数组 ===== */
    {
        int32_t ReadPos = static_cast<int32_t>(MetadataSectionHeader.GenericInfosOffset);

        if (ReadPos < MetaSize)
        {
            /* 读取泛型信息数量 */
            if (!CheckBounds(ReadPos, 4, TEXT("GenericInfos Count")))
            {
                return false;
            }
            int32_t Count = ReadInt32(MetaStart + ReadPos);
            ReadPos += 4;

            SerializedGenericInfos.SetNum(Count);
            for (int32_t i = 0; i < Count; ++i)
            {
                if (!CheckBounds(ReadPos, 12, TEXT("GenericInfo")))
                {
                    return false;
                }

                const uint8* Ptr = MetaStart + ReadPos;
                FIrpSerializedGenericInfo& GenericInfo = SerializedGenericInfos[i];

                GenericInfo.GenericTypeIndex = ReadInt32(Ptr + 0);
                GenericInfo.Arity = ReadInt32(Ptr + 4);
                GenericInfo.ArgStartIndex = ReadInt32(Ptr + 8);

                ReadPos += 12;
            }
        }
    }

    return true;
}

/**
 * 解析 IR 代码段
 * 格式与编辑器端 DllPackager 输出一致：[MethodCount:int32] [MethodBody0] [MethodBody1] ...
 * 运行时将整个 IR 代码段保存为原始字节，由解释器按需解码
 * @param Data 原始数据指针
 * @param DataSize 数据总大小
 * @return true 表示解析成功
 */
bool FIrDeserializer::ParseIrCodeSection(const uint8* Data, int32_t DataSize)
{
    if (Header.IrCodeSize == 0)
    {
        /* 无 IR 代码段，允许为空 */
        return true;
    }

    const uint8* CodeStart = Data + Header.IrCodeOffset;
    int32_t CodeSize = static_cast<int32_t>(Header.IrCodeSize);

    IrCodeSection.SetNumUninitialized(CodeSize);
    FMemory::Memcpy(IrCodeSection.GetData(), CodeStart, CodeSize);

    return true;
}

/**
 * 解析字符串表段
 * 格式与编辑器端 IrSerializer 输出一致：[Count:int32] [String0\0] [String1\0] ...
 * @param Data 原始数据指针
 * @param DataSize 数据总大小
 * @return true 表示解析成功
 */
bool FIrDeserializer::ParseStringTableSection(const uint8* Data, int32_t DataSize)
{
    if (Header.StringTableSize == 0)
    {
        /* 无字符串表，允许为空 */
        return true;
    }

    const uint8* StrStart = Data + Header.StringTableOffset;
    int32_t StrSize = static_cast<int32_t>(Header.StringTableSize);

    if (StrSize < 4)
    {
        Errors.Add(TEXT("字符串表段太小，无法包含数量字段"));
        return false;
    }

    /* 读取字符串数量（序列化器先写入 Count） */
    int32_t Count = ReadInt32(StrStart);
    int32_t ReadPos = 4;

    StringTable.Empty(Count);
    for (int32_t i = 0; i < Count; ++i)
    {
        if (ReadPos >= StrSize)
        {
            Errors.Add(FString::Printf(TEXT("字符串表解析越界: 期望 %d 个字符串，在第 %d 个时越界"), Count, i));
            return false;
        }

        /* 找到 null 终止符位置 */
        int32_t StrLen = 0;
        while (ReadPos + StrLen < StrSize && StrStart[ReadPos + StrLen] != '\0')
        {
            ++StrLen;
        }

        if (StrLen > 0)
        {
            FString Str = ReadString(StrStart + ReadPos, StrLen);
            StringTable.Add(Str);
        }
        else
        {
            StringTable.Add(FString());
        }

        /* 跳过字符串内容和 null 终止符 */
        ReadPos += StrLen + 1;
    }

    return true;
}

/**
 * 读取 int32（小端序）
 * @param Data 数据指针
 * @return 读取的 int32 值
 */
int32_t FIrDeserializer::ReadInt32(const uint8* Data)
{
    return static_cast<int32_t>(
        static_cast<uint32_t>(Data[0])
        | (static_cast<uint32_t>(Data[1]) << 8)
        | (static_cast<uint32_t>(Data[2]) << 16)
        | (static_cast<uint32_t>(Data[3]) << 24));
}

/**
 * 读取 uint32（小端序）
 * @param Data 数据指针
 * @return 读取的 uint32 值
 */
uint32_t FIrDeserializer::ReadUInt32(const uint8* Data)
{
    return static_cast<uint32_t>(Data[0])
        | (static_cast<uint32_t>(Data[1]) << 8)
        | (static_cast<uint32_t>(Data[2]) << 16)
        | (static_cast<uint32_t>(Data[3]) << 24);
}

/**
 * 读取 int64（小端序）
 * @param Data 数据指针
 * @return 读取的 int64 值
 */
int64_t FIrDeserializer::ReadInt64(const uint8* Data)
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

/**
 * 读取 uint64（小端序）
 * @param Data 数据指针
 * @return 读取的 uint64 值
 */
uint64_t FIrDeserializer::ReadUInt64(const uint8* Data)
{
    return static_cast<uint64_t>(Data[0])
        | (static_cast<uint64_t>(Data[1]) << 8)
        | (static_cast<uint64_t>(Data[2]) << 16)
        | (static_cast<uint64_t>(Data[3]) << 24)
        | (static_cast<uint64_t>(Data[4]) << 32)
        | (static_cast<uint64_t>(Data[5]) << 40)
        | (static_cast<uint64_t>(Data[6]) << 48)
        | (static_cast<uint64_t>(Data[7]) << 56);
}

/**
 * 读取 int16（小端序）
 * @param Data 数据指针
 * @return 读取的 int16 值
 */
int16_t FIrDeserializer::ReadInt16(const uint8* Data)
{
    return static_cast<int16_t>(
        static_cast<uint16_t>(Data[0])
        | (static_cast<uint16_t>(Data[1]) << 8));
}

/**
 * 读取 uint16（小端序）
 * @param Data 数据指针
 * @return 读取的 uint16 值
 */
uint16_t FIrDeserializer::ReadUInt16(const uint8* Data)
{
    return static_cast<uint16_t>(Data[0])
        | (static_cast<uint16_t>(Data[1]) << 8);
}

/**
 * 读取 float（小端序）
 * @param Data 数据指针
 * @return 读取的 float 值
 */
float FIrDeserializer::ReadFloat(const uint8* Data)
{
    uint32_t Raw = ReadUInt32(Data);
    float Result;
    FMemory::Memcpy(&Result, &Raw, sizeof(float));
    return Result;
}

/**
 * 读取 double（小端序）
 * @param Data 数据指针
 * @return 读取的 double 值
 */
double FIrDeserializer::ReadDouble(const uint8* Data)
{
    uint64_t Raw = ReadUInt64(Data);
    double Result;
    FMemory::Memcpy(&Result, &Raw, sizeof(double));
    return Result;
}

/**
 * 读取 null 终止 UTF-8 字符串
 * @param Data 数据指针
 * @param MaxLen 最大读取长度
 * @return 读取的 FString
 */
FString FIrDeserializer::ReadString(const uint8* Data, int32_t MaxLen)
{
    if (Data == nullptr || MaxLen <= 0)
    {
        return FString();
    }

    /* 将 UTF-8 字节转换为 FString */
    return FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Data)));
}
