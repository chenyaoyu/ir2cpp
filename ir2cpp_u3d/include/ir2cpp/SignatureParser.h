#pragma once

#include "IrPlatform.h"
#include "IrTypes.h"
#include "IrStackType.h"
#include "IrOpcodes.h"

namespace ir2cpp
{

    // ===== ECMA-335 元素类型常量（II.23.1.16） =====

    /** 元素类型：结束标记 */
    constexpr uint8_t ELEMENT_TYPE_END         = 0x00;
    /** 元素类型：void */
    constexpr uint8_t ELEMENT_TYPE_VOID        = 0x01;
    /** 元素类型：bool */
    constexpr uint8_t ELEMENT_TYPE_BOOLEAN     = 0x02;
    /** 元素类型：char（UTF-16字符） */
    constexpr uint8_t ELEMENT_TYPE_CHAR        = 0x03;
    /** 元素类型：int8（有符号字节） */
    constexpr uint8_t ELEMENT_TYPE_I1          = 0x04;
    /** 元素类型：uint8（无符号字节） */
    constexpr uint8_t ELEMENT_TYPE_U1          = 0x05;
    /** 元素类型：int16 */
    constexpr uint8_t ELEMENT_TYPE_I2          = 0x06;
    /** 元素类型：uint16 */
    constexpr uint8_t ELEMENT_TYPE_U2          = 0x07;
    /** 元素类型：int32 */
    constexpr uint8_t ELEMENT_TYPE_I4          = 0x08;
    /** 元素类型：uint32 */
    constexpr uint8_t ELEMENT_TYPE_U4          = 0x09;
    /** 元素类型：int64 */
    constexpr uint8_t ELEMENT_TYPE_I8          = 0x0A;
    /** 元素类型：uint64 */
    constexpr uint8_t ELEMENT_TYPE_U8          = 0x0B;
    /** 元素类型：float32 */
    constexpr uint8_t ELEMENT_TYPE_R4          = 0x0C;
    /** 元素类型：float64 */
    constexpr uint8_t ELEMENT_TYPE_R8          = 0x0D;
    /** 元素类型：System.String */
    constexpr uint8_t ELEMENT_TYPE_STRING      = 0x0E;
    /** 元素类型：非托管指针，后跟Type */
    constexpr uint8_t ELEMENT_TYPE_PTR         = 0x0F;
    /** 元素类型：托管引用，后跟Type */
    constexpr uint8_t ELEMENT_TYPE_BYREF       = 0x10;
    /** 元素类型：值类型，后跟TypeDefOrRefOrSpecEncoded */
    constexpr uint8_t ELEMENT_TYPE_VALUETYPE   = 0x11;
    /** 元素类型：类类型，后跟TypeDefOrRefOrSpecEncoded */
    constexpr uint8_t ELEMENT_TYPE_CLASS       = 0x12;
    /** 元素类型：类级别泛型类型参数，后跟编号 */
    constexpr uint8_t ELEMENT_TYPE_VAR         = 0x13;
    /** 元素类型：多维数组，后跟Type+Rank+Sizes+LoBounds */
    constexpr uint8_t ELEMENT_TYPE_ARRAY       = 0x14;
    /** 元素类型：泛型实例化，后跟CLASS|VALUETYPE+Token+GenArgCount+Args */
    constexpr uint8_t ELEMENT_TYPE_GENERICINST = 0x15;
    /** 元素类型：类型化引用 */
    constexpr uint8_t ELEMENT_TYPE_TYPEDBYREF  = 0x16;
    /** 元素类型：原生有符号整数 */
    constexpr uint8_t ELEMENT_TYPE_I           = 0x18;
    /** 元素类型：原生无符号整数 */
    constexpr uint8_t ELEMENT_TYPE_U           = 0x19;
    /** 元素类型：函数指针，后跟MethodSig */
    constexpr uint8_t ELEMENT_TYPE_FNPTR       = 0x1B;
    /** 元素类型：System.Object */
    constexpr uint8_t ELEMENT_TYPE_OBJECT      = 0x1C;
    /** 元素类型：一维零基数组，后跟Type */
    constexpr uint8_t ELEMENT_TYPE_SZARRAY     = 0x1D;
    /** 元素类型：方法级别泛型类型参数，后跟编号 */
    constexpr uint8_t ELEMENT_TYPE_MVAR        = 0x1E;
    /** 元素类型：必需修饰符，后跟TypeDefOrRefOrSpecEncoded */
    constexpr uint8_t ELEMENT_TYPE_CMOD_REQD   = 0x1F;
    /** 元素类型：可选修饰符，后跟TypeDefOrRefOrSpecEncoded */
    constexpr uint8_t ELEMENT_TYPE_CMOD_OPT    = 0x20;
    /** 元素类型：运行时内部类型 */
    constexpr uint8_t ELEMENT_TYPE_INTERNAL    = 0x21;
    /** 元素类型：修饰符标记，与后续元素类型OR运算 */
    constexpr uint8_t ELEMENT_TYPE_MODIFIER    = 0x40;
    /** 元素类型：vararg方法哨兵标记 */
    constexpr uint8_t ELEMENT_TYPE_SENTINEL    = 0x41;
    /** 元素类型：固定类型，后跟Type */
    constexpr uint8_t ELEMENT_TYPE_PINNED      = 0x45;

    // ===== 调用约定标志（II.23.2.1 / II.25.4） =====

    /** 调用约定：默认（非vararg） */
    constexpr uint8_t CALLING_CONVENTION_DEFAULT      = 0x00;
    /** 调用约定：C语言调用 */
    constexpr uint8_t CALLING_CONVENTION_C            = 0x01;
    /** 调用约定：显式this调用 */
    constexpr uint8_t CALLING_CONVENTION_EXPLICITTHIS = 0x40;
    /** 调用约定：vararg */
    constexpr uint8_t CALLING_CONVENTION_VARARG       = 0x05;
    /** 调用约定：泛型方法标志 */
    constexpr uint8_t CALLING_CONVENTION_GENERIC      = 0x10;
    /** 调用约定：has_this标志 */
    constexpr uint8_t CALLING_CONVENTION_HASTHIS      = 0x20;

    // ===== 签名头标记 =====

    /** 字段签名头标记 */
    constexpr uint8_t SIGNATURE_FIELD     = 0x06;
    /** 局部变量签名头标记 */
    constexpr uint8_t SIGNATURE_LOCAL_SIG = 0x07;
    /** 方法规范签名头标记（泛型实例化） */
    constexpr uint8_t SIGNATURE_METHOD_SPEC = 0x0A;

    // ===== TypeDefOrRefOrSpecEncoded 标签 =====

    /** 编码标签：TypeDef */
    constexpr int32_t TYPEDEFORREF_TYPEDEF   = 0;
    /** 编码标签：TypeRef */
    constexpr int32_t TYPEDEFORREF_TYPEREF   = 1;
    /** 编码标签：TypeSpec */
    constexpr int32_t TYPEDEFORREF_TYPESPEC  = 2;

    /**
     * 解析后的签名类型结构
     * 递归表示ECMA-335签名中的类型信息
     * 支持基本类型、值类型、类类型、泛型实例化、数组、指针、引用等
     */
    struct FSignatureType
    {
        /** 元素类型码（ELEMENT_TYPE_*） */
        uint8_t ElementType = ELEMENT_TYPE_END;

        /** VALUETYPE/CLASS：TypeDefOrRefOrSpecEncoded编码索引 */
        int32_t TypeDefOrRefIndex = INDEX_NONE;

        /** GENERICINST：泛型参数数量 */
        int32_t GenericArgCount = 0;

        /** GENERICINST：泛型参数类型列表 */
        TArray<FSignatureType> GenericArgs;

        /** VAR/MVAR：泛型参数编号 */
        int32_t GenericParamNumber = 0;

        /** ARRAY：各维度大小 */
        TArray<int32_t> ArraySizes;

        /** ARRAY：各维度下界 */
        TArray<int32_t> ArrayLoBounds;

        /** ARRAY：维度数（秩） */
        int32_t ArrayRank = 0;

        /** PTR/BYREF/SZARRAY/PINNED：元素类型 */
        TSharedPtr<FSignatureType> ElementTypePtr;

        /** FNPTR：函数签名 */
        TSharedPtr<FSignatureType> FunctionSig;

        /** CMOD_REQD/CMOD_OPT：修饰符的编码索引 */
        int32_t ModifierTokenIndex = INDEX_NONE;

        /** CMOD_REQD/CMOD_OPT：被修饰的类型 */
        TSharedPtr<FSignatureType> ModifiedType;

        /**
         * 判断是否为值类型
         * @return true 表示为值类型
         */
        bool IsValueType() const
        {
            return ElementType == ELEMENT_TYPE_VALUETYPE
                || ElementType == ELEMENT_TYPE_BOOLEAN
                || ElementType == ELEMENT_TYPE_CHAR
                || ElementType == ELEMENT_TYPE_I1
                || ElementType == ELEMENT_TYPE_U1
                || ElementType == ELEMENT_TYPE_I2
                || ElementType == ELEMENT_TYPE_U2
                || ElementType == ELEMENT_TYPE_I4
                || ElementType == ELEMENT_TYPE_U4
                || ElementType == ELEMENT_TYPE_I8
                || ElementType == ELEMENT_TYPE_U8
                || ElementType == ELEMENT_TYPE_R4
                || ElementType == ELEMENT_TYPE_R8
                || ElementType == ELEMENT_TYPE_TYPEDBYREF
                || ElementType == ELEMENT_TYPE_I
                || ElementType == ELEMENT_TYPE_U;
        }

        /**
         * 判断是否为引用类型
         * @return true 表示为引用类型
         */
        bool IsReferenceType() const
        {
            return ElementType == ELEMENT_TYPE_STRING
                || ElementType == ELEMENT_TYPE_CLASS
                || ElementType == ELEMENT_TYPE_OBJECT
                || ElementType == ELEMENT_TYPE_SZARRAY
                || ElementType == ELEMENT_TYPE_ARRAY;
        }

        /**
         * 判断是否为泛型实例化类型
         * @return true 表示为泛型实例化类型
         */
        bool IsGenericInstance() const
        {
            return ElementType == ELEMENT_TYPE_GENERICINST;
        }

        /**
         * 判断是否为泛型参数
         * @return true 表示为泛型参数
         */
        bool IsGenericParam() const
        {
            return ElementType == ELEMENT_TYPE_VAR
                || ElementType == ELEMENT_TYPE_MVAR;
        }

        /**
         * 判断是否为数组类型（包括一维零基数组和多维数组）
         * @return true 表示为数组类型
         */
        bool IsArray() const
        {
            return ElementType == ELEMENT_TYPE_SZARRAY
                || ElementType == ELEMENT_TYPE_ARRAY;
        }

        /**
         * 判断是否为指针类型
         * @return true 表示为指针类型
         */
        bool IsPointer() const
        {
            return ElementType == ELEMENT_TYPE_PTR;
        }

        /**
         * 判断是否为引用传递类型
         * @return true 表示为引用传递类型
         */
        bool IsByRef() const
        {
            return ElementType == ELEMENT_TYPE_BYREF;
        }
    };

    /**
     * 解析后的方法签名结构
     * 对应ECMA-335 II.23.2.1 MethodDefSig / MethodRefSig
     */
    struct FMethodSignature
    {
        /** 调用约定标志 */
        uint8_t CallingConvention = 0;

        /** 泛型参数数量（仅当调用约定包含GENERIC标志时有效） */
        int32_t GenericParamCount = 0;

        /** 参数数量 */
        int32_t ParamCount = 0;

        /** 返回类型 */
        FSignatureType ReturnType;

        /** 参数类型列表 */
        TArray<FSignatureType> ParamTypes;

        /**
         * 判断是否为实例方法（has_this标志）
         * @return true 表示为实例方法
         */
        bool HasThis() const
        {
            return (CallingConvention & CALLING_CONVENTION_HASTHIS) != 0;
        }

        /**
         * 判断是否为泛型方法
         * @return true 表示为泛型方法
         */
        bool IsGeneric() const
        {
            return (CallingConvention & CALLING_CONVENTION_GENERIC) != 0;
        }

        /**
         * 判断是否为vararg方法
         * @return true 表示为vararg方法
         */
        bool IsVarArg() const
        {
            return (CallingConvention & CALLING_CONVENTION_VARARG) != 0;
        }

        /**
         * 判断是否为显式this调用
         * @return true 表示为显式this调用
         */
        bool IsExplicitThis() const
        {
            return (CallingConvention & CALLING_CONVENTION_EXPLICITTHIS) != 0;
        }
    };

    /**
     * 解析后的字段签名结构
     * 对应ECMA-335 II.23.2.4 FieldSig
     */
    struct FFieldSignature
    {
        /** 字段类型 */
        FSignatureType FieldType;
    };

    /**
     * 解析后的局部变量签名结构
     * 对应ECMA-335 II.23.2.6 LocalVarSig
     */
    struct FLocalVarSignature
    {
        /** 局部变量类型列表 */
        TArray<FSignatureType> LocalTypes;
    };

    // ===== 解析深度限制 =====

    /** 签名解析最大递归深度，防止恶意blob导致栈溢出 */
    constexpr int32_t MAX_SIGNATURE_PARSE_DEPTH = 32;

    /**
     * 签名Blob解析器
     * 解析ECMA-335规范（II.23）中定义的各种签名Blob
     * 支持TypeSpec、MethodSpec、MethodDef/MemberRef、Field、LocalVarSig签名
     * 核心特性：递归解析嵌套类型（泛型实例化、指针、引用、数组等）
     * 安全特性：递归深度限制（MAX_SIGNATURE_PARSE_DEPTH），防止恶意blob栈溢出
     */
    class FSignatureParser
    {
    public:
        /** 构造函数 */
        FSignatureParser();

        /** 析构函数 */
        ~FSignatureParser();

        /**
         * 解析TypeSpec签名Blob
         * TypeSpec签名直接以Type开头，无调用约定前缀
         * @param Blob 签名Blob数据
         * @param OutType 输出解析后的类型
         * @return true 表示解析成功
         */
        bool ParseTypeSpec(const TArray<uint8_t>& Blob, FSignatureType& OutType);

        /**
         * 解析MethodSpec签名Blob（泛型方法实例化）
         * MethodSpec格式：[0x0A] [GenArgCount] [Type1...TypeN]
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的方法签名（ParamTypes为泛型实参）
         * @return true 表示解析成功
         */
        bool ParseMethodSpec(const TArray<uint8_t>& Blob, FMethodSignature& OutSig);

        /**
         * 解析MethodDef/MemberRef签名Blob
         * MethodSig格式：[CallingConv] [GenParamCount] [ParamCount] [RetType] [Param1...ParamN]
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的方法签名
         * @return true 表示解析成功
         */
        bool ParseMethodSignature(const TArray<uint8_t>& Blob, FMethodSignature& OutSig);

        /**
         * 解析Field签名Blob
         * FieldSig格式：[0x06=FIELD] [Type]
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的字段签名
         * @return true 表示解析成功
         */
        bool ParseFieldSignature(const TArray<uint8_t>& Blob, FFieldSignature& OutSig);

        /**
         * 解析LocalVarSig签名Blob
         * LocalVarSig格式：[0x07=LOCAL_SIG] [Count] [Type1...TypeN]
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的局部变量签名
         * @return true 表示解析成功
         */
        bool ParseLocalVarSig(const TArray<uint8_t>& Blob, FLocalVarSignature& OutSig);

        /**
         * 将解析后的签名类型转换为IR类型种类
         * @param SigType 签名类型
         * @return IR类型种类枚举值
         */
        EIrpTypeKind SignatureTypeToIrTypeKind(const FSignatureType& SigType) const;

        /**
         * 将解析后的签名类型转换为IR栈类型
         * @param SigType 签名类型
         * @return IR栈类型枚举值
         */
        EIrpStackType SignatureTypeToStackType(const FSignatureType& SigType) const;

        /**
         * 获取签名类型的人类可读字符串表示
         * @param SigType 签名类型
         * @return 类型描述字符串
         */
        FString SignatureTypeToString(const FSignatureType& SigType) const;

    private:
        /**
         * 从Blob中读取压缩无符号整数（ECMA-335 II.23.2）
         * 1字节：0xxxxxxx（0-127）
         * 2字节：10xxxxxx xxxxxxxx（0-16383）
         * 4字节：11xxxxxx xxxxxxxx xxxxxxxx xxxxxxxx（0-536870911）
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 解码后的无符号整数值
         */
        int32_t ReadCompressedUInt(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 从Blob中读取压缩有符号整数（ECMA-335 II.23.2）
         * 编码方式与无符号相同，但最后N位为符号位
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 解码后的有符号整数值
         */
        int32_t ReadCompressedInt(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 从Blob中递归解析类型（ECMA-335 II.23.2.14 Type）
         * 支持所有元素类型的递归解析，包括嵌套的泛型、数组、指针等
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @param OutType 输出解析后的类型
         * @param Depth 当前递归深度（初始调用传0）
         * @return true 表示解析成功
         */
        bool ParseType(const TArray<uint8_t>& Blob, int32_t& Offset, FSignatureType& OutType, int32_t Depth);

        /**
         * 解析TypeDefOrRefOrSpecEncoded编码标记（ECMA-335 II.23.2.8）
         * 压缩无符号整数的低2位为标签（0=TypeDef, 1=TypeRef, 2=TypeSpec）
         * 其余位为行索引（1-based）
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 编码后的索引值（高字节为标签，低字节为行索引）
         */
        int32_t ParseTypeDefOrRefEncoded(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 从Blob中读取单字节
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 读取的字节值
         */
        uint8_t ReadByte(const TArray<uint8_t>& Blob, int32_t& Offset) const;
    };

} // namespace ir2cpp
