#include "ir2cpp_runtime/RuntimeSignatureParser.h"

namespace ir2cpp_runtime
{

    /** 构造函数 */
    FRuntimeSignatureParser::FRuntimeSignatureParser()
    {
    }

    /** 析构函数 */
    FRuntimeSignatureParser::~FRuntimeSignatureParser()
    {
    }

    /**
     * 从Blob中读取压缩无符号整数（ECMA-335 II.23.2）
     */
    int32_t FRuntimeSignatureParser::ReadCompressedUInt(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return 0;
        }

        uint8_t FirstByte = Blob[Offset];

        if ((FirstByte & 0x80) == 0)
        {
            /* 0xxxxxxx：1字节编码 */
            Offset += 1;
            return static_cast<int32_t>(FirstByte & 0x7F);
        }
        else if ((FirstByte & 0xC0) == 0x80)
        {
            /* 10xxxxxx：2字节编码 */
            if (Offset + 2 > static_cast<int32_t>(Blob.size()))
            {
                return 0;
            }
            int32_t Value = (static_cast<int32_t>(FirstByte & 0x3F) << 8)
                | static_cast<int32_t>(Blob[Offset + 1]);
            Offset += 2;
            return Value;
        }
        else if ((FirstByte & 0xE0) == 0xC0)
        {
            /* 110xxxxx：4字节编码 */
            if (Offset + 4 > static_cast<int32_t>(Blob.size()))
            {
                return 0;
            }
            int32_t Value = (static_cast<int32_t>(FirstByte & 0x1F) << 24)
                | (static_cast<int32_t>(Blob[Offset + 1]) << 16)
                | (static_cast<int32_t>(Blob[Offset + 2]) << 8)
                | static_cast<int32_t>(Blob[Offset + 3]);
            Offset += 4;
            return Value;
        }

        return 0;
    }

    /**
     * 从Blob中读取单字节
     */
    uint8_t FRuntimeSignatureParser::ReadByte(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return 0;
        }
        return Blob[Offset++];
    }

    /**
     * 解析TypeDefOrRefOrSpecEncoded编码标记
     */
    int32_t FRuntimeSignatureParser::ParseTypeDefOrRefEncoded(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        int32_t EncodedValue = ReadCompressedUInt(Blob, Offset);
        int32_t Tag = EncodedValue & 0x03;
        int32_t RowIndex = EncodedValue >> 2;
        return (Tag << 24) | (RowIndex & 0x00FFFFFF);
    }

    /**
     * 递归解析类型（轻量版）
     * 不支持CMOD_REQD/CMOD_OPT/MODIFIER/INTERNAL等罕见类型
     * 遇到不支持的类型时调用SkipType跳过
     */
    bool FRuntimeSignatureParser::ParseType(const TArray<uint8_t>& Blob, int32_t& Offset, FRtSignatureType& OutType, int32_t Depth)
    {
        /* 递归深度检查 */
        if (Depth > RT_MAX_SIGNATURE_PARSE_DEPTH)
        {
            return false;
        }

        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return false;
        }

        uint8_t ElementType = ReadByte(Blob, Offset);
        OutType.ElementType = ElementType;

        switch (ElementType)
        {
        case RT_ELEMENT_TYPE_VOID:
        case RT_ELEMENT_TYPE_BOOLEAN:
        case RT_ELEMENT_TYPE_CHAR:
        case RT_ELEMENT_TYPE_I1:
        case RT_ELEMENT_TYPE_U1:
        case RT_ELEMENT_TYPE_I2:
        case RT_ELEMENT_TYPE_U2:
        case RT_ELEMENT_TYPE_I4:
        case RT_ELEMENT_TYPE_U4:
        case RT_ELEMENT_TYPE_I8:
        case RT_ELEMENT_TYPE_U8:
        case RT_ELEMENT_TYPE_R4:
        case RT_ELEMENT_TYPE_R8:
        case RT_ELEMENT_TYPE_STRING:
        case RT_ELEMENT_TYPE_OBJECT:
        case RT_ELEMENT_TYPE_TYPEDBYREF:
        case RT_ELEMENT_TYPE_I:
        case RT_ELEMENT_TYPE_U:
            /* 简单类型，无需额外数据 */
            return true;

        case RT_ELEMENT_TYPE_PTR:
        {
            /* PTR：后跟Type */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            OutType.InnerType = Inner;
            return true;
        }

        case RT_ELEMENT_TYPE_BYREF:
        {
            /* BYREF：后跟Type */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            OutType.InnerType = Inner;
            return true;
        }

        case RT_ELEMENT_TYPE_VALUETYPE:
        {
            /* VALUETYPE：后跟TypeDefOrRefOrSpecEncoded */
            OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);
            return true;
        }

        case RT_ELEMENT_TYPE_CLASS:
        {
            /* CLASS：后跟TypeDefOrRefOrSpecEncoded */
            OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);
            return true;
        }

        case RT_ELEMENT_TYPE_VAR:
        {
            /* VAR：类级别泛型参数 */
            OutType.GenericParamNumber = ReadCompressedUInt(Blob, Offset);
            return true;
        }

        case RT_ELEMENT_TYPE_MVAR:
        {
            /* MVAR：方法级别泛型参数 */
            OutType.GenericParamNumber = ReadCompressedUInt(Blob, Offset);
            return true;
        }

        case RT_ELEMENT_TYPE_ARRAY:
        {
            /* ARRAY：后跟Type, Rank, NumSizes, Sizes, NumLoBounds, LoBounds */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            OutType.InnerType = Inner;

            /* 解析秩 */
            OutType.ArrayRank = ReadCompressedUInt(Blob, Offset);

            /* 跳过维度大小 */
            int32_t NumSizes = ReadCompressedUInt(Blob, Offset);
            for (int32_t i = 0; i < NumSizes; ++i)
            {
                ReadCompressedUInt(Blob, Offset);
            }

            /* 跳过维度下界 */
            int32_t NumLoBounds = ReadCompressedUInt(Blob, Offset);
            for (int32_t i = 0; i < NumLoBounds; ++i)
            {
                ReadCompressedUInt(Blob, Offset);
            }

            return true;
        }

        case RT_ELEMENT_TYPE_GENERICINST:
        {
            /* GENERICINST：后跟CLASS|VALUETYPE, Token, GenArgCount, Args */
            /* 读取类或值类型标记 */
            ReadByte(Blob, Offset);

            /* 读取TypeDefOrRefOrSpecEncoded */
            OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);

            /* 读取泛型参数数量 */
            OutType.GenericArgCount = ReadCompressedUInt(Blob, Offset);

            /* 递归解析各泛型参数类型 */
            OutType.GenericArgs.resize(OutType.GenericArgCount);
            for (int32_t i = 0; i < OutType.GenericArgCount; ++i)
            {
                if (!ParseType(Blob, Offset, OutType.GenericArgs[i], Depth + 1))
                {
                    return false;
                }
            }

            return true;
        }

        case RT_ELEMENT_TYPE_FNPTR:
        {
            /* FNPTR：运行时不需要完整解析，直接跳过方法签名 */
            /* 注意：ParseType已经读取了ElementType字节，此处需要内联跳过逻辑 */
            /* 因为SkipType会再读一个ElementType字节，导致偏移错位 */
            uint8_t CallingConv = ReadByte(Blob, Offset);
            if ((CallingConv & RT_CALLING_CONVENTION_GENERIC) != 0)
            {
                ReadCompressedUInt(Blob, Offset);
            }
            int32_t ParamCount = ReadCompressedUInt(Blob, Offset);
            /* 跳过返回类型 */
            if (!SkipType(Blob, Offset, Depth + 1))
            {
                return false;
            }
            /* 跳过参数类型 */
            for (int32_t i = 0; i < ParamCount; ++i)
            {
                if (!SkipType(Blob, Offset, Depth + 1))
                {
                    return false;
                }
            }
            return true;
        }

        case RT_ELEMENT_TYPE_SZARRAY:
        {
            /* SZARRAY：一维零基数组 */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            OutType.InnerType = Inner;
            OutType.ArrayRank = 1;
            return true;
        }

        case RT_ELEMENT_TYPE_PINNED:
        {
            /* PINNED：固定类型，后跟Type */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            OutType.InnerType = Inner;
            return true;
        }

        case RT_ELEMENT_TYPE_CMOD_REQD:
        case RT_ELEMENT_TYPE_CMOD_OPT:
        {
            /* 修饰符类型：跳过修饰符Token，解析被修饰的类型 */
            ParseTypeDefOrRefEncoded(Blob, Offset);

            /* 解析被修饰的实际类型 */
            auto Inner = std::make_shared<FRtSignatureType>();
            if (!ParseType(Blob, Offset, *Inner, Depth + 1))
            {
                return false;
            }
            /* 用被修饰的类型替换当前类型 */
            OutType = *Inner;
            return true;
        }

        case RT_ELEMENT_TYPE_SENTINEL:
        {
            /* SENTINEL：vararg哨兵，仅标记 */
            return true;
        }

        default:
            /* 未知类型，跳过 */
            return false;
        }
    }

    /**
     * 跳过类型（不解析内容，仅移动偏移）
     * 用于FNPTR等运行时不需要完整解析的嵌套签名
     */
    bool FRuntimeSignatureParser::SkipType(const TArray<uint8_t>& Blob, int32_t& Offset, int32_t Depth)
    {
        if (Depth > RT_MAX_SIGNATURE_PARSE_DEPTH)
        {
            return false;
        }

        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return false;
        }

        uint8_t ElementType = ReadByte(Blob, Offset);

        switch (ElementType)
        {
        case RT_ELEMENT_TYPE_VOID:
        case RT_ELEMENT_TYPE_BOOLEAN:
        case RT_ELEMENT_TYPE_CHAR:
        case RT_ELEMENT_TYPE_I1:
        case RT_ELEMENT_TYPE_U1:
        case RT_ELEMENT_TYPE_I2:
        case RT_ELEMENT_TYPE_U2:
        case RT_ELEMENT_TYPE_I4:
        case RT_ELEMENT_TYPE_U4:
        case RT_ELEMENT_TYPE_I8:
        case RT_ELEMENT_TYPE_U8:
        case RT_ELEMENT_TYPE_R4:
        case RT_ELEMENT_TYPE_R8:
        case RT_ELEMENT_TYPE_STRING:
        case RT_ELEMENT_TYPE_OBJECT:
        case RT_ELEMENT_TYPE_TYPEDBYREF:
        case RT_ELEMENT_TYPE_I:
        case RT_ELEMENT_TYPE_U:
        case RT_ELEMENT_TYPE_SENTINEL:
            /* 简单类型，无额外数据 */
            return true;

        case RT_ELEMENT_TYPE_PTR:
        case RT_ELEMENT_TYPE_BYREF:
        case RT_ELEMENT_TYPE_SZARRAY:
        case RT_ELEMENT_TYPE_PINNED:
            /* 后跟一个Type */
            return SkipType(Blob, Offset, Depth + 1);

        case RT_ELEMENT_TYPE_VALUETYPE:
        case RT_ELEMENT_TYPE_CLASS:
            /* 后跟TypeDefOrRefOrSpecEncoded */
            ParseTypeDefOrRefEncoded(Blob, Offset);
            return true;

        case RT_ELEMENT_TYPE_VAR:
        case RT_ELEMENT_TYPE_MVAR:
            /* 后跟编号 */
            ReadCompressedUInt(Blob, Offset);
            return true;

        case RT_ELEMENT_TYPE_ARRAY:
        {
            /* 后跟Type, Rank, NumSizes, Sizes, NumLoBounds, LoBounds */
            if (!SkipType(Blob, Offset, Depth + 1))
            {
                return false;
            }
            int32_t Rank = ReadCompressedUInt(Blob, Offset);
            int32_t NumSizes = ReadCompressedUInt(Blob, Offset);
            for (int32_t i = 0; i < NumSizes; ++i)
            {
                ReadCompressedUInt(Blob, Offset);
            }
            int32_t NumLoBounds = ReadCompressedUInt(Blob, Offset);
            for (int32_t i = 0; i < NumLoBounds; ++i)
            {
                ReadCompressedUInt(Blob, Offset);
            }
            return true;
        }

        case RT_ELEMENT_TYPE_GENERICINST:
        {
            /* 后跟CLASS|VALUETYPE, Token, GenArgCount, Args */
            ReadByte(Blob, Offset);
            ParseTypeDefOrRefEncoded(Blob, Offset);
            int32_t GenArgCount = ReadCompressedUInt(Blob, Offset);
            for (int32_t i = 0; i < GenArgCount; ++i)
            {
                if (!SkipType(Blob, Offset, Depth + 1))
                {
                    return false;
                }
            }
            return true;
        }

        case RT_ELEMENT_TYPE_FNPTR:
        {
            /* 跳过方法签名 */
            uint8_t CallingConv = ReadByte(Blob, Offset);
            if ((CallingConv & RT_CALLING_CONVENTION_GENERIC) != 0)
            {
                ReadCompressedUInt(Blob, Offset);
            }
            int32_t ParamCount = ReadCompressedUInt(Blob, Offset);
            /* 跳过返回类型 */
            if (!SkipType(Blob, Offset, Depth + 1))
            {
                return false;
            }
            /* 跳过参数类型 */
            for (int32_t i = 0; i < ParamCount; ++i)
            {
                if (!SkipType(Blob, Offset, Depth + 1))
                {
                    return false;
                }
            }
            return true;
        }

        case RT_ELEMENT_TYPE_CMOD_REQD:
        case RT_ELEMENT_TYPE_CMOD_OPT:
        {
            /* 跳过修饰符Token和被修饰的类型 */
            ParseTypeDefOrRefEncoded(Blob, Offset);
            return SkipType(Blob, Offset, Depth + 1);
        }

        default:
            return false;
        }
    }

    /**
     * 解析方法签名Blob
     */
    bool FRuntimeSignatureParser::ParseMethodSignature(const TArray<uint8_t>& Blob, FRtMethodSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取调用约定 */
        OutSig.CallingConvention = ReadByte(Blob, Offset);

        /* 如果是泛型方法，读取泛型参数数量 */
        if ((OutSig.CallingConvention & RT_CALLING_CONVENTION_GENERIC) != 0)
        {
            OutSig.GenericParamCount = ReadCompressedUInt(Blob, Offset);
        }

        /* 读取参数数量 */
        OutSig.ParamCount = ReadCompressedUInt(Blob, Offset);

        /* 解析返回类型 */
        if (!ParseType(Blob, Offset, OutSig.ReturnType, 0))
        {
            return false;
        }

        /* 解析各参数类型 */
        OutSig.ParamTypes.resize(OutSig.ParamCount);
        for (int32_t i = 0; i < OutSig.ParamCount; ++i)
        {
            /* 处理vararg哨兵 */
            if (Offset < static_cast<int32_t>(Blob.size())
                && Blob[Offset] == RT_ELEMENT_TYPE_SENTINEL)
            {
                Offset++;
            }

            if (!ParseType(Blob, Offset, OutSig.ParamTypes[i], 0))
            {
                return false;
            }
        }

        return true;
    }

    /**
     * 解析MethodSpec签名Blob
     */
    bool FRuntimeSignatureParser::ParseMethodSpec(const TArray<uint8_t>& Blob, FRtMethodSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取MethodSpec签名头标记（0x0A） */
        uint8_t Header = ReadByte(Blob, Offset);
        if (Header != RT_SIGNATURE_METHOD_SPEC)
        {
            return false;
        }

        /* 读取泛型参数数量 */
        OutSig.GenericParamCount = ReadCompressedUInt(Blob, Offset);
        OutSig.ParamCount = OutSig.GenericParamCount;
        OutSig.CallingConvention = RT_CALLING_CONVENTION_GENERIC;

        /* 解析各泛型实参类型 */
        OutSig.ParamTypes.resize(OutSig.GenericParamCount);
        for (int32_t i = 0; i < OutSig.GenericParamCount; ++i)
        {
            if (!ParseType(Blob, Offset, OutSig.ParamTypes[i], 0))
            {
                return false;
            }
        }

        return true;
    }

    /**
     * 解析字段签名Blob
     */
    bool FRuntimeSignatureParser::ParseFieldSignature(const TArray<uint8_t>& Blob, FRtSignatureType& OutType)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取字段签名头标记（0x06） */
        uint8_t Header = ReadByte(Blob, Offset);
        if (Header != RT_SIGNATURE_FIELD)
        {
            return false;
        }

        /* 解析字段类型 */
        return ParseType(Blob, Offset, OutType, 0);
    }

    /**
     * 解析TypeSpec签名Blob
     */
    bool FRuntimeSignatureParser::ParseTypeSpec(const TArray<uint8_t>& Blob, FRtSignatureType& OutType)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;
        return ParseType(Blob, Offset, OutType, 0);
    }

} // namespace ir2cpp_runtime
