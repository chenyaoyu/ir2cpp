#pragma once

#include "IrPlatform.h"

namespace ir2cpp_runtime
{

    /**
     * 栈类型枚举，统一 C# 丰富类型到有限种类
     * 对应IL2CPP的Il2CppType枚举和ECMA-335的评估栈类型
     * 枚举值必须与编译器端 IrStackType.h 完全一致
     */
    enum class EIrpStackType : uint8_t
    {
        I4        = 0,  // 32位整数（int8/int16/int32/uint8/uint16/uint32/bool/char/enum(int32)）
        I8        = 1,  // 64位整数（int64/uint64/enum(int64)）
        R4        = 2,  // 32位浮点（float/Single）
        R8        = 3,  // 64位浮点（double/Double）
        Ptr       = 4,  // 原生指针（void*/IntPtr/UIntPtr）
        Ref       = 5,  // 托管引用（C#的ref/out参数，指向数据的引用指针）
        Obj       = 6,  // 对象引用（C#引用类型，堆分配的对象实例，如string、class实例）
        ValueType = 7,  // 值类型（内联展开，携带具体类型信息，如Vector3/Quaternion/struct）
    };

    /**
     * 栈类型信息结构体，携带栈类型的附加元数据
     */
    struct FIrpStackTypeInfo
    {
        EIrpStackType Type;       // 栈类型
        uint8_t Size;             // 类型大小（字节数）
        bool bIsUnsigned;         // 是否无符号
        int32_t TypeDefIndex;     // ValueType 时的具体类型索引（-1 表示非 ValueType）
    };

    /**
     * 获取栈类型的大小（字节数）
     * @param Type 栈类型枚举值
     * @return 类型大小（字节数）
     */
    inline uint8_t GetStackTypeSize(EIrpStackType Type)
    {
        switch (Type)
        {
        case EIrpStackType::I4:        return 4;
        case EIrpStackType::I8:        return 8;
        case EIrpStackType::R4:        return 4;
        case EIrpStackType::R8:        return 8;
        case EIrpStackType::Ptr:       return sizeof(void*);
        case EIrpStackType::Ref:       return sizeof(void*);
        case EIrpStackType::Obj:       return sizeof(void*);
        case EIrpStackType::ValueType: return 0;  // 值类型大小需通过 TypeDefIndex 查询
        default:                        return 0;
        }
    }

    /**
     * 判断栈类型是否为无符号类型
     * @param Type 栈类型枚举值
     * @return true 表示为无符号类型
     */
    inline bool IsUnsignedStackType(EIrpStackType Type)
    {
        /* I4/I8 的无符号信息由 FIrpStackTypeInfo::bIsUnsigned 携带，
         * 此处仅根据栈类型做默认推断：Ptr 默认无符号
         */
        return Type == EIrpStackType::Ptr;
    }

    /**
     * C# 类型名到栈类型的映射
     * @param CsType C# 类型名字符串
     * @return 对应的栈类型枚举值
     */
    inline EIrpStackType CsTypeToStackType(const FString& CsType)
    {
        // 32位整数类型
        if (CsType == "sbyte" || CsType == "short" || CsType == "int"
            || CsType == "byte" || CsType == "ushort" || CsType == "uint"
            || CsType == "bool" || CsType == "char"
            || CsType == "System.SByte" || CsType == "System.Int16"
            || CsType == "System.Int32" || CsType == "System.Byte"
            || CsType == "System.UInt16" || CsType == "System.UInt32"
            || CsType == "System.Boolean" || CsType == "System.Char")
        {
            return EIrpStackType::I4;
        }
        // 64位整数类型
        if (CsType == "long" || CsType == "ulong"
            || CsType == "System.Int64" || CsType == "System.UInt64")
        {
            return EIrpStackType::I8;
        }
        // 32位浮点
        if (CsType == "float" || CsType == "System.Single")
        {
            return EIrpStackType::R4;
        }
        // 64位浮点
        if (CsType == "double" || CsType == "System.Double")
        {
            return EIrpStackType::R8;
        }
        // 原生指针
        if (CsType == "IntPtr" || CsType == "UIntPtr"
            || CsType == "System.IntPtr" || CsType == "System.UIntPtr"
            || CsType == "void*")
        {
            return EIrpStackType::Ptr;
        }
        // 字符串
        if (CsType == "string" || CsType == "System.String")
        {
            return EIrpStackType::Obj;
        }
        // 对象引用
        if (CsType == "object" || CsType == "System.Object")
        {
            return EIrpStackType::Obj;
        }
        // Unity值类型
        if (CsType == "Vector2" || CsType == "Vector3" || CsType == "Vector4"
            || CsType == "Quaternion" || CsType == "Matrix4x4"
            || CsType == "Color" || CsType == "Color32"
            || CsType == "Rect" || CsType == "Bounds"
            || CsType == "UnityEngine.Vector2" || CsType == "UnityEngine.Vector3"
            || CsType == "UnityEngine.Vector4" || CsType == "UnityEngine.Quaternion"
            || CsType == "UnityEngine.Matrix4x4" || CsType == "UnityEngine.Color"
            || CsType == "UnityEngine.Color32" || CsType == "UnityEngine.Rect"
            || CsType == "UnityEngine.Bounds")
        {
            return EIrpStackType::ValueType;
        }
        // 默认为对象引用
        return EIrpStackType::Obj;
    }

    /**
     * 判断 C# 类型名是否为无符号类型
     * @param CsType C# 类型名字符串
     * @return true 表示为无符号类型
     */
    inline bool IsCsUnsignedType(const FString& CsType)
    {
        return CsType == "byte" || CsType == "ushort"
            || CsType == "uint" || CsType == "ulong"
            || CsType == "System.Byte" || CsType == "System.UInt16"
            || CsType == "System.UInt32" || CsType == "System.UInt64"
            || CsType == "bool" || CsType == "System.Boolean"
            || CsType == "char" || CsType == "System.Char";
    }

    /**
     * 判断是否可从 From 隐式转换为 To
     * @param From 源栈类型
     * @param To 目标栈类型
     * @return true 表示可隐式转换
     */
    inline bool CanImplicitConvert(EIrpStackType From, EIrpStackType To)
    {
        // 相同类型可直接转换
        if (From == To)
        {
            return true;
        }

        // 整数类型之间可隐式转换（I4 <-> I8）
        if ((From == EIrpStackType::I4 || From == EIrpStackType::I8)
            && (To == EIrpStackType::I4 || To == EIrpStackType::I8))
        {
            return true;
        }

        // 浮点类型之间可隐式转换（R4 <-> R8）
        if ((From == EIrpStackType::R4 || From == EIrpStackType::R8)
            && (To == EIrpStackType::R4 || To == EIrpStackType::R8))
        {
            return true;
        }

        // 整数可隐式转换为浮点
        if ((From == EIrpStackType::I4 || From == EIrpStackType::I8)
            && (To == EIrpStackType::R4 || To == EIrpStackType::R8))
        {
            return true;
        }

        // Ptr 可与 Ref 互转
        if ((From == EIrpStackType::Ptr && To == EIrpStackType::Ref)
            || (From == EIrpStackType::Ref && To == EIrpStackType::Ptr))
        {
            return true;
        }

        // Ptr 可与 Obj 互转
        if ((From == EIrpStackType::Ptr && To == EIrpStackType::Obj)
            || (From == EIrpStackType::Obj && To == EIrpStackType::Ptr))
        {
            return true;
        }

        // I4 可隐式转换为 Ptr
        if (From == EIrpStackType::I4 && To == EIrpStackType::Ptr)
        {
            return true;
        }

        return false;
    }

} // namespace ir2cpp_runtime
