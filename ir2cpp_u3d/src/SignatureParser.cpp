#include "ir2cpp/SignatureParser.h"

namespace ir2cpp
{

    /** 构造函数 */
    FSignatureParser::FSignatureParser()
    {
    }

    /** 析构函数 */
    FSignatureParser::~FSignatureParser()
    {
    }

    /**
     * 从Blob中读取压缩无符号整数（ECMA-335 II.23.2）
     * 1字节：0xxxxxxx（0-127）
     * 2字节：10xxxxxx xxxxxxxx（0-16383）
     * 4字节：11xxxxxx xxxxxxxx xxxxxxxx xxxxxxxx（0-536870911）
     */
    int32_t FSignatureParser::ReadCompressedUInt(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return 0;
        }

        uint8_t FirstByte = Blob[Offset];

        if ((FirstByte & 0x80) == 0)
        {
            /* 0xxxxxxx：1字节编码，值范围0-127 */
            Offset += 1;
            return static_cast<int32_t>(FirstByte & 0x7F);
        }
        else if ((FirstByte & 0xC0) == 0x80)
        {
            /* 10xxxxxx：2字节编码，值范围0-16383 */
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
            /* 110xxxxx：4字节编码，值范围0-536870911 */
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
     * 从Blob中读取压缩有符号整数（ECMA-335 II.23.2）
     * 编码方式与无符号相同，但值需要根据位数进行符号扩展
     * 1字节编码：7位值，第6位为符号位，范围-64~63
     * 2字节编码：14位值，第13位为符号位，范围-8192~8191
     * 4字节编码：28位值，第27位为符号位，范围-268435456~268435455
     */
    int32_t FSignatureParser::ReadCompressedInt(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        int32_t StartOffset = Offset;
        int32_t RawValue = ReadCompressedUInt(Blob, Offset);

        if (Offset == StartOffset)
        {
            return 0;
        }

        /* 计算读取了多少字节 */
        int32_t BytesRead = Offset - StartOffset;
        int32_t Value = RawValue;

        if (BytesRead == 1)
        {
            /* 7位值，第6位为符号位 */
            if ((Value & 0x40) != 0)
            {
                Value |= static_cast<int32_t>(0xFFFFFF80); /* 符号扩展 */
            }
        }
        else if (BytesRead == 2)
        {
            /* 14位值，第13位为符号位 */
            if ((Value & 0x2000) != 0)
            {
                Value |= static_cast<int32_t>(0xFFFFC000); /* 符号扩展 */
            }
        }
        else if (BytesRead == 4)
        {
            /* 28位值，第27位为符号位 */
            if ((Value & 0x10000000) != 0)
            {
                Value |= static_cast<int32_t>(0xF0000000); /* 符号扩展 */
            }
        }

        return Value;
    }

    /**
     * 从Blob中读取单字节
     */
    uint8_t FSignatureParser::ReadByte(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        if (Offset >= static_cast<int32_t>(Blob.size()))
        {
            return 0;
        }
        return Blob[Offset++];
    }

    /**
     * 解析TypeDefOrRefOrSpecEncoded编码标记（ECMA-335 II.23.2.8）
     * 压缩无符号整数的低2位为标签（0=TypeDef, 1=TypeRef, 2=TypeSpec）
     * 其余位为行索引（1-based）
     * 返回值编码：(Tag << 24) | RowIndex，便于后续区分类型
     */
    int32_t FSignatureParser::ParseTypeDefOrRefEncoded(const TArray<uint8_t>& Blob, int32_t& Offset) const
    {
        int32_t EncodedValue = ReadCompressedUInt(Blob, Offset);
        int32_t Tag = EncodedValue & 0x03;       /* 低2位为标签 */
        int32_t RowIndex = EncodedValue >> 2;     /* 其余位为行索引（1-based） */

        /* 编码为 (Tag << 24) | RowIndex，方便后续解析 */
        return (Tag << 24) | (RowIndex & 0x00FFFFFF);
    }

    /**
     * 从Blob中递归解析类型（ECMA-335 II.23.2.14 Type）
     * 支持所有元素类型的递归解析
     * 核心递归入口：GENERICINST、PTR、BYREF、SZARRAY、ARRAY、PINNED、FNPTR等
     * 都会递归调用此方法解析嵌套类型
     */
    bool FSignatureParser::ParseType(const TArray<uint8_t>& Blob, int32_t& Offset, FSignatureType& OutType, int32_t Depth)
    {
        /* 递归深度检查，防止恶意blob导致栈溢出 */
        if (Depth > MAX_SIGNATURE_PARSE_DEPTH)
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
        case ELEMENT_TYPE_VOID:
        case ELEMENT_TYPE_BOOLEAN:
        case ELEMENT_TYPE_CHAR:
        case ELEMENT_TYPE_I1:
        case ELEMENT_TYPE_U1:
        case ELEMENT_TYPE_I2:
        case ELEMENT_TYPE_U2:
        case ELEMENT_TYPE_I4:
        case ELEMENT_TYPE_U4:
        case ELEMENT_TYPE_I8:
        case ELEMENT_TYPE_U8:
        case ELEMENT_TYPE_R4:
        case ELEMENT_TYPE_R8:
        case ELEMENT_TYPE_STRING:
        case ELEMENT_TYPE_OBJECT:
        case ELEMENT_TYPE_TYPEDBYREF:
        case ELEMENT_TYPE_I:
        case ELEMENT_TYPE_U:
            /* 简单类型，无需额外数据 */
            return true;

        case ELEMENT_TYPE_PTR:
        {
            /* PTR：后跟Type（非托管指针） */
            auto InnerType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *InnerType, Depth + 1))
            {
                return false;
            }
            OutType.ElementTypePtr = InnerType;
            return true;
        }

        case ELEMENT_TYPE_BYREF:
        {
            /* BYREF：后跟Type（托管引用） */
            auto InnerType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *InnerType, Depth + 1))
            {
                return false;
            }
            OutType.ElementTypePtr = InnerType;
            return true;
        }

        case ELEMENT_TYPE_VALUETYPE:
        {
            /* VALUETYPE：后跟TypeDefOrRefOrSpecEncoded */
            OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);
            return true;
        }

        case ELEMENT_TYPE_CLASS:
        {
            /* CLASS：后跟TypeDefOrRefOrSpecEncoded */
            OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);
            return true;
        }

        case ELEMENT_TYPE_VAR:
        {
            /* VAR：类级别泛型类型参数，后跟编号（压缩整数） */
            OutType.GenericParamNumber = ReadCompressedUInt(Blob, Offset);
            return true;
        }

        case ELEMENT_TYPE_MVAR:
        {
            /* MVAR：方法级别泛型类型参数，后跟编号（压缩整数） */
            OutType.GenericParamNumber = ReadCompressedUInt(Blob, Offset);
            return true;
        }

        case ELEMENT_TYPE_ARRAY:
        {
            /* ARRAY：后跟Type, Rank, NumSizes, Sizes, NumLoBounds, LoBounds */
            /* 解析元素类型 */
            auto InnerType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *InnerType, Depth + 1))
            {
                return false;
            }
            OutType.ElementTypePtr = InnerType;

            /* 解析秩（维度数） */
            OutType.ArrayRank = ReadCompressedUInt(Blob, Offset);

            /* 解析维度大小 */
            int32_t NumSizes = ReadCompressedUInt(Blob, Offset);
            OutType.ArraySizes.resize(NumSizes);
            for (int32_t i = 0; i < NumSizes; ++i)
            {
                OutType.ArraySizes[i] = ReadCompressedUInt(Blob, Offset);
            }

            /* 解析维度下界 */
            int32_t NumLoBounds = ReadCompressedUInt(Blob, Offset);
            OutType.ArrayLoBounds.resize(NumLoBounds);
            for (int32_t i = 0; i < NumLoBounds; ++i)
            {
                OutType.ArrayLoBounds[i] = ReadCompressedInt(Blob, Offset);
            }

            return true;
        }

        case ELEMENT_TYPE_GENERICINST:
        {
            /* GENERICINST：后跟CLASS|VALUETYPE, TypeDefOrRefEncoded, GenArgCount, Type1...TypeN */
            /* 读取类或值类型标记 */
            uint8_t GenericKind = ReadByte(Blob, Offset);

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

            /* 根据GenericKind修正ElementType为CLASS或VALUETYPE的泛型实例 */
            /* 保留OutType.ElementType为GENERICINST，通过GenericKind区分 */
            /* GenericKind存储在TypeDefOrRefIndex的高位（复用） */

            return true;
        }

        case ELEMENT_TYPE_FNPTR:
        {
            /* FNPTR：后跟MethodSig */
            auto FnSig = std::make_shared<FSignatureType>();

            /* 读取调用约定 */
            uint8_t CallingConv = ReadByte(Blob, Offset);

            int32_t GenParamCount = 0;
            /* 如果是泛型方法，读取泛型参数数量 */
            if ((CallingConv & CALLING_CONVENTION_GENERIC) != 0)
            {
                GenParamCount = ReadCompressedUInt(Blob, Offset);
            }

            /* 读取参数数量 */
            int32_t ParamCount = ReadCompressedUInt(Blob, Offset);

            /* 跳过返回类型和参数类型的完整解析 */
            /* 因为FNPTR嵌套在类型中，此处简化为标记类型 */
            FnSig->ElementType = ELEMENT_TYPE_FNPTR;
            FnSig->GenericParamNumber = GenParamCount;
            FnSig->ArrayRank = ParamCount; /* 复用ArrayRank存储参数数量 */

            /* 跳过返回类型 */
            FSignatureType RetType;
            if (!ParseType(Blob, Offset, RetType, Depth + 1))
            {
                return false;
            }

            /* 跳过各参数类型 */
            for (int32_t i = 0; i < ParamCount; ++i)
            {
                FSignatureType ParamType;
                if (!ParseType(Blob, Offset, ParamType, Depth + 1))
                {
                    return false;
                }
            }

            OutType.FunctionSig = FnSig;
            return true;
        }

        case ELEMENT_TYPE_SZARRAY:
        {
            /* SZARRAY：一维零基数组，后跟元素类型 */
            auto InnerType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *InnerType, Depth + 1))
            {
                return false;
            }
            OutType.ElementTypePtr = InnerType;
            OutType.ArrayRank = 1; /* 一维零基数组秩为1 */
            return true;
        }

        case ELEMENT_TYPE_CMOD_REQD:
        {
            /* CMOD_REQD：必需修饰符，后跟TypeDefOrRefOrSpecEncoded和Type */
            OutType.ModifierTokenIndex = ParseTypeDefOrRefEncoded(Blob, Offset);

            /* 解析被修饰的类型 */
            auto ModifiedType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *ModifiedType, Depth + 1))
            {
                return false;
            }
            OutType.ModifiedType = ModifiedType;

            /* 将OutType替换为被修饰的类型，但保留修饰符信息 */
            /* 修饰符类型信息保留在ModifierTokenIndex和ModifiedType中 */
            return true;
        }

        case ELEMENT_TYPE_CMOD_OPT:
        {
            /* CMOD_OPT：可选修饰符，后跟TypeDefOrRefOrSpecEncoded和Type */
            OutType.ModifierTokenIndex = ParseTypeDefOrRefEncoded(Blob, Offset);

            /* 解析被修饰的类型 */
            auto ModifiedType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *ModifiedType, Depth + 1))
            {
                return false;
            }
            OutType.ModifiedType = ModifiedType;

            return true;
        }

        case ELEMENT_TYPE_INTERNAL:
        {
            /* INTERNAL：运行时内部类型，后跟4字节（TypeHandle） */
            if (Offset + 4 > static_cast<int32_t>(Blob.size()))
            {
                return false;
            }
            /* 跳过4字节的内部类型句柄 */
            Offset += 4;
            return true;
        }

        case ELEMENT_TYPE_PINNED:
        {
            /* PINNED：固定类型，后跟Type */
            auto InnerType = std::make_shared<FSignatureType>();
            if (!ParseType(Blob, Offset, *InnerType, Depth + 1))
            {
                return false;
            }
            OutType.ElementTypePtr = InnerType;
            return true;
        }

        case ELEMENT_TYPE_SENTINEL:
        {
            /* SENTINEL：vararg方法的哨兵标记 */
            /* 哨兵本身不包含类型数据，仅作为标记 */
            return true;
        }

        case ELEMENT_TYPE_MODIFIER:
        {
            /* MODIFIER：与后续元素类型OR运算的修饰符标记 */
            /* 读取实际的元素类型 */
            if (Offset >= static_cast<int32_t>(Blob.size()))
            {
                return false;
            }
            uint8_t ModifiedElementType = ReadByte(Blob, Offset);
            OutType.ElementType = ModifiedElementType;

            /* 根据修改后的元素类型继续解析 */
            /* 对于被MODIFIER修饰的类型，递归解析 */
            switch (ModifiedElementType)
            {
            case ELEMENT_TYPE_VALUETYPE:
            case ELEMENT_TYPE_CLASS:
                OutType.TypeDefOrRefIndex = ParseTypeDefOrRefEncoded(Blob, Offset);
                break;
            default:
                break;
            }
            return true;
        }

        default:
            /* 未知的元素类型 */
            return false;
        }
    }

    /**
     * 解析TypeSpec签名Blob
     * TypeSpec签名直接以Type开头，无调用约定前缀
     */
    bool FSignatureParser::ParseTypeSpec(const TArray<uint8_t>& Blob, FSignatureType& OutType)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;
        return ParseType(Blob, Offset, OutType, 0);
    }

    /**
     * 解析MethodSpec签名Blob（泛型方法实例化）
     * MethodSpec格式：[0x0A] [GenArgCount] [Type1...TypeN]
     */
    bool FSignatureParser::ParseMethodSpec(const TArray<uint8_t>& Blob, FMethodSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取MethodSpec签名头标记（0x0A） */
        uint8_t Header = ReadByte(Blob, Offset);
        if (Header != SIGNATURE_METHOD_SPEC)
        {
            return false;
        }

        /* 读取泛型参数数量 */
        OutSig.GenericParamCount = ReadCompressedUInt(Blob, Offset);
        OutSig.ParamCount = OutSig.GenericParamCount;
        OutSig.CallingConvention = CALLING_CONVENTION_GENERIC;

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
     * 解析MethodDef/MemberRef签名Blob
     * MethodSig格式：[CallingConv] [GenParamCount] [ParamCount] [RetType] [Param1...ParamN]
     */
    bool FSignatureParser::ParseMethodSignature(const TArray<uint8_t>& Blob, FMethodSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取调用约定 */
        OutSig.CallingConvention = ReadByte(Blob, Offset);

        /* 如果是泛型方法，读取泛型参数数量 */
        if ((OutSig.CallingConvention & CALLING_CONVENTION_GENERIC) != 0)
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
            /* 处理vararg哨兵：遇到SENTINEL后继续解析剩余参数 */
            if (Offset < static_cast<int32_t>(Blob.size())
                && Blob[Offset] == ELEMENT_TYPE_SENTINEL)
            {
                /* 跳过哨兵标记 */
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
     * 解析Field签名Blob
     * FieldSig格式：[0x06=FIELD] [Type]
     */
    bool FSignatureParser::ParseFieldSignature(const TArray<uint8_t>& Blob, FFieldSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取字段签名头标记（0x06） */
        uint8_t Header = ReadByte(Blob, Offset);
        if (Header != SIGNATURE_FIELD)
        {
            return false;
        }

        /* 解析字段类型 */
        return ParseType(Blob, Offset, OutSig.FieldType, 0);
    }

    /**
     * 解析LocalVarSig签名Blob
     * LocalVarSig格式：[0x07=LOCAL_SIG] [Count] [Type1...TypeN]
     */
    bool FSignatureParser::ParseLocalVarSig(const TArray<uint8_t>& Blob, FLocalVarSignature& OutSig)
    {
        if (Blob.empty())
        {
            return false;
        }

        int32_t Offset = 0;

        /* 读取局部变量签名头标记（0x07） */
        uint8_t Header = ReadByte(Blob, Offset);
        if (Header != SIGNATURE_LOCAL_SIG)
        {
            return false;
        }

        /* 读取局部变量数量 */
        int32_t Count = ReadCompressedUInt(Blob, Offset);

        /* 解析各局部变量类型 */
        OutSig.LocalTypes.resize(Count);
        for (int32_t i = 0; i < Count; ++i)
        {
            if (!ParseType(Blob, Offset, OutSig.LocalTypes[i], 0))
            {
                return false;
            }
        }

        return true;
    }

    /**
     * 将解析后的签名类型转换为IR类型种类
     */
    EIrpTypeKind FSignatureParser::SignatureTypeToIrTypeKind(const FSignatureType& SigType) const
    {
        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_VOID:
            return EIrpTypeKind::Void;

        case ELEMENT_TYPE_BOOLEAN:
        case ELEMENT_TYPE_CHAR:
        case ELEMENT_TYPE_I1:
        case ELEMENT_TYPE_U1:
        case ELEMENT_TYPE_I2:
        case ELEMENT_TYPE_U2:
        case ELEMENT_TYPE_I4:
        case ELEMENT_TYPE_U4:
            return EIrpTypeKind::I4;

        case ELEMENT_TYPE_I8:
        case ELEMENT_TYPE_U8:
            return EIrpTypeKind::I8;

        case ELEMENT_TYPE_R4:
            return EIrpTypeKind::R4;

        case ELEMENT_TYPE_R8:
            return EIrpTypeKind::R8;

        case ELEMENT_TYPE_I:
        case ELEMENT_TYPE_U:
        case ELEMENT_TYPE_PTR:
            return EIrpTypeKind::Ptr;

        case ELEMENT_TYPE_BYREF:
            return EIrpTypeKind::ByRef;

        case ELEMENT_TYPE_VALUETYPE:
            return EIrpTypeKind::ValueType;

        case ELEMENT_TYPE_CLASS:
        case ELEMENT_TYPE_STRING:
        case ELEMENT_TYPE_OBJECT:
            return EIrpTypeKind::Class;

        case ELEMENT_TYPE_SZARRAY:
            return EIrpTypeKind::SzArray;

        case ELEMENT_TYPE_ARRAY:
            return EIrpTypeKind::Array;

        case ELEMENT_TYPE_GENERICINST:
            return EIrpTypeKind::GenericInst;

        case ELEMENT_TYPE_VAR:
            return EIrpTypeKind::Var;

        case ELEMENT_TYPE_MVAR:
            return EIrpTypeKind::MVar;

        case ELEMENT_TYPE_FNPTR:
            return EIrpTypeKind::FnPtr;

        case ELEMENT_TYPE_TYPEDBYREF:
            return EIrpTypeKind::ValueType;

        case ELEMENT_TYPE_PINNED:
            /* 固定类型的IR类型由其内部类型决定 */
            if (SigType.ElementTypePtr)
            {
                return SignatureTypeToIrTypeKind(*SigType.ElementTypePtr);
            }
            return EIrpTypeKind::Ptr;

        case ELEMENT_TYPE_CMOD_REQD:
            return EIrpTypeKind::ModReq;

        case ELEMENT_TYPE_CMOD_OPT:
            return EIrpTypeKind::ModOpt;

        default:
            return EIrpTypeKind::Void;
        }
    }

    /**
     * 将解析后的签名类型转换为IR栈类型
     */
    EIrpStackType FSignatureParser::SignatureTypeToStackType(const FSignatureType& SigType) const
    {
        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_VOID:
            return EIrpStackType::I4; /* void在栈上映射为I4（占位） */

        case ELEMENT_TYPE_BOOLEAN:
        case ELEMENT_TYPE_CHAR:
        case ELEMENT_TYPE_I1:
        case ELEMENT_TYPE_U1:
        case ELEMENT_TYPE_I2:
        case ELEMENT_TYPE_U2:
        case ELEMENT_TYPE_I4:
        case ELEMENT_TYPE_U4:
            return EIrpStackType::I4;

        case ELEMENT_TYPE_I8:
        case ELEMENT_TYPE_U8:
            return EIrpStackType::I8;

        case ELEMENT_TYPE_R4:
            return EIrpStackType::R4;

        case ELEMENT_TYPE_R8:
            return EIrpStackType::R8;

        case ELEMENT_TYPE_I:
        case ELEMENT_TYPE_U:
        case ELEMENT_TYPE_PTR:
            return EIrpStackType::Ptr;

        case ELEMENT_TYPE_BYREF:
            return EIrpStackType::Ref;

        case ELEMENT_TYPE_STRING:
        case ELEMENT_TYPE_OBJECT:
        case ELEMENT_TYPE_CLASS:
            return EIrpStackType::Obj;

        case ELEMENT_TYPE_VALUETYPE:
        case ELEMENT_TYPE_TYPEDBYREF:
            return EIrpStackType::ValueType;

        case ELEMENT_TYPE_SZARRAY:
        case ELEMENT_TYPE_ARRAY:
            return EIrpStackType::Obj; /* 数组是引用类型 */

        case ELEMENT_TYPE_GENERICINST:
        {
            /* 泛型实例化需要判断是值类型还是引用类型 */
            /* GENERICINST后跟的第一个字节是CLASS或VALUETYPE */
            /* 通过TypeDefOrRefIndex的高位判断（GenericKind） */
            /* 简化处理：如果泛型基类型是VALUETYPE，则为值类型 */
            /* 否则为引用类型 */
            /* 这里需要更多信息才能准确判断，暂时按引用类型处理 */
            /* 实际使用时应结合元数据表判断 */
            return EIrpStackType::Obj;
        }

        case ELEMENT_TYPE_VAR:
        case ELEMENT_TYPE_MVAR:
            /* 泛型参数在运行时可能是值类型或引用类型 */
            /* 默认按引用类型处理（装箱后的表示） */
            return EIrpStackType::Obj;

        case ELEMENT_TYPE_FNPTR:
            return EIrpStackType::Ptr; /* 函数指针等同于原生指针 */

        case ELEMENT_TYPE_PINNED:
            /* 固定类型的栈类型由其内部类型决定 */
            if (SigType.ElementTypePtr)
            {
                return SignatureTypeToStackType(*SigType.ElementTypePtr);
            }
            return EIrpStackType::Ptr;

        case ELEMENT_TYPE_CMOD_REQD:
        case ELEMENT_TYPE_CMOD_OPT:
            /* 修饰符类型的栈类型由被修饰的类型决定 */
            if (SigType.ModifiedType)
            {
                return SignatureTypeToStackType(*SigType.ModifiedType);
            }
            return EIrpStackType::I4;

        default:
            return EIrpStackType::I4;
        }
    }

    /**
     * 获取签名类型的人类可读字符串表示
     */
    FString FSignatureParser::SignatureTypeToString(const FSignatureType& SigType) const
    {
        /* 辅助lambda：格式化字符串 */
        auto FormatStr = [](const char* Fmt, auto... Args) -> FString
        {
            char Buf[4096];
            snprintf(Buf, sizeof(Buf), Fmt, Args...);
            return FString(Buf);
        };

        switch (SigType.ElementType)
        {
        case ELEMENT_TYPE_END:
            return "END";

        case ELEMENT_TYPE_VOID:
            return "void";

        case ELEMENT_TYPE_BOOLEAN:
            return "bool";

        case ELEMENT_TYPE_CHAR:
            return "char";

        case ELEMENT_TYPE_I1:
            return "int8";

        case ELEMENT_TYPE_U1:
            return "uint8";

        case ELEMENT_TYPE_I2:
            return "int16";

        case ELEMENT_TYPE_U2:
            return "uint16";

        case ELEMENT_TYPE_I4:
            return "int32";

        case ELEMENT_TYPE_U4:
            return "uint32";

        case ELEMENT_TYPE_I8:
            return "int64";

        case ELEMENT_TYPE_U8:
            return "uint64";

        case ELEMENT_TYPE_R4:
            return "float32";

        case ELEMENT_TYPE_R8:
            return "float64";

        case ELEMENT_TYPE_STRING:
            return "string";

        case ELEMENT_TYPE_PTR:
        {
            FString Inner = SigType.ElementTypePtr ? SignatureTypeToString(*SigType.ElementTypePtr) : "?";
            return Inner + "*";
        }

        case ELEMENT_TYPE_BYREF:
        {
            FString Inner = SigType.ElementTypePtr ? SignatureTypeToString(*SigType.ElementTypePtr) : "?";
            return Inner + "&";
        }

        case ELEMENT_TYPE_VALUETYPE:
        {
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;
            const char* TagName = "TypeDef";
            if (Tag == TYPEDEFORREF_TYPEREF) TagName = "TypeRef";
            else if (Tag == TYPEDEFORREF_TYPESPEC) TagName = "TypeSpec";
            return FormatStr("valuetype [%s #%d]", TagName, RowIndex);
        }

        case ELEMENT_TYPE_CLASS:
        {
            int32_t Tag = (SigType.TypeDefOrRefIndex >> 24) & 0xFF;
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;
            const char* TagName = "TypeDef";
            if (Tag == TYPEDEFORREF_TYPEREF) TagName = "TypeRef";
            else if (Tag == TYPEDEFORREF_TYPESPEC) TagName = "TypeSpec";
            return FormatStr("class [%s #%d]", TagName, RowIndex);
        }

        case ELEMENT_TYPE_VAR:
            return FormatStr("T%d", SigType.GenericParamNumber);

        case ELEMENT_TYPE_MVAR:
            return FormatStr("!!%d", SigType.GenericParamNumber);

        case ELEMENT_TYPE_ARRAY:
        {
            FString Inner = SigType.ElementTypePtr ? SignatureTypeToString(*SigType.ElementTypePtr) : "?";
            FString Result = Inner + "[";
            for (int32_t i = 1; i < SigType.ArrayRank; ++i)
            {
                Result += ",";
            }
            Result += "]";

            /* 附加维度信息（如果有） */
            if (!SigType.ArraySizes.empty() || !SigType.ArrayLoBounds.empty())
            {
                Result += "(";
                bool First = true;
                for (int32_t i = 0; i < SigType.ArrayRank; ++i)
                {
                    if (!First) Result += ",";
                    First = false;

                    int32_t LoBound = (i < static_cast<int32_t>(SigType.ArrayLoBounds.size()))
                        ? SigType.ArrayLoBounds[i] : 0;
                    int32_t Size = (i < static_cast<int32_t>(SigType.ArraySizes.size()))
                        ? SigType.ArraySizes[i] : 0;

                    if (LoBound != 0)
                    {
                        Result += FormatStr("%d...", LoBound);
                    }
                    if (Size != 0)
                    {
                        Result += FormatStr("%d", Size);
                    }
                }
                Result += ")";
            }

            return Result;
        }

        case ELEMENT_TYPE_GENERICINST:
        {
            int32_t RowIndex = SigType.TypeDefOrRefIndex & 0x00FFFFFF;

            FString BaseName = FormatStr("#%d", RowIndex);
            FString Result = BaseName + "<";
            for (int32_t i = 0; i < SigType.GenericArgCount; ++i)
            {
                if (i > 0) Result += ", ";
                if (i < static_cast<int32_t>(SigType.GenericArgs.size()))
                {
                    Result += SignatureTypeToString(SigType.GenericArgs[i]);
                }
                else
                {
                    Result += "?";
                }
            }
            Result += ">";
            return Result;
        }

        case ELEMENT_TYPE_TYPEDBYREF:
            return "typedref";

        case ELEMENT_TYPE_I:
            return "native int";

        case ELEMENT_TYPE_U:
            return "native uint";

        case ELEMENT_TYPE_FNPTR:
            return "methodptr";

        case ELEMENT_TYPE_OBJECT:
            return "object";

        case ELEMENT_TYPE_SZARRAY:
        {
            FString Inner = SigType.ElementTypePtr ? SignatureTypeToString(*SigType.ElementTypePtr) : "?";
            return Inner + "[]";
        }

        case ELEMENT_TYPE_CMOD_REQD:
        {
            int32_t RowIndex = SigType.ModifierTokenIndex & 0x00FFFFFF;
            FString Modified = SigType.ModifiedType ? SignatureTypeToString(*SigType.ModifiedType) : "?";
            return FormatStr("modreq([#%d] %s)", RowIndex, Modified.c_str());
        }

        case ELEMENT_TYPE_CMOD_OPT:
        {
            int32_t RowIndex = SigType.ModifierTokenIndex & 0x00FFFFFF;
            FString Modified = SigType.ModifiedType ? SignatureTypeToString(*SigType.ModifiedType) : "?";
            return FormatStr("modopt([#%d] %s)", RowIndex, Modified.c_str());
        }

        case ELEMENT_TYPE_INTERNAL:
            return "internal";

        case ELEMENT_TYPE_PINNED:
        {
            FString Inner = SigType.ElementTypePtr ? SignatureTypeToString(*SigType.ElementTypePtr) : "?";
            return FormatStr("pinned(%s)", Inner.c_str());
        }

        case ELEMENT_TYPE_SENTINEL:
            return "...";

        default:
            return FormatStr("unknown(0x%02X)", SigType.ElementType);
        }
    }

} // namespace ir2cpp
