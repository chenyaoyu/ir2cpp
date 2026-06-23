#include "ir2cpp/PeMetadataParser.h"

namespace ir2cpp
{

    /** 构造函数 */
    FPeMetadataParser::FPeMetadataParser()
        : MetadataOffset_(0)
        , MetadataSize_(0)
        , StringsHeapOffset_(0)
        , StringsHeapSize_(0)
        , BlobHeapOffset_(0)
        , BlobHeapSize_(0)
        , GuidHeapOffset_(0)
        , GuidHeapSize_(0)
        , UsHeapOffset_(0)
        , UsHeapSize_(0)
        , TablesHeapOffset_(0)
        , TablesHeapSize_(0)
        , ValidTables_(0)
        , HeapSizes_(0)
    {
        memset(&DosHeader_, 0, sizeof(DosHeader_));
        memset(&CoffHeader_, 0, sizeof(CoffHeader_));
        memset(&OptionalHeader_, 0, sizeof(OptionalHeader_));
        memset(&CliHeader_, 0, sizeof(CliHeader_));
        memset(TableRowCounts_, 0, sizeof(TableRowCounts_));
    }

    /** 析构函数 */
    FPeMetadataParser::~FPeMetadataParser()
    {
    }

    /** 重置所有解析状态 */
    void FPeMetadataParser::Reset()
    {
        FileData_.clear();
        MetadataOffset_ = 0;
        MetadataSize_ = 0;
        StringsHeapOffset_ = 0;
        StringsHeapSize_ = 0;
        BlobHeapOffset_ = 0;
        BlobHeapSize_ = 0;
        GuidHeapOffset_ = 0;
        GuidHeapSize_ = 0;
        UsHeapOffset_ = 0;
        UsHeapSize_ = 0;
        TablesHeapOffset_ = 0;
        TablesHeapSize_ = 0;
        ValidTables_ = 0;
        HeapSizes_ = 0;

        memset(&DosHeader_, 0, sizeof(DosHeader_));
        memset(&CoffHeader_, 0, sizeof(CoffHeader_));
        memset(&OptionalHeader_, 0, sizeof(OptionalHeader_));
        memset(&CliHeader_, 0, sizeof(CliHeader_));
        memset(TableRowCounts_, 0, sizeof(TableRowCounts_));

        SectionHeaders_.clear();
        ModuleDefs_.clear();
        TypeRefs_.clear();
        TypeDefs_.clear();
        FieldDefs_.clear();
        MethodDefs_.clear();
        ParamDefs_.clear();
        InterfaceImpls_.clear();
        MemberRefs_.clear();
        Constants_.clear();
        CustomAttributes_.clear();
        FieldMarshals_.clear();
        DeclSecurities_.clear();
        ClassLayouts_.clear();
        FieldLayouts_.clear();
        StandAloneSigs_.clear();
        EventMaps_.clear();
        EventDefs_.clear();
        PropertyMaps_.clear();
        PropertyDefs_.clear();
        MethodSemantics_.clear();
        MethodImpls_.clear();
        ModuleRefs_.clear();
        TypeSpecs_.clear();
        ImplMaps_.clear();
        FieldRvas_.clear();
        AssemblyDefs_.clear();
        AssemblyRefs_.clear();
        GenericParams_.clear();
        MethodSpecs_.clear();
        GenericParamConstraints_.clear();
    }

    /** 从文件解析.NET程序集DLL */
    bool FPeMetadataParser::ParseFromFile(const FString& FilePath)
    {
        Reset();

        /* 读取文件全部内容到内存 */
        std::ifstream File(FilePath, std::ios::binary | std::ios::ate);
        if (!File.is_open())
        {
            return false;
        }

        auto FileSize = File.tellg();
        File.seekg(0, std::ios::beg);

        FileData_.resize(static_cast<size_t>(FileSize));
        if (!File.read(reinterpret_cast<char*>(FileData_.data()), FileData_.size()))
        {
            FileData_.clear();
            return false;
        }
        File.close();

        /* 解析PE头 */
        if (!ParsePeHeaders())
        {
            return false;
        }

        /* 解析节头 */
        if (!ParseSectionHeaders())
        {
            return false;
        }

        /* 解析CLI头 */
        if (!ParseCliHeader())
        {
            return false;
        }

        /* 解析元数据头 */
        if (!ParseMetadataHeader())
        {
            return false;
        }

        /* 解析流头 */
        if (!ParseStreamHeaders())
        {
            return false;
        }

        /* 解析元数据表 */
        if (!ParseTables())
        {
            return false;
        }

        return true;
    }

    /** 从内存数据解析.NET程序集DLL */
    bool FPeMetadataParser::ParseFromMemory(const TArray<uint8_t>& Data)
    {
        Reset();
        FileData_ = Data;

        if (!ParsePeHeaders())
        {
            return false;
        }

        if (!ParseSectionHeaders())
        {
            return false;
        }

        if (!ParseCliHeader())
        {
            return false;
        }

        if (!ParseMetadataHeader())
        {
            return false;
        }

        if (!ParseStreamHeaders())
        {
            return false;
        }

        if (!ParseTables())
        {
            return false;
        }

        return true;
    }

    /** 获取类型定义列表 */
    const TArray<FTypeDefRow>& FPeMetadataParser::GetTypeDefs() const
    {
        return TypeDefs_;
    }

    /** 获取方法定义列表 */
    const TArray<FMethodDefRow>& FPeMetadataParser::GetMethodDefs() const
    {
        return MethodDefs_;
    }

    /** 获取字段定义列表 */
    const TArray<FFieldDefRow>& FPeMetadataParser::GetFieldDefs() const
    {
        return FieldDefs_;
    }

    /** 获取类型引用列表 */
    const TArray<FTypeRefRow>& FPeMetadataParser::GetTypeRefs() const
    {
        return TypeRefs_;
    }

    /** 获取成员引用列表 */
    const TArray<FMemberRefRow>& FPeMetadataParser::GetMemberRefs() const
    {
        return MemberRefs_;
    }

    /** 获取类型规范列表 */
    const TArray<FTypeSpecRow>& FPeMetadataParser::GetTypeSpecs() const
    {
        return TypeSpecs_;
    }

    /** 获取方法规范列表 */
    const TArray<FMethodSpecRow>& FPeMetadataParser::GetMethodSpecs() const
    {
        return MethodSpecs_;
    }

    /** 获取独立签名列表 */
    const TArray<FStandAloneSigRow>& FPeMetadataParser::GetStandAloneSigs() const
    {
        return StandAloneSigs_;
    }

    /** 获取泛型参数列表 */
    const TArray<FGenericParamRow>& FPeMetadataParser::GetGenericParams() const
    {
        return GenericParams_;
    }

    /** 获取接口实现列表 */
    const TArray<FInterfaceImplRow>& FPeMetadataParser::GetInterfaceImpls() const
    {
        return InterfaceImpls_;
    }

    /** 获取参数定义列表 */
    const TArray<FParamDefRow>& FPeMetadataParser::GetParamDefs() const
    {
        return ParamDefs_;
    }

    /** 获取程序集引用列表 */
    const TArray<FAssemblyRefRow>& FPeMetadataParser::GetAssemblyRefs() const
    {
        return AssemblyRefs_;
    }

    /** 获取常量列表 */
    const TArray<FConstantRow>& FPeMetadataParser::GetConstants() const
    {
        return Constants_;
    }

    /** 获取自定义属性列表 */
    const TArray<FCustomAttributeRow>& FPeMetadataParser::GetCustomAttributes() const
    {
        return CustomAttributes_;
    }

    /** 获取类布局列表（ClassLayout 表，对应 StructLayout 的 Pack 和 Size） */
    const TArray<FClassLayoutRow>& FPeMetadataParser::GetClassLayouts() const
    {
        return ClassLayouts_;
    }

    /** 获取字段布局列表（FieldLayout 表，对应 LayoutKind.Explicit 的字段偏移） */
    const TArray<FFieldLayoutRow>& FPeMetadataParser::GetFieldLayouts() const
    {
        return FieldLayouts_;
    }

    /** 从#Strings堆读取字符串 */
    FString FPeMetadataParser::GetString(int32_t Index) const
    {
        if (Index < 0 || StringsHeapSize_ <= 0)
        {
            return "";
        }

        int32_t AbsoluteOffset = MetadataOffset_ + StringsHeapOffset_ + Index;
        if (AbsoluteOffset < 0 || AbsoluteOffset >= static_cast<int32_t>(FileData_.size()))
        {
            return "";
        }

        /* #Strings堆中的字符串以null结尾 */
        FString Result;
        int32_t Pos = AbsoluteOffset;
        while (Pos < static_cast<int32_t>(FileData_.size()) && FileData_[Pos] != 0)
        {
            Result += static_cast<char>(FileData_[Pos]);
            Pos++;
        }

        return Result;
    }

    /** 从#US堆读取用户字符串 */
    FString FPeMetadataParser::GetUserString(int32_t Index) const
    {
        if (Index < 0 || UsHeapSize_ <= 0)
        {
            return "";
        }

        int32_t AbsoluteOffset = MetadataOffset_ + UsHeapOffset_ + Index;
        if (AbsoluteOffset < 0 || AbsoluteOffset >= static_cast<int32_t>(FileData_.size()))
        {
            return "";
        }

        /* #US堆中的用户字符串以压缩长度开头，后跟UTF-16LE字符和一个尾部字节 */
        int32_t Offset = AbsoluteOffset;
        uint32_t ByteCount = DecodeCompressedUInt(FileData_, Offset);

        if (ByteCount == 0 || Offset + static_cast<int32_t>(ByteCount) > static_cast<int32_t>(FileData_.size()))
        {
            return "";
        }

        /* 实际UTF-16字符数 = ByteCount - 1（最后一个字节是标志位） */
        uint32_t CharCount = (ByteCount > 0) ? (ByteCount - 1) / 2 : 0;

        FString Result;
        for (uint32_t i = 0; i < CharCount; ++i)
        {
            int32_t CharPos = Offset + static_cast<int32_t>(i * 2);
            if (CharPos + 1 < static_cast<int32_t>(FileData_.size()))
            {
                uint16_t Ch = static_cast<uint16_t>(FileData_[CharPos])
                    | (static_cast<uint16_t>(FileData_[CharPos + 1]) << 8);
                /* 简单处理：只处理ASCII范围字符 */
                if (Ch < 0x80)
                {
                    Result += static_cast<char>(Ch);
                }
                else
                {
                    /* 非ASCII字符用?替代 */
                    Result += '?';
                }
            }
        }

        return Result;
    }

    /** 从#Blob堆读取Blob数据 */
    TArray<uint8_t> FPeMetadataParser::GetBlob(int32_t Index) const
    {
        TArray<uint8_t> Result;

        if (Index < 0 || BlobHeapSize_ <= 0)
        {
            return Result;
        }

        int32_t AbsoluteOffset = MetadataOffset_ + BlobHeapOffset_ + Index;
        if (AbsoluteOffset < 0 || AbsoluteOffset >= static_cast<int32_t>(FileData_.size()))
        {
            return Result;
        }

        /* Blob以压缩长度开头 */
        int32_t Offset = AbsoluteOffset;
        uint32_t BlobLength = DecodeCompressedUInt(FileData_, Offset);

        if (Offset + static_cast<int32_t>(BlobLength) > static_cast<int32_t>(FileData_.size()))
        {
            return Result;
        }

        Result.resize(BlobLength);
        if (BlobLength > 0)
        {
            memcpy(Result.data(), &FileData_[Offset], BlobLength);
        }

        return Result;
    }

    /** 将元数据token转换为行索引 */
    int32_t FPeMetadataParser::TokenToRowIndex(uint32_t Token) const
    {
        uint8_t TableIndex = static_cast<uint8_t>((Token >> 24) & 0xFF);
        uint32_t Row = Token & 0x00FFFFFF;

        if (TableIndex >= MAX_METADATA_TABLES || Row == 0)
        {
            return -1;
        }

        /* 元数据行号从1开始，转换为0-based索引 */
        return static_cast<int32_t>(Row) - 1;
    }

    /** 获取方法体字节码 */
    bool FPeMetadataParser::GetMethodBody(int32_t MethodIndex, TArray<uint8_t>& OutBody) const
    {
        OutBody.clear();

        if (MethodIndex < 0 || MethodIndex >= static_cast<int32_t>(MethodDefs_.size()))
        {
            return false;
        }

        int32_t Rva = MethodDefs_[MethodIndex].Rva;
        if (Rva == 0)
        {
            /* RVA为0表示无方法体（如抽象方法或P/Invoke方法） */
            return false;
        }

        int32_t FileOffset = RvaToFileOffset(Rva);
        if (FileOffset < 0 || FileOffset >= static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        uint8_t FirstByte = FileData_[FileOffset];

        if ((FirstByte & 0x03) == METHOD_TINY_FORMAT)
        {
            /* Tiny格式：1字节头，低6位为代码大小 */
            int32_t CodeSize = (FirstByte >> 2) & 0x3F;
            int32_t CodeOffset = FileOffset + 1;

            if (CodeOffset + CodeSize > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            /* 输出包含头和代码的完整方法体 */
            OutBody.resize(1 + CodeSize);
            OutBody[0] = FirstByte;
            if (CodeSize > 0)
            {
                memcpy(&OutBody[1], &FileData_[CodeOffset], CodeSize);
            }
            return true;
        }
        else if ((FirstByte & 0x03) == METHOD_FAT_FORMAT)
        {
            /* Fat格式：12字节头 */
            if (FileOffset + 12 > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            uint16_t HeaderWord = ReadUInt16(FileOffset);
            uint16_t Flags = (HeaderWord >> 12) & 0x0FFF;
            uint16_t HeaderDwordCount = HeaderWord & 0x0FFF;

            /* 读取最大栈深度 */
            /* uint16_t MaxStack = ReadUInt16(FileOffset + 2); */

            /* 读取代码大小 */
            int32_t CodeSize = static_cast<int32_t>(ReadUInt32(FileOffset + 4));

            /* 读取LocalVarSig token */
            /* uint32_t LocalVarSigToken = ReadUInt32(FileOffset + 8); */

            int32_t HeaderSize = HeaderDwordCount * 4;
            int32_t CodeOffset = FileOffset + HeaderSize;

            if (CodeOffset + CodeSize > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            /* 计算方法体总大小（头 + 代码 + 可能的异常处理节） */
            int32_t TotalBodySize = HeaderSize + CodeSize;

            /* 检查是否有MoreSects（异常处理节） */
            if ((Flags & METHOD_FAT_MORE_SECTS) != 0)
            {
                /* 异常处理节紧跟代码之后，需对齐到4字节 */
                int32_t EhOffset = CodeOffset + CodeSize;
                /* 对齐到4字节 */
                while (EhOffset < static_cast<int32_t>(FileData_.size()) && (EhOffset & 0x03) != 0)
                {
                    EhOffset++;
                }

                /* 读取异常处理节直到没有MoreSects标志 */
                while (EhOffset + 4 <= static_cast<int32_t>(FileData_.size()))
                {
                    uint8_t SectionKind = FileData_[EhOffset];
                    int32_t SectionSize = 0;

                    if ((SectionKind & 0x40) != 0)
                    {
                        /* Fat格式异常处理节 */
                        SectionSize = static_cast<int32_t>(FileData_[EhOffset + 1])
                            | (static_cast<int32_t>(FileData_[EhOffset + 2]) << 8)
                            | (static_cast<int32_t>(FileData_[EhOffset + 3]) << 16);
                        EhOffset += 4 + SectionSize;
                    }
                    else
                    {
                        /* Small格式异常处理节 */
                        SectionSize = static_cast<int32_t>(FileData_[EhOffset + 1]);
                        EhOffset += 2 + SectionSize;
                    }

                    TotalBodySize = EhOffset - FileOffset;

                    /* 检查MoreSects标志 */
                    if ((SectionKind & 0x80) == 0)
                    {
                        break;
                    }
                }
            }

            /* 限制总大小不超过文件范围 */
            if (FileOffset + TotalBodySize > static_cast<int32_t>(FileData_.size()))
            {
                TotalBodySize = static_cast<int32_t>(FileData_.size()) - FileOffset;
            }

            OutBody.resize(TotalBodySize);
            memcpy(OutBody.data(), &FileData_[FileOffset], TotalBodySize);
            return true;
        }

        return false;
    }

    /** 解析TypeDefOrRef编码索引，解析为类型全名 */
    FString FPeMetadataParser::ResolveTypeName(int32_t TypeDefOrRefIndex) const
    {
        if (TypeDefOrRefIndex == 0)
        {
            return "";
        }

        /* 解码TypeDefOrRef编码索引：2位标签 */
        int32_t Tag = TypeDefOrRefIndex & 0x03;
        int32_t Index = TypeDefOrRefIndex >> 2;

        switch (Tag)
        {
        case 0: /* TypeDef */
        {
            int32_t RowIdx = Index - 1;
            if (RowIdx >= 0 && RowIdx < static_cast<int32_t>(TypeDefs_.size()))
            {
                FString Name = GetString(TypeDefs_[RowIdx].TypeNameIndex);
                FString Namespace = GetString(TypeDefs_[RowIdx].TypeNamespaceIndex);
                if (!Namespace.empty())
                {
                    return Namespace + "." + Name;
                }
                return Name;
            }
            break;
        }
        case 1: /* TypeRef */
        {
            int32_t RowIdx = Index - 1;
            if (RowIdx >= 0 && RowIdx < static_cast<int32_t>(TypeRefs_.size()))
            {
                FString Name = GetString(TypeRefs_[RowIdx].TypeNameIndex);
                FString Namespace = GetString(TypeRefs_[RowIdx].TypeNamespaceIndex);
                if (!Namespace.empty())
                {
                    return Namespace + "." + Name;
                }
                return Name;
            }
            break;
        }
        case 2: /* TypeSpec */
        {
            int32_t RowIdx = Index - 1;
            if (RowIdx >= 0 && RowIdx < static_cast<int32_t>(TypeSpecs_.size()))
            {
                /* TypeSpec的类型名需要解析签名Blob，此处返回占位符 */
                return "<TypeSpec>";
            }
            break;
        }
        default:
            break;
        }

        return "";
    }

    /** 解析MemberRef，获取成员名、声明类型和签名 */
    bool FPeMetadataParser::ResolveMemberRef(int32_t MemberRefIndex, FString& OutName,
        FString& OutDeclaringType, TArray<uint8_t>& OutSignature) const
    {
        if (MemberRefIndex < 0 || MemberRefIndex >= static_cast<int32_t>(MemberRefs_.size()))
        {
            return false;
        }

        const FMemberRefRow& Row = MemberRefs_[MemberRefIndex];
        OutName = GetString(Row.NameIndex);
        OutDeclaringType = ResolveTypeName(Row.ClassIndex);
        OutSignature = GetBlob(Row.SignatureIndex);

        return true;
    }

    /** 解析LocalVarSig Blob获取局部变量类型信息 */
    bool FPeMetadataParser::ParseLocalVarSig(int32_t BlobIndex, TArray<uint8_t>& OutLocalTypes) const
    {
        OutLocalTypes.clear();

        TArray<uint8_t> Blob = GetBlob(BlobIndex);
        if (Blob.size() < 2)
        {
            return false;
        }

        /* LocalVarSig格式：0x07 Count Type1 Type2 ... */
        if (Blob[0] != 0x07)
        {
            return false;
        }

        /* 读取局部变量数量（压缩整数） */
        int32_t Offset = 1;
        int32_t Count = 0;
        if (Offset < static_cast<int32_t>(Blob.size()))
        {
            /* 简单处理：假设Count为1字节 */
            Count = static_cast<int32_t>(Blob[Offset]);
            Offset++;
        }

        /* 读取各局部变量类型 */
        for (int32_t i = 0; i < Count && Offset < static_cast<int32_t>(Blob.size()); ++i)
        {
            uint8_t TypeCode = Blob[Offset];
            OutLocalTypes.push_back(TypeCode);

            /* 跳过类型编码 */
            if (TypeCode == 0x0E || TypeCode == 0x11 || TypeCode == 0x12)
            {
                /* ELEMENT_TYPE_VALUETYPE / ELEMENT_TYPE_CLASS / ELEMENT_TYPE_VAR */
                /* 后跟压缩整数（TypeDefOrRefOrSpecEncoded） */
                Offset++;
                while (Offset < static_cast<int32_t>(Blob.size())
                    && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (TypeCode == 0x0D)
            {
                /* ELEMENT_TYPE_SZARRAY 后跟元素类型 */
                Offset++;
                /* 递归处理元素类型（简化：只读取一个字节） */
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    OutLocalTypes.push_back(Blob[Offset]);
                    Offset++;
                }
            }
            else if (TypeCode == 0x0F)
            {
                /* ELEMENT_TYPE_GENERICINST 后跟类/值类型+TypeDefOrRef+参数数量+参数 */
                Offset++;
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    OutLocalTypes.push_back(Blob[Offset]); /* 类或值类型标志 */
                    Offset++;
                }
                /* 跳过TypeDefOrRef编码 */
                while (Offset < static_cast<int32_t>(Blob.size())
                    && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
                /* 读取泛型参数数量 */
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    int32_t GenArgCount = static_cast<int32_t>(Blob[Offset]);
                    Offset++;
                    /* 跳过各泛型参数类型 */
                    for (int32_t g = 0; g < GenArgCount && Offset < static_cast<int32_t>(Blob.size()); ++g)
                    {
                        Offset++;
                    }
                }
            }
            else if (TypeCode == 0x0C)
            {
                /* ELEMENT_TYPE_PTR 后跟修饰类型 */
                Offset++;
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    OutLocalTypes.push_back(Blob[Offset]);
                    Offset++;
                }
            }
            else if (TypeCode == 0x10)
            {
                /* ELEMENT_TYPE_MVAR 方法泛型参数 */
                Offset++;
                while (Offset < static_cast<int32_t>(Blob.size())
                    && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (TypeCode == 0x1D)
            {
                /* ELEMENT_TYPE_CMOD_REQD / ELEMENT_TYPE_CMOD_OPT */
                Offset++;
                while (Offset < static_cast<int32_t>(Blob.size())
                    && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (TypeCode == 0x1E)
            {
                /* ELEMENT_TYPE_CMOD_OPT */
                Offset++;
                while (Offset < static_cast<int32_t>(Blob.size())
                    && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (TypeCode == 0x1C)
            {
                /* ELEMENT_TYPE_PINNED 后跟实际类型 */
                Offset++;
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    OutLocalTypes.push_back(Blob[Offset]);
                    Offset++;
                }
            }
            else
            {
                /* 基本类型（I4, I8, R4, R8等）只需1字节 */
                Offset++;
            }
        }

        return true;
    }

    /** 解析方法签名Blob */
    bool FPeMetadataParser::ParseMethodSignature(int32_t BlobIndex, TArray<uint8_t>& OutParamTypes,
        uint8_t& OutReturnType) const
    {
        OutParamTypes.clear();
        OutReturnType = 0;

        TArray<uint8_t> Blob = GetBlob(BlobIndex);
        if (Blob.size() < 2)
        {
            return false;
        }

        int32_t Offset = 0;
        uint8_t CallingConv = Blob[Offset++];

        /* 检查方法签名标志 */
        bool bHasThis = (CallingConv & 0x20) != 0;
        bool bGeneric = (CallingConv & 0x10) != 0;
        /* 避免未使用变量警告 */
        (void)bHasThis;

        /* 如果是泛型方法，读取泛型参数数量 */
        if (bGeneric && Offset < static_cast<int32_t>(Blob.size()))
        {
            /* GenParamCount（压缩整数） */
            while (Offset < static_cast<int32_t>(Blob.size()) && (Blob[Offset] & 0x80) != 0)
            {
                Offset++;
            }
            if (Offset < static_cast<int32_t>(Blob.size()))
            {
                Offset++;
            }
        }

        /* 读取参数数量 */
        int32_t ParamCount = 0;
        if (Offset < static_cast<int32_t>(Blob.size()))
        {
            ParamCount = static_cast<int32_t>(Blob[Offset]);
            Offset++;
        }

        /* 读取返回类型 */
        if (Offset < static_cast<int32_t>(Blob.size()))
        {
            OutReturnType = Blob[Offset];
            Offset++;

            /* 如果返回类型是编码类型，跳过压缩整数 */
            if (OutReturnType == 0x0E || OutReturnType == 0x11 || OutReturnType == 0x12)
            {
                while (Offset < static_cast<int32_t>(Blob.size()) && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (OutReturnType == 0x0D)
            {
                /* SZARRAY后跟元素类型 */
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (OutReturnType == 0x0F)
            {
                /* GENERICINST */
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++; /* 类/值类型标志 */
                }
                while (Offset < static_cast<int32_t>(Blob.size()) && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
        }

        /* 读取各参数类型 */
        for (int32_t i = 0; i < ParamCount && Offset < static_cast<int32_t>(Blob.size()); ++i)
        {
            uint8_t ParamType = Blob[Offset];
            OutParamTypes.push_back(ParamType);
            Offset++;

            /* 跳过编码类型的压缩整数 */
            if (ParamType == 0x0E || ParamType == 0x11 || ParamType == 0x12)
            {
                while (Offset < static_cast<int32_t>(Blob.size()) && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (ParamType == 0x0D)
            {
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
            else if (ParamType == 0x0F)
            {
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
                while (Offset < static_cast<int32_t>(Blob.size()) && (Blob[Offset] & 0x80) != 0)
                {
                    Offset++;
                }
                if (Offset < static_cast<int32_t>(Blob.size()))
                {
                    Offset++;
                }
            }
        }

        return true;
    }

    /** 获取指定表的行数 */
    int32_t FPeMetadataParser::GetTableRowCount(int32_t TableIndex) const
    {
        if (TableIndex < 0 || TableIndex >= MAX_METADATA_TABLES)
        {
            return 0;
        }
        return TableRowCounts_[TableIndex];
    }

    /** 解析PE文件头 */
    bool FPeMetadataParser::ParsePeHeaders()
    {
        if (FileData_.size() < sizeof(FPeDosHeader))
        {
            return false;
        }

        /* 读取DOS头 */
        memcpy(&DosHeader_, FileData_.data(), sizeof(FPeDosHeader));

        /* 验证MZ签名 */
        if (DosHeader_.e_magic != PE_DOS_MAGIC)
        {
            return false;
        }

        /* 验证PE签名 */
        int32_t PeOffset = DosHeader_.e_lfanew;
        if (PeOffset < 0 || PeOffset + 4 > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        uint32_t PeSignature = ReadUInt32(PeOffset);
        if (PeSignature != PE_SIGNATURE)
        {
            return false;
        }

        /* 读取COFF头 */
        int32_t CoffOffset = PeOffset + 4;
        if (CoffOffset + sizeof(FPeCoffHeader) > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        CoffHeader_.Machine = ReadUInt16(CoffOffset);
        CoffHeader_.NumberOfSections = ReadUInt16(CoffOffset + 2);
        CoffHeader_.TimeDateStamp = ReadUInt32(CoffOffset + 4);
        CoffHeader_.PointerToSymbolTable = ReadUInt32(CoffOffset + 8);
        CoffHeader_.NumberOfSymbols = ReadUInt32(CoffOffset + 12);
        CoffHeader_.SizeOfOptionalHeader = ReadUInt16(CoffOffset + 16);
        CoffHeader_.Characteristics = ReadUInt16(CoffOffset + 18);

        /* 读取可选头 */
        int32_t OptionalOffset = CoffOffset + 20;
        if (OptionalOffset + 2 > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        OptionalHeader_.Magic = ReadUInt16(OptionalOffset);

        if (OptionalHeader_.Magic == PE_OPTIONAL_MAGIC_PE32)
        {
            /* PE32格式 */
            if (OptionalOffset + 96 > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            OptionalHeader_.MajorLinkerVersion = FileData_[OptionalOffset + 2];
            OptionalHeader_.MinorLinkerVersion = FileData_[OptionalOffset + 3];
            OptionalHeader_.SizeOfCode = ReadUInt32(OptionalOffset + 4);
            OptionalHeader_.SizeOfInitializedData = ReadUInt32(OptionalOffset + 8);
            OptionalHeader_.SizeOfUninitializedData = ReadUInt32(OptionalOffset + 12);
            OptionalHeader_.AddressOfEntryPoint = ReadUInt32(OptionalOffset + 16);
            OptionalHeader_.BaseOfCode = ReadUInt32(OptionalOffset + 20);
            OptionalHeader_.BaseOfData = ReadUInt32(OptionalOffset + 24);
            OptionalHeader_.ImageBase = ReadUInt32(OptionalOffset + 28);
            OptionalHeader_.SectionAlignment = ReadUInt32(OptionalOffset + 32);
            OptionalHeader_.FileAlignment = ReadUInt32(OptionalOffset + 36);
            OptionalHeader_.MajorOperatingSystemVersion = ReadUInt16(OptionalOffset + 40);
            OptionalHeader_.MinorOperatingSystemVersion = ReadUInt16(OptionalOffset + 42);
            OptionalHeader_.MajorImageVersion = ReadUInt16(OptionalOffset + 44);
            OptionalHeader_.MinorImageVersion = ReadUInt16(OptionalOffset + 46);
            OptionalHeader_.MajorSubsystemVersion = ReadUInt16(OptionalOffset + 48);
            OptionalHeader_.MinorSubsystemVersion = ReadUInt16(OptionalOffset + 50);
            OptionalHeader_.Win32VersionValue = ReadUInt32(OptionalOffset + 52);
            OptionalHeader_.SizeOfImage = ReadUInt32(OptionalOffset + 56);
            OptionalHeader_.SizeOfHeaders = ReadUInt32(OptionalOffset + 60);
            OptionalHeader_.CheckSum = ReadUInt32(OptionalOffset + 64);
            OptionalHeader_.Subsystem = ReadUInt16(OptionalOffset + 68);
            OptionalHeader_.DllCharacteristics = ReadUInt16(OptionalOffset + 70);
            OptionalHeader_.SizeOfStackReserve = ReadUInt32(OptionalOffset + 72);
            OptionalHeader_.SizeOfStackCommit = ReadUInt32(OptionalOffset + 76);
            OptionalHeader_.SizeOfHeapReserve = ReadUInt32(OptionalOffset + 80);
            OptionalHeader_.SizeOfHeapCommit = ReadUInt32(OptionalOffset + 84);
            OptionalHeader_.LoaderFlags = ReadUInt32(OptionalOffset + 88);
            OptionalHeader_.NumberOfRvaAndSizes = ReadUInt32(OptionalOffset + 92);

            /* 读取数据目录 */
            int32_t DataDirOffset = OptionalOffset + 96;
            int32_t DataDirCount = static_cast<int32_t>(
                std::min(static_cast<uint32_t>(OptionalHeader_.NumberOfRvaAndSizes),
                    static_cast<uint32_t>(16)));
            for (int32_t i = 0; i < DataDirCount; ++i)
            {
                int32_t EntryOffset = DataDirOffset + i * 8;
                if (EntryOffset + 8 <= static_cast<int32_t>(FileData_.size()))
                {
                    OptionalHeader_.DataDirectoryRva[i] = ReadUInt32(EntryOffset);
                    OptionalHeader_.DataDirectorySize[i] = ReadUInt32(EntryOffset + 4);
                }
            }
        }
        else if (OptionalHeader_.Magic == PE_OPTIONAL_MAGIC_PE32PLUS)
        {
            /* PE32+格式 */
            if (OptionalOffset + 112 > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            OptionalHeader_.MajorLinkerVersion = FileData_[OptionalOffset + 2];
            OptionalHeader_.MinorLinkerVersion = FileData_[OptionalOffset + 3];
            OptionalHeader_.SizeOfCode = ReadUInt32(OptionalOffset + 4);
            OptionalHeader_.SizeOfInitializedData = ReadUInt32(OptionalOffset + 8);
            OptionalHeader_.SizeOfUninitializedData = ReadUInt32(OptionalOffset + 12);
            OptionalHeader_.AddressOfEntryPoint = ReadUInt32(OptionalOffset + 16);
            OptionalHeader_.BaseOfCode = ReadUInt32(OptionalOffset + 20);
            OptionalHeader_.BaseOfData = 0; /* PE32+无此字段 */
            OptionalHeader_.ImageBase = ReadUInt64(OptionalOffset + 24);
            OptionalHeader_.SectionAlignment = ReadUInt32(OptionalOffset + 32);
            OptionalHeader_.FileAlignment = ReadUInt32(OptionalOffset + 36);
            OptionalHeader_.MajorOperatingSystemVersion = ReadUInt16(OptionalOffset + 40);
            OptionalHeader_.MinorOperatingSystemVersion = ReadUInt16(OptionalOffset + 42);
            OptionalHeader_.MajorImageVersion = ReadUInt16(OptionalOffset + 44);
            OptionalHeader_.MinorImageVersion = ReadUInt16(OptionalOffset + 46);
            OptionalHeader_.MajorSubsystemVersion = ReadUInt16(OptionalOffset + 48);
            OptionalHeader_.MinorSubsystemVersion = ReadUInt16(OptionalOffset + 50);
            OptionalHeader_.Win32VersionValue = ReadUInt32(OptionalOffset + 52);
            OptionalHeader_.SizeOfImage = ReadUInt32(OptionalOffset + 56);
            OptionalHeader_.SizeOfHeaders = ReadUInt32(OptionalOffset + 60);
            OptionalHeader_.CheckSum = ReadUInt32(OptionalOffset + 64);
            OptionalHeader_.Subsystem = ReadUInt16(OptionalOffset + 68);
            OptionalHeader_.DllCharacteristics = ReadUInt16(OptionalOffset + 70);
            OptionalHeader_.SizeOfStackReserve = ReadUInt64(OptionalOffset + 72);
            OptionalHeader_.SizeOfStackCommit = ReadUInt64(OptionalOffset + 80);
            OptionalHeader_.SizeOfHeapReserve = ReadUInt64(OptionalOffset + 88);
            OptionalHeader_.SizeOfHeapCommit = ReadUInt64(OptionalOffset + 96);
            OptionalHeader_.LoaderFlags = ReadUInt32(OptionalOffset + 104);
            OptionalHeader_.NumberOfRvaAndSizes = ReadUInt32(OptionalOffset + 108);

            /* 读取数据目录 */
            int32_t DataDirOffset = OptionalOffset + 112;
            int32_t DataDirCount = static_cast<int32_t>(
                std::min(static_cast<uint32_t>(OptionalHeader_.NumberOfRvaAndSizes),
                    static_cast<uint32_t>(16)));
            for (int32_t i = 0; i < DataDirCount; ++i)
            {
                int32_t EntryOffset = DataDirOffset + i * 8;
                if (EntryOffset + 8 <= static_cast<int32_t>(FileData_.size()))
                {
                    OptionalHeader_.DataDirectoryRva[i] = ReadUInt32(EntryOffset);
                    OptionalHeader_.DataDirectorySize[i] = ReadUInt32(EntryOffset + 4);
                }
            }
        }
        else
        {
            return false;
        }

        return true;
    }

    /** 解析PE节头 */
    bool FPeMetadataParser::ParseSectionHeaders()
    {
        int32_t PeOffset = DosHeader_.e_lfanew;
        int32_t CoffOffset = PeOffset + 4;
        int32_t OptionalOffset = CoffOffset + 20;
        int32_t SectionOffset = OptionalOffset + CoffHeader_.SizeOfOptionalHeader;

        SectionHeaders_.clear();

        for (uint16_t i = 0; i < CoffHeader_.NumberOfSections; ++i)
        {
            int32_t SecOffset = SectionOffset + i * 40;
            if (SecOffset + 40 > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            FPeSectionHeader Sec;
            memcpy(Sec.Name, &FileData_[SecOffset], 8);
            Sec.VirtualSize = ReadUInt32(SecOffset + 8);
            Sec.VirtualAddress = ReadUInt32(SecOffset + 12);
            Sec.SizeOfRawData = ReadUInt32(SecOffset + 16);
            Sec.PointerToRawData = ReadUInt32(SecOffset + 20);
            Sec.PointerToRelocations = ReadUInt32(SecOffset + 24);
            Sec.PointerToLinenumbers = ReadUInt32(SecOffset + 28);
            Sec.NumberOfRelocations = ReadUInt16(SecOffset + 32);
            Sec.NumberOfLinenumbers = ReadUInt16(SecOffset + 34);
            Sec.Characteristics = ReadUInt32(SecOffset + 36);

            SectionHeaders_.push_back(Sec);
        }

        return true;
    }

    /** 解析CLI头 */
    bool FPeMetadataParser::ParseCliHeader()
    {
        /* CLI头位于数据目录索引14 */
        if (CLI_DATA_DIRECTORY_INDEX >= static_cast<int32_t>(OptionalHeader_.NumberOfRvaAndSizes))
        {
            return false;
        }

        uint32_t CliRva = OptionalHeader_.DataDirectoryRva[CLI_DATA_DIRECTORY_INDEX];
        uint32_t CliSize = OptionalHeader_.DataDirectorySize[CLI_DATA_DIRECTORY_INDEX];

        if (CliRva == 0 || CliSize == 0)
        {
            return false;
        }

        int32_t CliOffset = RvaToFileOffset(static_cast<int32_t>(CliRva));
        if (CliOffset < 0 || CliOffset + 72 > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        /* 读取CLI头（ECMA-335 II.25.3.3） */
        CliHeader_.Cb = ReadUInt32(CliOffset);
        CliHeader_.MajorRuntimeVersion = ReadUInt16(CliOffset + 4);
        CliHeader_.MinorRuntimeVersion = ReadUInt16(CliOffset + 6);
        CliHeader_.MetaDataRva = ReadUInt32(CliOffset + 8);
        CliHeader_.MetaDataSize = ReadUInt32(CliOffset + 12);
        CliHeader_.Flags = ReadUInt32(CliOffset + 16);
        CliHeader_.EntryPointToken = ReadUInt32(CliOffset + 20);

        /* 资源和强名称等字段以DataDirectory格式存储（RVA+Size各4字节） */
        CliHeader_.ResourcesRva = ReadUInt32(CliOffset + 24);
        CliHeader_.ResourcesSize = ReadUInt32(CliOffset + 28);
        CliHeader_.StrongNameSignatureRva = ReadUInt32(CliOffset + 32);
        CliHeader_.StrongNameSignatureSize = ReadUInt32(CliOffset + 36);
        CliHeader_.CodeManagerTableRva = ReadUInt32(CliOffset + 40);
        CliHeader_.CodeManagerTableSize = ReadUInt32(CliOffset + 44);
        CliHeader_.VTableFixupsRva = ReadUInt32(CliOffset + 48);
        CliHeader_.VTableFixupsSize = ReadUInt32(CliOffset + 52);
        CliHeader_.ExportAddressTableJumpsRva = ReadUInt32(CliOffset + 56);
        CliHeader_.ExportAddressTableJumpsSize = ReadUInt32(CliOffset + 60);
        CliHeader_.ManagedNativeHeaderRva = ReadUInt32(CliOffset + 64);
        CliHeader_.ManagedNativeHeaderSize = ReadUInt32(CliOffset + 68);

        return true;
    }

    /** 解析CLI元数据头 */
    bool FPeMetadataParser::ParseMetadataHeader()
    {
        /* 将元数据RVA转换为文件偏移 */
        int32_t MetaRva = static_cast<int32_t>(CliHeader_.MetaDataRva);
        MetadataSize_ = static_cast<int32_t>(CliHeader_.MetaDataSize);

        MetadataOffset_ = RvaToFileOffset(MetaRva);
        if (MetadataOffset_ < 0)
        {
            return false;
        }

        if (MetadataOffset_ + 16 > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        /* 验证BSJB签名 */
        uint32_t Signature = ReadUInt32(MetadataOffset_);
        if (Signature != CLI_METADATA_MAGIC)
        {
            return false;
        }

        return true;
    }

    /** 解析流头 */
    bool FPeMetadataParser::ParseStreamHeaders()
    {
        int32_t Offset = MetadataOffset_;

        /* 读取元数据头字段 */
        /* Signature(4) */
        Offset += 4;

        /* MajorVersion(2) + MinorVersion(2) */
        Offset += 4;

        /* Reserved(4) */
        Offset += 4;

        /* VersionStringLength(4) */
        int32_t VersionStringLength = static_cast<int32_t>(ReadUInt32(Offset));
        Offset += 4;

        /* VersionString（对齐到4字节边界） */
        Offset += VersionStringLength;

        /* Flags(2) */
        Offset += 2;

        /* NumberOfStreams(2) */
        uint16_t NumberOfStreams = ReadUInt16(Offset);
        Offset += 2;

        /* 读取各流头 */
        for (uint16_t i = 0; i < NumberOfStreams; ++i)
        {
            if (Offset + 8 > static_cast<int32_t>(FileData_.size()))
            {
                return false;
            }

            int32_t StreamOffset = static_cast<int32_t>(ReadUInt32(Offset));
            Offset += 4;
            int32_t StreamSize = static_cast<int32_t>(ReadUInt32(Offset));
            Offset += 4;

            /* 读取流名称（null结尾，4字节对齐） */
            FString StreamName;
            while (Offset < static_cast<int32_t>(FileData_.size()))
            {
                char Ch = static_cast<char>(FileData_[Offset]);
                Offset++;
                if (Ch == 0)
                {
                    break;
                }
                StreamName += Ch;
            }

            /* 对齐到4字节边界 */
            while ((Offset & 0x03) != 0 && Offset < static_cast<int32_t>(FileData_.size()))
            {
                Offset++;
            }

            /* 根据流名称设置偏移和大小 */
            if (StreamName == "#~" || StreamName == "#-")
            {
                TablesHeapOffset_ = StreamOffset;
                TablesHeapSize_ = StreamSize;
            }
            else if (StreamName == "#Strings")
            {
                StringsHeapOffset_ = StreamOffset;
                StringsHeapSize_ = StreamSize;
            }
            else if (StreamName == "#Blob")
            {
                BlobHeapOffset_ = StreamOffset;
                BlobHeapSize_ = StreamSize;
            }
            else if (StreamName == "#GUID")
            {
                GuidHeapOffset_ = StreamOffset;
                GuidHeapSize_ = StreamSize;
            }
            else if (StreamName == "#US")
            {
                UsHeapOffset_ = StreamOffset;
                UsHeapSize_ = StreamSize;
            }
        }

        return true;
    }

    /** 解析元数据表 */
    bool FPeMetadataParser::ParseTables()
    {
        if (TablesHeapOffset_ <= 0 || TablesHeapSize_ <= 0)
        {
            return false;
        }

        int32_t Offset = MetadataOffset_ + TablesHeapOffset_;

        if (Offset + 24 > static_cast<int32_t>(FileData_.size()))
        {
            return false;
        }

        /* #~流头：Reserved(4) + MajorVersion(1) + MinorVersion(1) + HeapSizes(1) + Reserved(1) + Valid(8) + Sorted(8) */
        /* Reserved */
        Offset += 4;

        /* MajorVersion + MinorVersion */
        Offset += 2;

        /* HeapSizes标志字节 */
        HeapSizes_ = FileData_[Offset];
        Offset += 1;

        /* Reserved */
        Offset += 1;

        /* Valid表位掩码（8字节，表示哪些表存在） */
        ValidTables_ = ReadUInt64(Offset);
        Offset += 8;

        /* Sorted位掩码（8字节，跳过） */
        Offset += 8;

        /* 读取各有效表的行数 */
        for (int32_t i = 0; i < MAX_METADATA_TABLES; ++i)
        {
            if ((ValidTables_ & (1ULL << i)) != 0)
            {
                if (Offset + 4 > static_cast<int32_t>(FileData_.size()))
                {
                    return false;
                }
                TableRowCounts_[i] = static_cast<int32_t>(ReadUInt32(Offset));
                Offset += 4;
            }
            else
            {
                TableRowCounts_[i] = 0;
            }
        }

        /* 解码表行数据 */
        return DecodeTableRows();
    }

    /** 从文件数据中读取变长索引并推进偏移 */
    int32_t FPeMetadataParser::ReadIndex(int32_t& Offset, int32_t IndexSize) const
    {
        if (IndexSize == 4)
        {
            int32_t Value = ReadInt32(Offset);
            Offset += 4;
            return Value;
        }
        else
        {
            int32_t Value = static_cast<int32_t>(ReadUInt16(Offset));
            Offset += 2;
            return Value;
        }
    }

    /** 解码元数据表行数据 */
    bool FPeMetadataParser::DecodeTableRows()
    {
        /* 计算各表行数据的起始偏移 */
        int32_t Offset = MetadataOffset_ + TablesHeapOffset_;

        /* 跳过#~流头 */
        Offset += 4; /* Reserved */
        Offset += 2; /* MajorVersion + MinorVersion */
        Offset += 1; /* HeapSizes */
        Offset += 1; /* Reserved */
        Offset += 8; /* Valid */
        Offset += 8; /* Sorted */

        /* 跳过行数数组 */
        for (int32_t i = 0; i < MAX_METADATA_TABLES; ++i)
        {
            if ((ValidTables_ & (1ULL << i)) != 0)
            {
                Offset += 4;
            }
        }

        /* 预计算各编码索引的大小 */
        int32_t StringIdxSize = GetStringIndexSize();
        int32_t GuidIdxSize = GetGuidIndexSize();
        int32_t BlobIdxSize = GetBlobIndexSize();

        /* 各编码索引的表行数 */
        TArray<int32_t> TypeDefOrRefCounts = GetCodedIndexTableCounts(ECodedIndexKind::TypeDefOrRef);
        int32_t TypeDefOrRefBits = GetCodedIndexTagBits(ECodedIndexKind::TypeDefOrRef);
        int32_t TypeDefOrRefSize = CalcCodedIndexSize(TypeDefOrRefBits, TypeDefOrRefCounts);

        TArray<int32_t> HasConstantCounts = GetCodedIndexTableCounts(ECodedIndexKind::HasConstant);
        int32_t HasConstantBits = GetCodedIndexTagBits(ECodedIndexKind::HasConstant);
        int32_t HasConstantSize = CalcCodedIndexSize(HasConstantBits, HasConstantCounts);

        TArray<int32_t> HasCustomAttributeCounts = GetCodedIndexTableCounts(ECodedIndexKind::HasCustomAttribute);
        int32_t HasCustomAttributeBits = GetCodedIndexTagBits(ECodedIndexKind::HasCustomAttribute);
        int32_t HasCustomAttributeSize = CalcCodedIndexSize(HasCustomAttributeBits, HasCustomAttributeCounts);

        TArray<int32_t> HasFieldMarshalCounts = GetCodedIndexTableCounts(ECodedIndexKind::HasFieldMarshal);
        int32_t HasFieldMarshalBits = GetCodedIndexTagBits(ECodedIndexKind::HasFieldMarshal);
        int32_t HasFieldMarshalSize = CalcCodedIndexSize(HasFieldMarshalBits, HasFieldMarshalCounts);

        TArray<int32_t> HasDeclSecurityCounts = GetCodedIndexTableCounts(ECodedIndexKind::HasDeclSecurity);
        int32_t HasDeclSecurityBits = GetCodedIndexTagBits(ECodedIndexKind::HasDeclSecurity);
        int32_t HasDeclSecuritySize = CalcCodedIndexSize(HasDeclSecurityBits, HasDeclSecurityCounts);

        TArray<int32_t> MemberRefParentCounts = GetCodedIndexTableCounts(ECodedIndexKind::MemberRefParent);
        int32_t MemberRefParentBits = GetCodedIndexTagBits(ECodedIndexKind::MemberRefParent);
        int32_t MemberRefParentSize = CalcCodedIndexSize(MemberRefParentBits, MemberRefParentCounts);

        TArray<int32_t> HasSemanticsCounts = GetCodedIndexTableCounts(ECodedIndexKind::HasSemantics);
        int32_t HasSemanticsBits = GetCodedIndexTagBits(ECodedIndexKind::HasSemantics);
        int32_t HasSemanticsSize = CalcCodedIndexSize(HasSemanticsBits, HasSemanticsCounts);

        TArray<int32_t> MethodDefOrRefCounts = GetCodedIndexTableCounts(ECodedIndexKind::MethodDefOrRef);
        int32_t MethodDefOrRefBits = GetCodedIndexTagBits(ECodedIndexKind::MethodDefOrRef);
        int32_t MethodDefOrRefSize = CalcCodedIndexSize(MethodDefOrRefBits, MethodDefOrRefCounts);

        TArray<int32_t> MemberForwardedCounts = GetCodedIndexTableCounts(ECodedIndexKind::MemberForwarded);
        int32_t MemberForwardedBits = GetCodedIndexTagBits(ECodedIndexKind::MemberForwarded);
        int32_t MemberForwardedSize = CalcCodedIndexSize(MemberForwardedBits, MemberForwardedCounts);

        TArray<int32_t> ImplementationCounts = GetCodedIndexTableCounts(ECodedIndexKind::Implementation);
        int32_t ImplementationBits = GetCodedIndexTagBits(ECodedIndexKind::Implementation);
        int32_t ImplementationSize = CalcCodedIndexSize(ImplementationBits, ImplementationCounts);

        TArray<int32_t> CustomAttributeTypeCounts = GetCodedIndexTableCounts(ECodedIndexKind::CustomAttributeType);
        int32_t CustomAttributeTypeBits = GetCodedIndexTagBits(ECodedIndexKind::CustomAttributeType);
        int32_t CustomAttributeTypeSize = CalcCodedIndexSize(CustomAttributeTypeBits, CustomAttributeTypeCounts);

        TArray<int32_t> ResolutionScopeCounts = GetCodedIndexTableCounts(ECodedIndexKind::ResolutionScope);
        int32_t ResolutionScopeBits = GetCodedIndexTagBits(ECodedIndexKind::ResolutionScope);
        int32_t ResolutionScopeSize = CalcCodedIndexSize(ResolutionScopeBits, ResolutionScopeCounts);

        TArray<int32_t> TypeOrMethodDefCounts = GetCodedIndexTableCounts(ECodedIndexKind::TypeOrMethodDef);
        int32_t TypeOrMethodDefBits = GetCodedIndexTagBits(ECodedIndexKind::TypeOrMethodDef);
        int32_t TypeOrMethodDefSize = CalcCodedIndexSize(TypeOrMethodDefBits, TypeOrMethodDefCounts);

        /* 简单索引大小 */
        int32_t TypeDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x02]);
        int32_t FieldDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x04]);
        int32_t MethodDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x06]);
        int32_t ParamDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x08]);
        int32_t EventDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x14]);
        int32_t PropertyDefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x17]);
        int32_t ModuleRefIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x1A]);
        int32_t GenericParamIdxSize = CalcSimpleIndexSize(TableRowCounts_[0x2B]);

        /* ===== 解码表0x00: ModuleDef ===== */
        /* 布局：Generation(2) + Name(#Strings) + Mvid(#GUID) + EncId(#GUID) + EncBaseId(#GUID) */
        if (TableRowCounts_[0x00] > 0)
        {
            ModuleDefs_.resize(TableRowCounts_[0x00]);
            for (int32_t i = 0; i < TableRowCounts_[0x00]; ++i)
            {
                ModuleDefs_[i].Generation = ReadUInt16(Offset); Offset += 2;
                ModuleDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                ModuleDefs_[i].MvidIndex = ReadIndex(Offset, GuidIdxSize);
                ModuleDefs_[i].EncIdIndex = ReadIndex(Offset, GuidIdxSize);
                ModuleDefs_[i].EncBaseIdIndex = ReadIndex(Offset, GuidIdxSize);
            }
        }

        /* ===== 解码表0x01: TypeRef ===== */
        /* 布局：ResolutionScope(coded) + TypeName(#Strings) + TypeNamespace(#Strings) */
        if (TableRowCounts_[0x01] > 0)
        {
            TypeRefs_.resize(TableRowCounts_[0x01]);
            for (int32_t i = 0; i < TableRowCounts_[0x01]; ++i)
            {
                TypeRefs_[i].ResolutionScopeIndex = ReadIndex(Offset, ResolutionScopeSize);
                TypeRefs_[i].TypeNameIndex = ReadIndex(Offset, StringIdxSize);
                TypeRefs_[i].TypeNamespaceIndex = ReadIndex(Offset, StringIdxSize);
            }
        }

        /* ===== 解码表0x02: TypeDef ===== */
        /* 布局：Flags(4) + TypeName(#Strings) + TypeNamespace(#Strings) + Extends(TypeDefOrRef) + FieldList(Field) + MethodList(Method) */
        if (TableRowCounts_[0x02] > 0)
        {
            TypeDefs_.resize(TableRowCounts_[0x02]);
            for (int32_t i = 0; i < TableRowCounts_[0x02]; ++i)
            {
                TypeDefs_[i].Flags = ReadInt32(Offset); Offset += 4;
                TypeDefs_[i].TypeNameIndex = ReadIndex(Offset, StringIdxSize);
                TypeDefs_[i].TypeNamespaceIndex = ReadIndex(Offset, StringIdxSize);
                TypeDefs_[i].ExtendsIndex = ReadIndex(Offset, TypeDefOrRefSize);
                TypeDefs_[i].FieldListIndex = ReadIndex(Offset, FieldDefIdxSize);
                TypeDefs_[i].MethodListIndex = ReadIndex(Offset, MethodDefIdxSize);
            }
        }

        /* ===== 解码表0x04: FieldDef ===== */
        /* 布局：Flags(2) + Name(#Strings) + Signature(#Blob) */
        if (TableRowCounts_[0x04] > 0)
        {
            FieldDefs_.resize(TableRowCounts_[0x04]);
            for (int32_t i = 0; i < TableRowCounts_[0x04]; ++i)
            {
                FieldDefs_[i].Flags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                FieldDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                FieldDefs_[i].SignatureIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x06: MethodDef ===== */
        /* 布局：RVA(4) + ImplFlags(2) + Flags(2) + Name(#Strings) + Signature(#Blob) + ParamList(Param) */
        if (TableRowCounts_[0x06] > 0)
        {
            MethodDefs_.resize(TableRowCounts_[0x06]);
            for (int32_t i = 0; i < TableRowCounts_[0x06]; ++i)
            {
                MethodDefs_[i].Rva = ReadInt32(Offset); Offset += 4;
                MethodDefs_[i].ImplFlags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                MethodDefs_[i].Flags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                MethodDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                MethodDefs_[i].SignatureIndex = ReadIndex(Offset, BlobIdxSize);
                MethodDefs_[i].ParamListIndex = ReadIndex(Offset, ParamDefIdxSize);
            }
        }

        /* ===== 解码表0x08: ParamDef ===== */
        /* 布局：Flags(2) + Sequence(2) + Name(#Strings) */
        if (TableRowCounts_[0x08] > 0)
        {
            ParamDefs_.resize(TableRowCounts_[0x08]);
            for (int32_t i = 0; i < TableRowCounts_[0x08]; ++i)
            {
                ParamDefs_[i].Flags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                ParamDefs_[i].Sequence = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                ParamDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
            }
        }

        /* ===== 解码表0x09: InterfaceImpl ===== */
        /* 布局：Class(TypeDef) + Interface(TypeDefOrRef) */
        if (TableRowCounts_[0x09] > 0)
        {
            InterfaceImpls_.resize(TableRowCounts_[0x09]);
            for (int32_t i = 0; i < TableRowCounts_[0x09]; ++i)
            {
                InterfaceImpls_[i].ClassIndex = ReadIndex(Offset, TypeDefIdxSize);
                InterfaceImpls_[i].InterfaceIndex = ReadIndex(Offset, TypeDefOrRefSize);
            }
        }

        /* ===== 解码表0x0A: MemberRef ===== */
        /* 布局：Class(MemberRefParent) + Name(#Strings) + Signature(#Blob) */
        if (TableRowCounts_[0x0A] > 0)
        {
            MemberRefs_.resize(TableRowCounts_[0x0A]);
            for (int32_t i = 0; i < TableRowCounts_[0x0A]; ++i)
            {
                MemberRefs_[i].ClassIndex = ReadIndex(Offset, MemberRefParentSize);
                MemberRefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                MemberRefs_[i].SignatureIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x0B: Constant ===== */
        /* 布局：Type(2: 1字节类型+1字节填充) + Parent(HasConstant) + Value(#Blob) */
        if (TableRowCounts_[0x0B] > 0)
        {
            Constants_.resize(TableRowCounts_[0x0B]);
            for (int32_t i = 0; i < TableRowCounts_[0x0B]; ++i)
            {
                Constants_[i].Type = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                Constants_[i].ParentIndex = ReadIndex(Offset, HasConstantSize);
                Constants_[i].ValueIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x0C: CustomAttribute ===== */
        /* 布局：Parent(HasCustomAttribute) + Type(CustomAttributeType) + Value(#Blob) */
        if (TableRowCounts_[0x0C] > 0)
        {
            CustomAttributes_.resize(TableRowCounts_[0x0C]);
            for (int32_t i = 0; i < TableRowCounts_[0x0C]; ++i)
            {
                CustomAttributes_[i].ParentIndex = ReadIndex(Offset, HasCustomAttributeSize);
                CustomAttributes_[i].TypeIndex = ReadIndex(Offset, CustomAttributeTypeSize);
                CustomAttributes_[i].ValueIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x0D: FieldMarshal ===== */
        /* 布局：Parent(HasFieldMarshal) + NativeType(#Blob) */
        if (TableRowCounts_[0x0D] > 0)
        {
            FieldMarshals_.resize(TableRowCounts_[0x0D]);
            for (int32_t i = 0; i < TableRowCounts_[0x0D]; ++i)
            {
                FieldMarshals_[i].ParentIndex = ReadIndex(Offset, HasFieldMarshalSize);
                FieldMarshals_[i].NativeTypeIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x0E: DeclSecurity ===== */
        /* 布局：Action(2) + Parent(HasDeclSecurity) + PermissionSet(#Blob) */
        if (TableRowCounts_[0x0E] > 0)
        {
            DeclSecurities_.resize(TableRowCounts_[0x0E]);
            for (int32_t i = 0; i < TableRowCounts_[0x0E]; ++i)
            {
                DeclSecurities_[i].Action = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                DeclSecurities_[i].ParentIndex = ReadIndex(Offset, HasDeclSecuritySize);
                DeclSecurities_[i].PermissionSetIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x0F: ClassLayout ===== */
        /* 布局：PackingSize(2) + ClassSize(4) + Parent(TypeDef) */
        if (TableRowCounts_[0x0F] > 0)
        {
            ClassLayouts_.resize(TableRowCounts_[0x0F]);
            for (int32_t i = 0; i < TableRowCounts_[0x0F]; ++i)
            {
                ClassLayouts_[i].PackingSize = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                ClassLayouts_[i].ClassSize = ReadInt32(Offset); Offset += 4;
                ClassLayouts_[i].ParentIndex = ReadIndex(Offset, TypeDefIdxSize);
            }
        }

        /* ===== 解码表0x10: FieldLayout ===== */
        /* 布局：Offset(4) + Field(Field) */
        if (TableRowCounts_[0x10] > 0)
        {
            FieldLayouts_.resize(TableRowCounts_[0x10]);
            for (int32_t i = 0; i < TableRowCounts_[0x10]; ++i)
            {
                FieldLayouts_[i].Offset = ReadInt32(Offset); Offset += 4;
                FieldLayouts_[i].FieldIndex = ReadIndex(Offset, FieldDefIdxSize);
            }
        }

        /* ===== 解码表0x11: StandAloneSig ===== */
        /* 布局：Signature(#Blob) */
        if (TableRowCounts_[0x11] > 0)
        {
            StandAloneSigs_.resize(TableRowCounts_[0x11]);
            for (int32_t i = 0; i < TableRowCounts_[0x11]; ++i)
            {
                StandAloneSigs_[i].SignatureIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x12: EventMap ===== */
        /* 布局：Parent(TypeDef) + EventList(Event) */
        if (TableRowCounts_[0x12] > 0)
        {
            EventMaps_.resize(TableRowCounts_[0x12]);
            for (int32_t i = 0; i < TableRowCounts_[0x12]; ++i)
            {
                EventMaps_[i].ParentIndex = ReadIndex(Offset, TypeDefIdxSize);
                EventMaps_[i].EventListIndex = ReadIndex(Offset, EventDefIdxSize);
            }
        }

        /* ===== 解码表0x14: EventDef ===== */
        /* 布局：EventFlags(2) + Name(#Strings) + EventType(TypeDefOrRef) */
        if (TableRowCounts_[0x14] > 0)
        {
            EventDefs_.resize(TableRowCounts_[0x14]);
            for (int32_t i = 0; i < TableRowCounts_[0x14]; ++i)
            {
                EventDefs_[i].EventFlags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                EventDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                EventDefs_[i].EventTypeIndex = ReadIndex(Offset, TypeDefOrRefSize);
            }
        }

        /* ===== 解码表0x15: PropertyMap ===== */
        /* 布局：Parent(TypeDef) + PropertyList(Property) */
        if (TableRowCounts_[0x15] > 0)
        {
            PropertyMaps_.resize(TableRowCounts_[0x15]);
            for (int32_t i = 0; i < TableRowCounts_[0x15]; ++i)
            {
                PropertyMaps_[i].ParentIndex = ReadIndex(Offset, TypeDefIdxSize);
                PropertyMaps_[i].PropertyListIndex = ReadIndex(Offset, PropertyDefIdxSize);
            }
        }

        /* ===== 解码表0x17: PropertyDef ===== */
        /* 布局：Flags(2) + Name(#Strings) + Type(#Blob) */
        if (TableRowCounts_[0x17] > 0)
        {
            PropertyDefs_.resize(TableRowCounts_[0x17]);
            for (int32_t i = 0; i < TableRowCounts_[0x17]; ++i)
            {
                PropertyDefs_[i].Flags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                PropertyDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                PropertyDefs_[i].TypeIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x18: MethodSemantics ===== */
        /* 布局：Semantics(2) + Method(Method) + Association(HasSemantics) */
        if (TableRowCounts_[0x18] > 0)
        {
            MethodSemantics_.resize(TableRowCounts_[0x18]);
            for (int32_t i = 0; i < TableRowCounts_[0x18]; ++i)
            {
                MethodSemantics_[i].Semantics = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                MethodSemantics_[i].MethodIndex = ReadIndex(Offset, MethodDefIdxSize);
                MethodSemantics_[i].AssociationIndex = ReadIndex(Offset, HasSemanticsSize);
            }
        }

        /* ===== 解码表0x19: MethodImpl ===== */
        /* 布局：Class(TypeDef) + MethodBody(MethodDefOrRef) + MethodDeclaration(MethodDefOrRef) */
        if (TableRowCounts_[0x19] > 0)
        {
            MethodImpls_.resize(TableRowCounts_[0x19]);
            for (int32_t i = 0; i < TableRowCounts_[0x19]; ++i)
            {
                MethodImpls_[i].ClassIndex = ReadIndex(Offset, TypeDefIdxSize);
                MethodImpls_[i].MethodBodyIndex = ReadIndex(Offset, MethodDefOrRefSize);
                MethodImpls_[i].MethodDeclarationIndex = ReadIndex(Offset, MethodDefOrRefSize);
            }
        }

        /* ===== 解码表0x1A: ModuleRef ===== */
        /* 布局：Name(#Strings) */
        if (TableRowCounts_[0x1A] > 0)
        {
            ModuleRefs_.resize(TableRowCounts_[0x1A]);
            for (int32_t i = 0; i < TableRowCounts_[0x1A]; ++i)
            {
                ModuleRefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
            }
        }

        /* ===== 解码表0x1B: TypeSpec ===== */
        /* 布局：Signature(#Blob) */
        if (TableRowCounts_[0x1B] > 0)
        {
            TypeSpecs_.resize(TableRowCounts_[0x1B]);
            for (int32_t i = 0; i < TableRowCounts_[0x1B]; ++i)
            {
                TypeSpecs_[i].SignatureIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x1C: ImplMap ===== */
        /* 布局：MappingFlags(2) + MemberForwarded(MemberForwarded) + ImportName(#Strings) + ImportScope(ModuleRef) */
        if (TableRowCounts_[0x1C] > 0)
        {
            ImplMaps_.resize(TableRowCounts_[0x1C]);
            for (int32_t i = 0; i < TableRowCounts_[0x1C]; ++i)
            {
                ImplMaps_[i].MappingFlags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                ImplMaps_[i].MemberForwardedIndex = ReadIndex(Offset, MemberForwardedSize);
                ImplMaps_[i].ImportNameIndex = ReadIndex(Offset, StringIdxSize);
                ImplMaps_[i].ImportScopeIndex = ReadIndex(Offset, ModuleRefIdxSize);
            }
        }

        /* ===== 解码表0x1D: FieldRVA ===== */
        /* 布局：RVA(4) + Field(Field) */
        if (TableRowCounts_[0x1D] > 0)
        {
            FieldRvas_.resize(TableRowCounts_[0x1D]);
            for (int32_t i = 0; i < TableRowCounts_[0x1D]; ++i)
            {
                FieldRvas_[i].Rva = ReadInt32(Offset); Offset += 4;
                FieldRvas_[i].FieldIndex = ReadIndex(Offset, FieldDefIdxSize);
            }
        }

        /* ===== 跳过表0x1E-0x1F（未使用） ===== */

        /* ===== 解码表0x20: AssemblyDef ===== */
        /* 布局：HashAlgId(4) + MajorVersion(2) + MinorVersion(2) + BuildNumber(2) + RevisionNumber(2) + Flags(4) + PublicKey(#Blob) + Name(#Strings) + Culture(#Strings) */
        if (TableRowCounts_[0x20] > 0)
        {
            AssemblyDefs_.resize(TableRowCounts_[0x20]);
            for (int32_t i = 0; i < TableRowCounts_[0x20]; ++i)
            {
                AssemblyDefs_[i].HashAlgId = ReadInt32(Offset); Offset += 4;
                AssemblyDefs_[i].MajorVersion = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyDefs_[i].MinorVersion = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyDefs_[i].BuildNumber = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyDefs_[i].RevisionNumber = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyDefs_[i].Flags = ReadInt32(Offset); Offset += 4;
                AssemblyDefs_[i].PublicKeyIndex = ReadIndex(Offset, BlobIdxSize);
                AssemblyDefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                AssemblyDefs_[i].CultureIndex = ReadIndex(Offset, StringIdxSize);
            }
        }

        /* ===== 跳过表0x21-0x22 ===== */

        /* ===== 解码表0x23: AssemblyRef ===== */
        /* 布局：MajorVersion(2) + MinorVersion(2) + BuildNumber(2) + RevisionNumber(2) + Flags(4) + PublicKeyOrToken(#Blob) + Name(#Strings) + Culture(#Strings) + HashValue(#Blob) */
        if (TableRowCounts_[0x23] > 0)
        {
            AssemblyRefs_.resize(TableRowCounts_[0x23]);
            for (int32_t i = 0; i < TableRowCounts_[0x23]; ++i)
            {
                AssemblyRefs_[i].MajorVersion = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyRefs_[i].MinorVersion = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyRefs_[i].BuildNumber = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyRefs_[i].RevisionNumber = static_cast<int16_t>(ReadUInt16(Offset)); Offset += 2;
                AssemblyRefs_[i].Flags = ReadInt32(Offset); Offset += 4;
                AssemblyRefs_[i].PublicKeyOrTokenIndex = ReadIndex(Offset, BlobIdxSize);
                AssemblyRefs_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
                AssemblyRefs_[i].CultureIndex = ReadIndex(Offset, StringIdxSize);
                AssemblyRefs_[i].HashValueIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x2B: GenericParam ===== */
        /* 布局：Number(2) + Flags(2) + Owner(TypeOrMethodDef) + Name(#Strings) */
        if (TableRowCounts_[0x2B] > 0)
        {
            GenericParams_.resize(TableRowCounts_[0x2B]);
            for (int32_t i = 0; i < TableRowCounts_[0x2B]; ++i)
            {
                GenericParams_[i].Number = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                GenericParams_[i].Flags = static_cast<int32_t>(ReadUInt16(Offset)); Offset += 2;
                GenericParams_[i].OwnerIndex = ReadIndex(Offset, TypeOrMethodDefSize);
                GenericParams_[i].NameIndex = ReadIndex(Offset, StringIdxSize);
            }
        }

        /* ===== 解码表0x2C: MethodSpec ===== */
        /* 布局：Method(MethodDefOrRef) + Instantiation(#Blob) */
        if (TableRowCounts_[0x2C] > 0)
        {
            MethodSpecs_.resize(TableRowCounts_[0x2C]);
            for (int32_t i = 0; i < TableRowCounts_[0x2C]; ++i)
            {
                MethodSpecs_[i].MethodIndex = ReadIndex(Offset, MethodDefOrRefSize);
                MethodSpecs_[i].InstantiationIndex = ReadIndex(Offset, BlobIdxSize);
            }
        }

        /* ===== 解码表0x2D: GenericParamConstraint ===== */
        /* 布局：Owner(GenericParam) + Constraint(TypeDefOrRef) */
        if (TableRowCounts_[0x2D] > 0)
        {
            GenericParamConstraints_.resize(TableRowCounts_[0x2D]);
            for (int32_t i = 0; i < TableRowCounts_[0x2D]; ++i)
            {
                GenericParamConstraints_[i].OwnerIndex = ReadIndex(Offset, GenericParamIdxSize);
                GenericParamConstraints_[i].ConstraintIndex = ReadIndex(Offset, TypeDefOrRefSize);
            }
        }

        return true;
    }

    /** 解码编码索引 */
    int32_t FPeMetadataParser::DecodeCodedIndex(const TArray<uint8_t>& Data, int32_t& Offset,
        int32_t TagBits, const TArray<int32_t>& TableCounts) const
    {
        int32_t Size = CalcCodedIndexSize(TagBits, TableCounts);

        if (Size == 2)
        {
            if (Offset + 2 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            int32_t Value = static_cast<int32_t>(
                static_cast<uint16_t>(Data[Offset])
                | (static_cast<uint16_t>(Data[Offset + 1]) << 8));
            Offset += 2;
            return Value;
        }
        else
        {
            if (Offset + 4 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            int32_t Value = static_cast<int32_t>(
                static_cast<uint32_t>(Data[Offset])
                | (static_cast<uint32_t>(Data[Offset + 1]) << 8)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 3]) << 24));
            Offset += 4;
            return Value;
        }
    }

    /** 解码简单索引 */
    int32_t FPeMetadataParser::DecodeSimpleIndex(const TArray<uint8_t>& Data, int32_t& Offset,
        int32_t TableCount) const
    {
        int32_t Size = CalcSimpleIndexSize(TableCount);

        if (Size == 2)
        {
            if (Offset + 2 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            int32_t Value = static_cast<int32_t>(
                static_cast<uint16_t>(Data[Offset])
                | (static_cast<uint16_t>(Data[Offset + 1]) << 8));
            Offset += 2;
            return Value;
        }
        else
        {
            if (Offset + 4 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            int32_t Value = static_cast<int32_t>(
                static_cast<uint32_t>(Data[Offset])
                | (static_cast<uint32_t>(Data[Offset + 1]) << 8)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 3]) << 24));
            Offset += 4;
            return Value;
        }
    }

    /** 解码压缩整数 */
    int32_t FPeMetadataParser::DecodeCompressedInt(const TArray<uint8_t>& Data, int32_t& Offset) const
    {
        return static_cast<int32_t>(DecodeCompressedUInt(Data, Offset));
    }

    /** 解码无符号压缩整数 */
    uint32_t FPeMetadataParser::DecodeCompressedUInt(const TArray<uint8_t>& Data, int32_t& Offset) const
    {
        if (Offset >= static_cast<int32_t>(Data.size()))
        {
            return 0;
        }

        uint8_t FirstByte = Data[Offset];

        if ((FirstByte & 0x80) == 0)
        {
            /* 0xxxxxxx：1字节编码，值范围0-127 */
            Offset += 1;
            return static_cast<uint32_t>(FirstByte & 0x7F);
        }
        else if ((FirstByte & 0xC0) == 0x80)
        {
            /* 10xxxxxx：2字节编码，值范围0-16383 */
            if (Offset + 2 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            uint32_t Value = (static_cast<uint32_t>(FirstByte & 0x3F) << 8)
                | static_cast<uint32_t>(Data[Offset + 1]);
            Offset += 2;
            return Value;
        }
        else if ((FirstByte & 0xE0) == 0xC0)
        {
            /* 11xxxxxx：4字节编码，值范围0-536870911 */
            if (Offset + 4 > static_cast<int32_t>(Data.size()))
            {
                return 0;
            }
            uint32_t Value = (static_cast<uint32_t>(FirstByte & 0x1F) << 24)
                | (static_cast<uint32_t>(Data[Offset + 1]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 8)
                | static_cast<uint32_t>(Data[Offset + 3]);
            Offset += 4;
            return Value;
        }

        return 0;
    }

    /** 将RVA转换为文件偏移 */
    int32_t FPeMetadataParser::RvaToFileOffset(int32_t Rva) const
    {
        for (const FPeSectionHeader& Sec : SectionHeaders_)
        {
            if (Rva >= static_cast<int32_t>(Sec.VirtualAddress)
                && Rva < static_cast<int32_t>(Sec.VirtualAddress + Sec.VirtualSize))
            {
                return static_cast<int32_t>(Sec.PointerToRawData)
                    + (Rva - static_cast<int32_t>(Sec.VirtualAddress));
            }
            /* 有些PE文件VirtualSize为0，使用SizeOfRawData */
            if (Sec.VirtualSize == 0
                && Rva >= static_cast<int32_t>(Sec.VirtualAddress)
                && Rva < static_cast<int32_t>(Sec.VirtualAddress + Sec.SizeOfRawData))
            {
                return static_cast<int32_t>(Sec.PointerToRawData)
                    + (Rva - static_cast<int32_t>(Sec.VirtualAddress));
            }
        }

        return -1;
    }

    /** 读取1字节无符号整数 */
    uint8_t FPeMetadataParser::ReadUInt8(int32_t Offset) const
    {
        if (Offset < 0 || Offset >= static_cast<int32_t>(FileData_.size()))
        {
            return 0;
        }
        return FileData_[Offset];
    }

    /** 读取2字节无符号整数（小端序） */
    uint16_t FPeMetadataParser::ReadUInt16(int32_t Offset) const
    {
        if (Offset < 0 || Offset + 2 > static_cast<int32_t>(FileData_.size()))
        {
            return 0;
        }
        return static_cast<uint16_t>(FileData_[Offset])
            | (static_cast<uint16_t>(FileData_[Offset + 1]) << 8);
    }

    /** 读取4字节无符号整数（小端序） */
    uint32_t FPeMetadataParser::ReadUInt32(int32_t Offset) const
    {
        if (Offset < 0 || Offset + 4 > static_cast<int32_t>(FileData_.size()))
        {
            return 0;
        }
        return static_cast<uint32_t>(FileData_[Offset])
            | (static_cast<uint32_t>(FileData_[Offset + 1]) << 8)
            | (static_cast<uint32_t>(FileData_[Offset + 2]) << 16)
            | (static_cast<uint32_t>(FileData_[Offset + 3]) << 24);
    }

    /** 读取4字节有符号整数（小端序） */
    int32_t FPeMetadataParser::ReadInt32(int32_t Offset) const
    {
        return static_cast<int32_t>(ReadUInt32(Offset));
    }

    /** 读取8字节无符号整数（小端序） */
    uint64_t FPeMetadataParser::ReadUInt64(int32_t Offset) const
    {
        if (Offset < 0 || Offset + 8 > static_cast<int32_t>(FileData_.size()))
        {
            return 0;
        }
        uint64_t Value = 0;
        for (int i = 0; i < 8; ++i)
        {
            Value |= static_cast<uint64_t>(FileData_[Offset + i]) << (i * 8);
        }
        return Value;
    }

    /** 获取编码索引引用的各表行数 */
    TArray<int32_t> FPeMetadataParser::GetCodedIndexTableCounts(ECodedIndexKind Kind) const
    {
        TArray<int32_t> Counts;

        switch (Kind)
        {
        case ECodedIndexKind::TypeDefOrRef:
            /* TypeDef(0x02), TypeRef(0x01), TypeSpec(0x1B) */
            Counts = { TableRowCounts_[0x02], TableRowCounts_[0x01], TableRowCounts_[0x1B] };
            break;
        case ECodedIndexKind::HasConstant:
            /* Field(0x04), Param(0x08), Property(0x17) */
            Counts = { TableRowCounts_[0x04], TableRowCounts_[0x08], TableRowCounts_[0x17] };
            break;
        case ECodedIndexKind::HasCustomAttribute:
            /* ECMA-335 II.24.2.6 HasCustomAttribute编码索引（5位标签，17个表）：
               MethodDef(0), Field(1), TypeRef(2), TypeDef(3),
               Param(4), InterfaceImpl(5), MemberRef(6),
               Module(7), DeclSecurity(8), Property(9),
               Event(10), StandAloneSig(11), ModuleRef(12),
               TypeSpec(13), GenericParam(14), GenericParamConstraint(15),
               MethodSpec(16) */
            Counts = { TableRowCounts_[0x06], TableRowCounts_[0x04], TableRowCounts_[0x01],
                       TableRowCounts_[0x02], TableRowCounts_[0x08], TableRowCounts_[0x09],
                       TableRowCounts_[0x0A], TableRowCounts_[0x00], TableRowCounts_[0x0E],
                       TableRowCounts_[0x17], TableRowCounts_[0x14], TableRowCounts_[0x11],
                       TableRowCounts_[0x1A], TableRowCounts_[0x1B], TableRowCounts_[0x2B],
                       TableRowCounts_[0x2D], TableRowCounts_[0x2C] };
            break;
        case ECodedIndexKind::HasFieldMarshal:
            /* Field(0x04), Param(0x08) */
            Counts = { TableRowCounts_[0x04], TableRowCounts_[0x08] };
            break;
        case ECodedIndexKind::HasDeclSecurity:
            /* TypeDef(0x02), Method(0x06), Assembly(0x20) */
            Counts = { TableRowCounts_[0x02], TableRowCounts_[0x06], TableRowCounts_[0x20] };
            break;
        case ECodedIndexKind::MemberRefParent:
            /* TypeDef(0x02), TypeRef(0x01), ModuleRef(0x1A), Method(0x06), TypeSpec(0x1B) */
            Counts = { TableRowCounts_[0x02], TableRowCounts_[0x01], TableRowCounts_[0x1A],
                       TableRowCounts_[0x06], TableRowCounts_[0x1B] };
            break;
        case ECodedIndexKind::HasSemantics:
            /* Event(0x14), Property(0x17) */
            Counts = { TableRowCounts_[0x14], TableRowCounts_[0x17] };
            break;
        case ECodedIndexKind::MethodDefOrRef:
            /* Method(0x06), MemberRef(0x0A) */
            Counts = { TableRowCounts_[0x06], TableRowCounts_[0x0A] };
            break;
        case ECodedIndexKind::MemberForwarded:
            /* Field(0x04), Method(0x06) */
            Counts = { TableRowCounts_[0x04], TableRowCounts_[0x06] };
            break;
        case ECodedIndexKind::Implementation:
            /* File(0x26), AssemblyRef(0x23), ExportedType(0x27) */
            Counts = { TableRowCounts_[0x26], TableRowCounts_[0x23], TableRowCounts_[0x27] };
            break;
        case ECodedIndexKind::CustomAttributeType:
            /* 未使用(0), 未使用(1), Method(0x06), MemberRef(0x0A), 未使用(4) */
            Counts = { 0, 0, TableRowCounts_[0x06], TableRowCounts_[0x0A], 0 };
            break;
        case ECodedIndexKind::ResolutionScope:
            /* Module(0x00), ModuleRef(0x1A), AssemblyRef(0x23), TypeRef(0x01) */
            Counts = { TableRowCounts_[0x00], TableRowCounts_[0x1A], TableRowCounts_[0x23],
                       TableRowCounts_[0x01] };
            break;
        case ECodedIndexKind::TypeOrMethodDef:
            /* TypeDef(0x02), MethodDef(0x06) */
            Counts = { TableRowCounts_[0x02], TableRowCounts_[0x06] };
            break;
        default:
            break;
        }

        return Counts;
    }

    /** 获取编码索引的标签位数 */
    int32_t FPeMetadataParser::GetCodedIndexTagBits(ECodedIndexKind Kind) const
    {
        switch (Kind)
        {
        case ECodedIndexKind::TypeDefOrRef:       return 2;
        case ECodedIndexKind::HasConstant:         return 2;
        case ECodedIndexKind::HasCustomAttribute:  return 5;
        case ECodedIndexKind::HasFieldMarshal:     return 1;
        case ECodedIndexKind::HasDeclSecurity:     return 2;
        case ECodedIndexKind::MemberRefParent:     return 3;
        case ECodedIndexKind::HasSemantics:        return 1;
        case ECodedIndexKind::MethodDefOrRef:      return 1;
        case ECodedIndexKind::MemberForwarded:     return 1;
        case ECodedIndexKind::Implementation:      return 2;
        case ECodedIndexKind::CustomAttributeType: return 3;
        case ECodedIndexKind::ResolutionScope:     return 2;
        case ECodedIndexKind::TypeOrMethodDef:     return 1;
        default:                                    return 2;
        }
    }

    /** 计算编码索引的字节大小 */
    int32_t FPeMetadataParser::CalcCodedIndexSize(int32_t TagBits, const TArray<int32_t>& TableCounts) const
    {
        /* 编码索引的行数范围 = 2^TagBits * MaxRowCount */
        /* 如果最大行数 < 2^(16-TagBits)，使用2字节；否则使用4字节 */
        int32_t MaxRows = 0;
        for (int32_t Count : TableCounts)
        {
            if (Count > MaxRows)
            {
                MaxRows = Count;
            }
        }

        /* 编码索引值 = (RowIndex << TagBits) | Tag */
        /* 最大值 = MaxRows << TagBits */
        if (MaxRows < (1 << (16 - TagBits)))
        {
            return 2;
        }
        return 4;
    }

    /** 计算简单索引的字节大小 */
    int32_t FPeMetadataParser::CalcSimpleIndexSize(int32_t TableCount) const
    {
        /* 行号从1开始，最大行号 = TableCount */
        if (TableCount < 0xFFFF)
        {
            return 2;
        }
        return 4;
    }

    /** 计算字符串索引的字节大小 */
    int32_t FPeMetadataParser::GetStringIndexSize() const
    {
        /* HeapSizes bit 0 = #Strings使用4字节索引 */
        return (HeapSizes_ & 0x01) ? 4 : 2;
    }

    /** 计算GUID索引的字节大小 */
    int32_t FPeMetadataParser::GetGuidIndexSize() const
    {
        /* HeapSizes bit 1 = #GUID使用4字节索引 */
        return (HeapSizes_ & 0x02) ? 4 : 2;
    }

    /** 计算Blob索引的字节大小 */
    int32_t FPeMetadataParser::GetBlobIndexSize() const
    {
        /* HeapSizes bit 2 = #Blob使用4字节索引 */
        return (HeapSizes_ & 0x04) ? 4 : 2;
    }

} // namespace ir2cpp
