#pragma once

#include "IrPlatform.h"
#include "IrStackType.h"

namespace ir2cpp_runtime
{

    // ===== ECMA-335 元素类型常量（运行时端轻量子集） =====

    /** 元素类型：结束标记 */
    constexpr uint8_t RT_ELEMENT_TYPE_END         = 0x00;
    /** 元素类型：void */
    constexpr uint8_t RT_ELEMENT_TYPE_VOID        = 0x01;
    /** 元素类型：bool */
    constexpr uint8_t RT_ELEMENT_TYPE_BOOLEAN     = 0x02;
    /** 元素类型：char */
    constexpr uint8_t RT_ELEMENT_TYPE_CHAR        = 0x03;
    /** 元素类型：int8 */
    constexpr uint8_t RT_ELEMENT_TYPE_I1          = 0x04;
    /** 元素类型：uint8 */
    constexpr uint8_t RT_ELEMENT_TYPE_U1          = 0x05;
    /** 元素类型：int16 */
    constexpr uint8_t RT_ELEMENT_TYPE_I2          = 0x06;
    /** 元素类型：uint16 */
    constexpr uint8_t RT_ELEMENT_TYPE_U2          = 0x07;
    /** 元素类型：int32 */
    constexpr uint8_t RT_ELEMENT_TYPE_I4          = 0x08;
    /** 元素类型：uint32 */
    constexpr uint8_t RT_ELEMENT_TYPE_U4          = 0x09;
    /** 元素类型：int64 */
    constexpr uint8_t RT_ELEMENT_TYPE_I8          = 0x0A;
    /** 元素类型：uint64 */
    constexpr uint8_t RT_ELEMENT_TYPE_U8          = 0x0B;
    /** 元素类型：float32 */
    constexpr uint8_t RT_ELEMENT_TYPE_R4          = 0x0C;
    /** 元素类型：float64 */
    constexpr uint8_t RT_ELEMENT_TYPE_R8          = 0x0D;
    /** 元素类型：System.String */
    constexpr uint8_t RT_ELEMENT_TYPE_STRING      = 0x0E;
    /** 元素类型：非托管指针 */
    constexpr uint8_t RT_ELEMENT_TYPE_PTR         = 0x0F;
    /** 元素类型：托管引用 */
    constexpr uint8_t RT_ELEMENT_TYPE_BYREF       = 0x10;
    /** 元素类型：值类型 */
    constexpr uint8_t RT_ELEMENT_TYPE_VALUETYPE   = 0x11;
    /** 元素类型：类类型 */
    constexpr uint8_t RT_ELEMENT_TYPE_CLASS       = 0x12;
    /** 元素类型：类级别泛型参数 */
    constexpr uint8_t RT_ELEMENT_TYPE_VAR         = 0x13;
    /** 元素类型：多维数组 */
    constexpr uint8_t RT_ELEMENT_TYPE_ARRAY       = 0x14;
    /** 元素类型：泛型实例化 */
    constexpr uint8_t RT_ELEMENT_TYPE_GENERICINST = 0x15;
    /** 元素类型：类型化引用 */
    constexpr uint8_t RT_ELEMENT_TYPE_TYPEDBYREF  = 0x16;
    /** 元素类型：原生有符号整数 */
    constexpr uint8_t RT_ELEMENT_TYPE_I           = 0x18;
    /** 元素类型：原生无符号整数 */
    constexpr uint8_t RT_ELEMENT_TYPE_U           = 0x19;
    /** 元素类型：函数指针 */
    constexpr uint8_t RT_ELEMENT_TYPE_FNPTR       = 0x1B;
    /** 元素类型：System.Object */
    constexpr uint8_t RT_ELEMENT_TYPE_OBJECT      = 0x1C;
    /** 元素类型：一维零基数组 */
    constexpr uint8_t RT_ELEMENT_TYPE_SZARRAY     = 0x1D;
    /** 元素类型：方法级别泛型参数 */
    constexpr uint8_t RT_ELEMENT_TYPE_MVAR        = 0x1E;
    /** 元素类型：必需修饰符 */
    constexpr uint8_t RT_ELEMENT_TYPE_CMOD_REQD   = 0x1F;
    /** 元素类型：可选修饰符 */
    constexpr uint8_t RT_ELEMENT_TYPE_CMOD_OPT    = 0x20;
    /** 元素类型：vararg哨兵标记 */
    constexpr uint8_t RT_ELEMENT_TYPE_SENTINEL    = 0x41;
    /** 元素类型：固定类型 */
    constexpr uint8_t RT_ELEMENT_TYPE_PINNED      = 0x45;

    // ===== 调用约定标志 =====

    /** 调用约定：泛型方法标志 */
    constexpr uint8_t RT_CALLING_CONVENTION_GENERIC   = 0x10;
    /** 调用约定：has_this标志 */
    constexpr uint8_t RT_CALLING_CONVENTION_HASTHIS   = 0x20;

    // ===== 签名头标记 =====

    /** 字段签名头标记 */
    constexpr uint8_t RT_SIGNATURE_FIELD       = 0x06;
    /** 局部变量签名头标记 */
    constexpr uint8_t RT_SIGNATURE_LOCAL_SIG   = 0x07;
    /** 方法规范签名头标记 */
    constexpr uint8_t RT_SIGNATURE_METHOD_SPEC = 0x0A;

    // ===== 解析深度限制 =====

    /** 运行时签名解析最大递归深度 */
    constexpr int32_t RT_MAX_SIGNATURE_PARSE_DEPTH = 16;

    /**
     * 运行时轻量签名类型结构
     * 只保留运行时类型检查和泛型实例化所需的最小信息
     * 不包含编译器端的完整递归结构，减少内存占用
     */
    struct FRtSignatureType
    {
        /** 元素类型码（RT_ELEMENT_TYPE_*） */
        uint8_t ElementType = RT_ELEMENT_TYPE_END;

        /** VALUETYPE/CLASS：编码索引（Tag << 24 | RowIndex） */
        int32_t TypeDefOrRefIndex = INDEX_NONE;

        /** GENERICINST：泛型参数数量 */
        int32_t GenericArgCount = 0;

        /** GENERICINST：泛型参数类型列表（轻量，最多支持8个泛型参数） */
        TArray<FRtSignatureType> GenericArgs;

        /** VAR/MVAR：泛型参数编号 */
        int32_t GenericParamNumber = 0;

        /** PTR/BYREF/SZARRAY：元素类型 */
        TSharedPtr<FRtSignatureType> InnerType;

        /** ARRAY：维度数（秩） */
        int32_t ArrayRank = 0;

        /**
         * 判断是否为值类型
         * @return true 表示为值类型
         */
        bool IsValueType() const
        {
            return ElementType == RT_ELEMENT_TYPE_VALUETYPE
                || ElementType == RT_ELEMENT_TYPE_BOOLEAN
                || ElementType == RT_ELEMENT_TYPE_CHAR
                || ElementType == RT_ELEMENT_TYPE_I1
                || ElementType == RT_ELEMENT_TYPE_U1
                || ElementType == RT_ELEMENT_TYPE_I2
                || ElementType == RT_ELEMENT_TYPE_U2
                || ElementType == RT_ELEMENT_TYPE_I4
                || ElementType == RT_ELEMENT_TYPE_U4
                || ElementType == RT_ELEMENT_TYPE_I8
                || ElementType == RT_ELEMENT_TYPE_U8
                || ElementType == RT_ELEMENT_TYPE_R4
                || ElementType == RT_ELEMENT_TYPE_R8
                || ElementType == RT_ELEMENT_TYPE_TYPEDBYREF
                || ElementType == RT_ELEMENT_TYPE_I
                || ElementType == RT_ELEMENT_TYPE_U;
        }

        /**
         * 判断是否为引用类型
         * @return true 表示为引用类型
         */
        bool IsReferenceType() const
        {
            return ElementType == RT_ELEMENT_TYPE_STRING
                || ElementType == RT_ELEMENT_TYPE_CLASS
                || ElementType == RT_ELEMENT_TYPE_OBJECT
                || ElementType == RT_ELEMENT_TYPE_SZARRAY
                || ElementType == RT_ELEMENT_TYPE_ARRAY;
        }

        /**
         * 转换为栈类型
         * @return 对应的栈类型枚举值
         */
        EIrpStackType ToStackType() const
        {
            switch (ElementType)
            {
            case RT_ELEMENT_TYPE_VOID:
                return EIrpStackType::I4;
            case RT_ELEMENT_TYPE_BOOLEAN:
            case RT_ELEMENT_TYPE_CHAR:
            case RT_ELEMENT_TYPE_I1:
            case RT_ELEMENT_TYPE_U1:
            case RT_ELEMENT_TYPE_I2:
            case RT_ELEMENT_TYPE_U2:
            case RT_ELEMENT_TYPE_I4:
            case RT_ELEMENT_TYPE_U4:
                return EIrpStackType::I4;
            case RT_ELEMENT_TYPE_I8:
            case RT_ELEMENT_TYPE_U8:
                return EIrpStackType::I8;
            case RT_ELEMENT_TYPE_R4:
                return EIrpStackType::R4;
            case RT_ELEMENT_TYPE_R8:
                return EIrpStackType::R8;
            case RT_ELEMENT_TYPE_I:
            case RT_ELEMENT_TYPE_U:
            case RT_ELEMENT_TYPE_PTR:
            case RT_ELEMENT_TYPE_FNPTR:
                return EIrpStackType::Ptr;
            case RT_ELEMENT_TYPE_BYREF:
                return EIrpStackType::Ref;
            case RT_ELEMENT_TYPE_STRING:
            case RT_ELEMENT_TYPE_OBJECT:
            case RT_ELEMENT_TYPE_CLASS:
            case RT_ELEMENT_TYPE_SZARRAY:
            case RT_ELEMENT_TYPE_ARRAY:
                return EIrpStackType::Obj;
            case RT_ELEMENT_TYPE_VALUETYPE:
            case RT_ELEMENT_TYPE_TYPEDBYREF:
                return EIrpStackType::ValueType;
            case RT_ELEMENT_TYPE_GENERICINST:
                /* 泛型实例化需要检查基类型是值类型还是引用类型 */
                /* 简化处理：默认为Obj，实际应查元数据 */
                return EIrpStackType::Obj;
            case RT_ELEMENT_TYPE_VAR:
            case RT_ELEMENT_TYPE_MVAR:
                return EIrpStackType::Obj;
            case RT_ELEMENT_TYPE_PINNED:
                if (InnerType)
                {
                    return InnerType->ToStackType();
                }
                return EIrpStackType::Ptr;
            default:
                return EIrpStackType::I4;
            }
        }
    };

    /**
     * 运行时轻量方法签名结构
     * 只包含方法调用分发所需的信息
     */
    struct FRtMethodSignature
    {
        /** 调用约定标志 */
        uint8_t CallingConvention = 0;

        /** 泛型参数数量 */
        int32_t GenericParamCount = 0;

        /** 参数数量 */
        int32_t ParamCount = 0;

        /** 返回类型 */
        FRtSignatureType ReturnType;

        /** 参数类型列表 */
        TArray<FRtSignatureType> ParamTypes;

        /**
         * 判断是否为实例方法
         * @return true 表示为实例方法
         */
        bool HasThis() const
        {
            return (CallingConvention & RT_CALLING_CONVENTION_HASTHIS) != 0;
        }

        /**
         * 判断是否为泛型方法
         * @return true 表示为泛型方法
         */
        bool IsGeneric() const
        {
            return (CallingConvention & RT_CALLING_CONVENTION_GENERIC) != 0;
        }
    };

    /**
     * 运行时轻量签名解析器
     * 编译器端FSignatureParser的轻量子集，用于运行时类型检查和泛型实例化
     * 特点：
     * - 不支持CMOD_REQD/CMOD_OPT/MODIFIER/INTERNAL等罕见类型
     * - 不解析多维数组的Sizes/LoBounds（运行时不需要）
     * - 递归深度限制更严格（16 vs 32）
     * - 使用运行时端命名空间和类型定义
     */
    class FRuntimeSignatureParser
    {
    public:
        /** 构造函数 */
        FRuntimeSignatureParser();

        /** 析构函数 */
        ~FRuntimeSignatureParser();

        /**
         * 解析方法签名Blob
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的方法签名
         * @return true 表示解析成功
         */
        bool ParseMethodSignature(const TArray<uint8_t>& Blob, FRtMethodSignature& OutSig);

        /**
         * 解析MethodSpec签名Blob（泛型方法实例化）
         * @param Blob 签名Blob数据
         * @param OutSig 输出解析后的方法签名
         * @return true 表示解析成功
         */
        bool ParseMethodSpec(const TArray<uint8_t>& Blob, FRtMethodSignature& OutSig);

        /**
         * 解析字段签名Blob
         * @param Blob 签名Blob数据
         * @param OutType 输出解析后的字段类型
         * @return true 表示解析成功
         */
        bool ParseFieldSignature(const TArray<uint8_t>& Blob, FRtSignatureType& OutType);

        /**
         * 解析TypeSpec签名Blob
         * @param Blob 签名Blob数据
         * @param OutType 输出解析后的类型
         * @return true 表示解析成功
         */
        bool ParseTypeSpec(const TArray<uint8_t>& Blob, FRtSignatureType& OutType);

    private:
        /**
         * 从Blob中读取压缩无符号整数
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 解码后的无符号整数值
         */
        int32_t ReadCompressedUInt(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 从Blob中读取单字节
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 读取的字节值
         */
        uint8_t ReadByte(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 解析TypeDefOrRefOrSpecEncoded编码标记
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @return 编码后的索引值
         */
        int32_t ParseTypeDefOrRefEncoded(const TArray<uint8_t>& Blob, int32_t& Offset) const;

        /**
         * 递归解析类型（轻量版）
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @param OutType 输出解析后的类型
         * @param Depth 当前递归深度
         * @return true 表示解析成功
         */
        bool ParseType(const TArray<uint8_t>& Blob, int32_t& Offset, FRtSignatureType& OutType, int32_t Depth);

        /**
         * 跳过类型（不解析内容，仅移动偏移）
         * 用于FNPTR等运行时不需要完整解析的类型
         * @param Blob 签名Blob数据
         * @param Offset 当前偏移（会被更新）
         * @param Depth 当前递归深度
         * @return true 表示跳过成功
         */
        bool SkipType(const TArray<uint8_t>& Blob, int32_t& Offset, int32_t Depth);
    };

} // namespace ir2cpp_runtime
