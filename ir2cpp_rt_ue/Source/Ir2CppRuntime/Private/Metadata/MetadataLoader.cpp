#include "Metadata/MetadataLoader.h"
#include "Metadata/MetadataTypes.h"
#include "DllFormat.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMemory.h"

FIrMetadataLoader::FIrMetadataLoader()
{
}

FIrMetadataLoader::~FIrMetadataLoader()
{
}

EIrMetadataLoadResult FIrMetadataLoader::LoadFromMemory(const uint8* Data, int32_t Size, FIrMetadataContext& OutContext)
{
    /* 参数校验 */
    if (!Data || Size <= 0)
    {
        SetError(TEXT("LoadFromMemory: 输入数据为空或大小为零 "));
        return EIrMetadataLoadResult::InvalidFormat;
    }

    /* 解析 DLL 文件头 */
    if (!ParseHeader(Data, Size))
    {
        return EIrMetadataLoadResult::InvalidFormat;
    }

    /* 解析元数据段 */
    if (!ParseMetadataSection(Data, ParsedHeader, OutContext))
    {
        return EIrMetadataLoadResult::CorruptData;
    }

    return EIrMetadataLoadResult::Success;
}

EIrMetadataLoadResult FIrMetadataLoader::LoadFromFile(const FString& FilePath, FIrMetadataContext& OutContext)
{
    /* 读取文件到字节数组 */
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *FilePath))
    {
        SetError(FString::Printf(TEXT("LoadFromFile: 无法读取文件 %s "), *FilePath));
        return EIrMetadataLoadResult::InvalidFormat;
    }

    if (FileData.Num() == 0)
    {
        SetError(TEXT("LoadFromFile: 文件内容为空 "));
        return EIrMetadataLoadResult::InvalidFormat;
    }

    return LoadFromMemory(FileData.GetData(), FileData.Num(), OutContext);
}

FString FIrMetadataLoader::GetLastError() const
{
    return LastError;
}

bool FIrMetadataLoader::ParseHeader(const uint8* Data, int32_t Size)
{
    /* 数据至少要能容纳 FIrpDllHeader */
    if (Size < static_cast<int32_t>(sizeof(FIrpDllHeader)))
    {
        SetError(TEXT("ParseHeader: 数据大小不足以容纳 DLL 文件头 "));
        return false;
    }

    /* 拷贝文件头 */
    FMemory::Memcpy(&ParsedHeader, Data, sizeof(FIrpDllHeader));

    /* 校验魔数 */
    if (ParsedHeader.Magic != IR2CPP_DLL_MAGIC)
    {
        SetError(FString::Printf(TEXT("ParseHeader: 魔数不匹配，期望 0x%08X，实际 0x%08X "),
            IR2CPP_DLL_MAGIC, ParsedHeader.Magic));
        return false;
    }

    /* 校验版本号 */
    if (ParsedHeader.Version != IR2CPP_DLL_VERSION)
    {
        SetError(FString::Printf(TEXT("ParseHeader: 版本号不匹配，期望 %u，实际 %u "),
            IR2CPP_DLL_VERSION, ParsedHeader.Version));
        return false;
    }

    /* 校验文件总大小 */
    if (static_cast<int32_t>(ParsedHeader.TotalSize) > Size)
    {
        SetError(FString::Printf(TEXT("ParseHeader: 声明的文件总大小 %u 超出实际数据大小 %d "),
            ParsedHeader.TotalSize, Size));
        return false;
    }

    /* 校验各段偏移和大小的合理性 */
    auto ValidateSection = [&](uint32_t Offset, uint32_t SectionSize, const TCHAR* SectionName) -> bool
    {
        if (Offset + SectionSize > static_cast<uint32_t>(Size))
        {
            SetError(FString::Printf(TEXT("ParseHeader: %s 段偏移 %u + 大小 %u 超出数据范围 %d "),
                SectionName, Offset, SectionSize, Size));
            return false;
        }
        return true;
    };

    if (!ValidateSection(ParsedHeader.MetadataOffset, ParsedHeader.MetadataSize, TEXT("元数据"))) return false;
    if (!ValidateSection(ParsedHeader.IrCodeOffset, ParsedHeader.IrCodeSize, TEXT("IR代码"))) return false;
    if (!ValidateSection(ParsedHeader.StringTableOffset, ParsedHeader.StringTableSize, TEXT("字符串表"))) return false;

    return true;
}

bool FIrMetadataLoader::ParseMetadataSection(const uint8* Data, const FIrpDllHeader& Header, FIrMetadataContext& OutContext)
{
    /* 元数据段必须至少能容纳 FIrpMetadataSectionHeader */
    if (Header.MetadataSize < sizeof(FIrpMetadataSectionHeader))
    {
        SetError(TEXT("ParseMetadataSection: 元数据段大小不足以容纳段头 "));
        return false;
    }

    /* 读取元数据段头 */
    FIrpMetadataSectionHeader SectionHeader;
    FMemory::Memcpy(&SectionHeader, Data + Header.MetadataOffset, sizeof(FIrpMetadataSectionHeader));

    /* 解析字符串表（先解析，后续类型/方法/字段的名称都依赖字符串表） */
    if (!ParseStringTable(Data, Header.StringTableOffset, Header.StringTableSize, OutContext))
    {
        return false;
    }

    /* 解析 IR 代码段（先解析，方法定义的 IrCode 指针依赖此段） */
    if (!ParseIrCodeSection(Data, Header.IrCodeOffset, Header.IrCodeSize, OutContext))
    {
        return false;
    }

    /* 解析类型定义数组（先于方法和字段，因为方法/字段引用类型） */
    if (Header.TypeDefCount > 0)
    {
        if (!ParseTypeDefs(Data, Header.MetadataOffset + SectionHeader.TypeDefsOffset, Header.TypeDefCount, OutContext))
        {
            return false;
        }
    }

    /* 解析方法定义数组 */
    if (Header.MethodDefCount > 0)
    {
        if (!ParseMethodDefs(Data, Header.MetadataOffset + SectionHeader.MethodDefsOffset, Header.MethodDefCount, OutContext))
        {
            return false;
        }
    }

    /* 解析字段定义数组 */
    if (Header.FieldDefCount > 0)
    {
        if (!ParseFieldDefs(Data, Header.MetadataOffset + SectionHeader.FieldDefsOffset, Header.FieldDefCount, OutContext))
        {
            return false;
        }
    }

    /* 解析异常处理表 */
    if (Header.ExTableCount > 0)
    {
        if (!ParseExTables(Data, Header.MetadataOffset + SectionHeader.ExTablesOffset, Header.ExTableCount, OutContext))
        {
            return false;
        }
    }

    /* 建立类型间的父子关系和接口关系 */
    for (FIrTypeDef* TypeDef : OutContext.TypeDefs)
    {
        if (!TypeDef) continue;

        /* 设置父类型指针 */
        if (TypeDef->Parent == nullptr && TypeDef->TypeId > 0)
        {
            /* 查找父类型：通过名称中的基类信息，或由后续链接步骤处理 */
        }

        /* 建立类型名到ID映射 */
        OutContext.TypeNameToId.Add(TypeDef->Name, TypeDef->TypeId);
    }

    /* 建立方法名到ID映射 */
    for (FIrMethodDef* MethodDef : OutContext.MethodDefs)
    {
        if (!MethodDef) continue;
        OutContext.MethodNameToId.Add(MethodDef->Name, OutContext.MethodDefs.IndexOfByKey(MethodDef));
    }

    return true;
}

bool FIrMetadataLoader::ParseTypeDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext)
{
    /* 预分配空间 */
    if (OutContext.TypeDefs.Num() == 0)
    {
        OutContext.TypeDefs.SetNum(Count);
    }

    /* 计算固定大小类型定义数组之后的偏移，用于读取全局索引表 */
    int32_t FixedSizeArrayEnd = Offset + Count * sizeof(FIrpSerializedTypeDef);

    /* 读取全局索引表（紧跟在固定大小类型定义数组之后） */
    int32_t GlobalTableOffset = FixedSizeArrayEnd;

    /* 读取字段索引全局表 */
    int32_t FieldIndexCount = 0;
    const int32_t* FieldIndexTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&FieldIndexCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        FieldIndexTable = reinterpret_cast<const int32_t*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + FieldIndexCount * sizeof(int32_t);
    }

    /* 读取方法索引全局表 */
    int32_t MethodIndexCount = 0;
    const int32_t* MethodIndexTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&MethodIndexCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        MethodIndexTable = reinterpret_cast<const int32_t*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + MethodIndexCount * sizeof(int32_t);
    }

    /* 读取接口索引全局表 */
    int32_t InterfaceIndexCount = 0;
    const int32_t* InterfaceIndexTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&InterfaceIndexCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        InterfaceIndexTable = reinterpret_cast<const int32_t*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + InterfaceIndexCount * sizeof(int32_t);
    }

    /* 读取泛型参数索引全局表 */
    int32_t GenericArgIndexCount = 0;
    const int32_t* GenericArgIndexTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&GenericArgIndexCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        GenericArgIndexTable = reinterpret_cast<const int32_t*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + GenericArgIndexCount * sizeof(int32_t);
    }

    /* 逐个解析序列化类型定义 */
    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t TypeOffset = Offset + i * sizeof(FIrpSerializedTypeDef);

        /* 读取序列化类型定义 */
        FIrpSerializedTypeDef Serialized;
        FMemory::Memcpy(&Serialized, Data + TypeOffset, sizeof(FIrpSerializedTypeDef));

        /* 创建运行时类型定义 */
        FIrTypeDef* TypeDef = new FIrTypeDef();

        /* 从字符串表获取类型名 */
        TypeDef->Name = OutContext.GetString(Serialized.NameStringRef);

        /* 设置父类型索引（后续链接步骤中解析为指针） */
        if (Serialized.ParentTypeIndex >= 0 && Serialized.ParentTypeIndex < OutContext.TypeDefs.Num())
        {
            TypeDef->Parent = OutContext.TypeDefs[Serialized.ParentTypeIndex];
        }
        else
        {
            TypeDef->Parent = nullptr;
        }

        /* 设置基本属性 */
        TypeDef->Size = static_cast<uint32_t>(Serialized.InstanceSize);
        TypeDef->Flags = Serialized.Flags;
        TypeDef->TypeId = i;
        TypeDef->Alignment = Serialized.Alignment;

        /* 使用手动位解包读取布尔标志，与 IrSerializer 的位打包方式对齐
         * C++ 位域的内存布局是编译器相关的，直接使用位域成员可能导致跨编译器不一致
         * 因此将整个位域字节读取后手动解包，确保与编译器端序列化格式对齐
         * 位布局：bit0=bIsValueType, bit1=bIsAbstract, bit2=bIsInterface,
         *         bit3=bIsSealed, bit4=bIsEnum, bit5=bIsDelegate */
        uint8_t BoolFlags = 0;
        FMemory::Memcpy(&BoolFlags, &Serialized.bIsValueType, sizeof(uint8_t));
        TypeDef->bIsValueType = (BoolFlags & 0x01) != 0;
        TypeDef->bIsAbstract = (BoolFlags & 0x02) != 0;
        TypeDef->bIsInterface = (BoolFlags & 0x04) != 0;
        TypeDef->bIsSealed = (BoolFlags & 0x08) != 0;
        TypeDef->bIsEnum = (BoolFlags & 0x10) != 0;
        TypeDef->bIsDelegate = (BoolFlags & 0x20) != 0;

        TypeDef->bIsInitialized = false;
        TypeDef->UeClass = nullptr;
        TypeDef->GCDesc = nullptr;
        TypeDef->StaticFields = nullptr;

        /* 从全局接口索引表解析接口列表 */
        if (Serialized.InterfaceStartIndex >= 0 && InterfaceIndexTable != nullptr)
        {
            for (int32_t j = 0; j < Serialized.InterfaceCount; ++j)
            {
                int32_t InterfaceIdx = InterfaceIndexTable[Serialized.InterfaceStartIndex + j];
                if (InterfaceIdx >= 0 && InterfaceIdx < OutContext.TypeDefs.Num() && OutContext.TypeDefs[InterfaceIdx] != nullptr)
                {
                    TypeDef->Interfaces.Add(OutContext.TypeDefs[InterfaceIdx]);
                }
            }
        }

        /* 字段和方法将在 ParseFieldDefs/ParseMethodDefs 之后通过索引关联 */

        /* 存入上下文 */
        OutContext.TypeDefs[i] = TypeDef;
    }

    return true;
}

bool FIrMetadataLoader::ParseMethodDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext)
{
    /* 预分配空间 */
    if (OutContext.MethodDefs.Num() == 0)
    {
        OutContext.MethodDefs.SetNum(Count);
    }

    /* 计算固定大小方法定义数组之后的偏移，用于读取全局索引表 */
    int32_t FixedSizeArrayEnd = Offset + Count * sizeof(FIrpSerializedMethodDef);

    /* 读取全局索引表（紧跟在固定大小方法定义数组之后） */
    int32_t GlobalTableOffset = FixedSizeArrayEnd;

    /* 读取参数类型索引全局表 */
    int32_t ParamTypeIndexCount = 0;
    const int32_t* ParamTypeIndexTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&ParamTypeIndexCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        ParamTypeIndexTable = reinterpret_cast<const int32_t*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + ParamTypeIndexCount * sizeof(int32_t);
    }

    /* 读取异常处理器全局表 */
    int32_t ExHandlerCount = 0;
    const FIrpSerializedExHandler* ExHandlerTable = nullptr;
    {
        int32_t ReadOffset = GlobalTableOffset;
        FMemory::Memcpy(&ExHandlerCount, Data + ReadOffset, sizeof(int32_t));
        ReadOffset += sizeof(int32_t);
        ExHandlerTable = reinterpret_cast<const FIrpSerializedExHandler*>(Data + ReadOffset);
        GlobalTableOffset = ReadOffset + ExHandlerCount * sizeof(FIrpSerializedExHandler);
    }

    /* 逐个解析序列化方法定义 */
    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t MethodOffset = Offset + i * sizeof(FIrpSerializedMethodDef);

        /* 读取序列化方法定义 */
        FIrpSerializedMethodDef Serialized;
        FMemory::Memcpy(&Serialized, Data + MethodOffset, sizeof(FIrpSerializedMethodDef));

        /* 创建运行时方法定义 */
        FIrMethodDef* MethodDef = new FIrMethodDef();

        /* 从字符串表获取方法名 */
        MethodDef->Name = OutContext.GetString(Serialized.NameStringRef);

        /* 设置签名索引 */
        MethodDef->SignatureIndex = Serialized.DeclaringTypeIndex;

        /* 设置 IR 代码指针 */
        if (Serialized.IrCodeOffset >= 0 && Serialized.IrCodeSize > 0 && IrCodeBase != nullptr)
        {
            MethodDef->IrCode = const_cast<uint8*>(IrCodeBase + Serialized.IrCodeOffset);
            MethodDef->IrCodeSize = static_cast<uint32_t>(Serialized.IrCodeSize);
            MethodDef->bIsHotUpdate = true;
        }
        else
        {
            MethodDef->IrCode = nullptr;
            MethodDef->IrCodeSize = 0;
            MethodDef->bIsHotUpdate = false;
        }

        /* 设置基本属性 */
        MethodDef->LocalCount = static_cast<uint16_t>(Serialized.LocalCount);
        MethodDef->ParamCount = static_cast<uint16_t>(Serialized.ParamCount);
        MethodDef->RegCount = static_cast<uint16_t>(Serialized.RegCount);
        MethodDef->Slot = Serialized.Slot;
        MethodDef->Flags = Serialized.Flags;

        /* 初始化 DHE 执行模式：有 IR 代码的方法默认为解释器模式，否则为 AOT 模式 */
        MethodDef->ExecMode = MethodDef->bIsHotUpdate
            ? EIrMethodExecMode::Interpreter
            : EIrMethodExecMode::Aot;
        MethodDef->MethodSignatureHash = 0;

        /* 解析方法标志 */
        MethodDef->bIsStatic = (Serialized.Flags & 0x0010) != 0;
        MethodDef->bIsVirtual = (Serialized.Flags & 0x0040) != 0;

        /* 设置返回类型（从序列化数据读取） */
        MethodDef->ReturnType = (Serialized.ReturnTypeIndex >= 0)
            ? static_cast<EIrTypeKind>(Serialized.ReturnTypeIndex)
            : EIrTypeKind::Void;

        /* 设置声明类型指针 */
        int32_t DeclaringTypeIndex = Serialized.DeclaringTypeIndex;
        if (DeclaringTypeIndex >= 0 && DeclaringTypeIndex < OutContext.TypeDefs.Num())
        {
            MethodDef->DeclaringType = OutContext.TypeDefs[DeclaringTypeIndex];
        }
        else
        {
            MethodDef->DeclaringType = nullptr;
        }

        /* 从全局异常处理器表解析异常处理器 */
        if (Serialized.ExHandlerStartIndex >= 0 && ExHandlerTable != nullptr)
        {
            for (int32_t j = 0; j < Serialized.ExHandlerCount; ++j)
            {
                MethodDef->ExHandlers.Add(ExHandlerTable[Serialized.ExHandlerStartIndex + j]);
            }
        }

        /* 存入上下文 */
        OutContext.MethodDefs[i] = MethodDef;

        /* 关联方法到声明类型 */
        if (DeclaringTypeIndex >= 0 && DeclaringTypeIndex < OutContext.TypeDefs.Num()
            && OutContext.TypeDefs[DeclaringTypeIndex] != nullptr)
        {
            OutContext.TypeDefs[DeclaringTypeIndex]->Methods.Add(MethodDef);
        }
    }

    return true;
}

bool FIrMetadataLoader::ParseFieldDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext)
{
    /* 预分配空间 */
    if (OutContext.FieldDefs.Num() == 0)
    {
        OutContext.FieldDefs.SetNum(Count);
    }

    /* 逐个解析序列化字段定义 */
    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t FieldOffset = Offset + i * sizeof(FIrpSerializedFieldDef);

        /* 读取序列化字段定义 */
        FIrpSerializedFieldDef Serialized;
        FMemory::Memcpy(&Serialized, Data + FieldOffset, sizeof(FIrpSerializedFieldDef));

        /* 创建运行时字段定义 */
        FIrFieldDef* FieldDef = new FIrFieldDef();

        /* 从字符串表获取字段名 */
        FieldDef->Name = OutContext.GetString(Serialized.NameStringRef);

        /* 设置声明类型指针 */
        int32_t DeclaringTypeIndex = Serialized.DeclaringTypeIndex;
        if (DeclaringTypeIndex >= 0 && DeclaringTypeIndex < OutContext.TypeDefs.Num())
        {
            FieldDef->DeclaringType = OutContext.TypeDefs[DeclaringTypeIndex];
        }
        else
        {
            FieldDef->DeclaringType = nullptr;
        }

        /* 设置字段属性 */
        FieldDef->FieldTypeIndex = Serialized.FieldTypeIndex;
        FieldDef->Offset = Serialized.Offset;
        FieldDef->Flags = Serialized.Flags;

        /* 解析字段标志 */
        FieldDef->bIsStatic = (Serialized.Flags & 0x0010) != 0;
        FieldDef->bIsReference = (Serialized.Flags & 0x0080) != 0;

        /* 存入上下文 */
        OutContext.FieldDefs[i] = FieldDef;

        /* 关联字段到声明类型 */
        if (FieldDef->DeclaringType != nullptr)
        {
            FieldDef->DeclaringType->Fields.Add(FieldDef);
        }
    }

    return true;
}

bool FIrMetadataLoader::ParseExTables(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext)
{
    /* 逐个解析异常处理表项 */
    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t ExOffset = Offset + i * sizeof(FIrpSerializedExHandler);

        /* 读取序列化异常处理表项 */
        FIrpSerializedExHandler Serialized;
        FMemory::Memcpy(&Serialized, Data + ExOffset, sizeof(FIrpSerializedExHandler));

        /* 将异常处理表项关联到对应方法 */
        /* 遍历所有方法，找到包含此异常处理器的方法 */
        for (FIrMethodDef* MethodDef : OutContext.MethodDefs)
        {
            if (!MethodDef) continue;

            /* 检查异常处理器的偏移是否在此方法的 IR 代码范围内 */
            if (MethodDef->IrCode != nullptr && MethodDef->IrCodeSize > 0)
            {
                int32_t IrStart = static_cast<int32_t>(MethodDef->IrCode - IrCodeBase);
                int32_t IrEnd = IrStart + static_cast<int32_t>(MethodDef->IrCodeSize);

                if (Serialized.TryStart >= IrStart && Serialized.TryStart < IrEnd)
                {
                    MethodDef->ExHandlers.Add(Serialized);
                    break;
                }
            }
        }
    }

    return true;
}

bool FIrMetadataLoader::ParseStringTable(const uint8* Data, int32_t Offset, int32_t Size, FIrMetadataContext& OutContext)
{
    if (Size <= 0)
    {
        return true;
    }

    /* 保存字符串表基指针 */
    StringTableBase = Data + Offset;

    /* 字符串表格式：连续的以 null 结尾的 UTF-8 字符串 */
    int32_t Pos = 0;
    while (Pos < Size)
    {
        /* 查找当前字符串的结束位置（null 终止符） */
        int32_t StrStart = Pos;
        int32_t StrLen = 0;
        while (Pos < Size && Data[Offset + Pos] != 0)
        {
            ++Pos;
            ++StrLen;
        }

        /* 提取字符串 */
        if (StrLen > 0)
        {
            /* 将 UTF-8 字符串转换为 FString */
            FString Str(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Data + Offset + StrStart)));
            OutContext.StringTable.Add(Str);
        }
        else
        {
            OutContext.StringTable.Add(FString());
        }

        /* 跳过 null 终止符 */
        ++Pos;
    }

    return true;
}

bool FIrMetadataLoader::ParseIrCodeSection(const uint8* Data, int32_t Offset, int32_t Size, FIrMetadataContext& OutContext)
{
    if (Size <= 0)
    {
        IrCodeBase = nullptr;
        return true;
    }

    /* 保存 IR 代码段基指针（指向加载的内存区域内部，不拥有所有权） */
    IrCodeBase = Data + Offset;

    return true;
}

void FIrMetadataLoader::SetError(const FString& Error)
{
    LastError = Error;
}
