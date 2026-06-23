#pragma once

#include "IrPlatform.h"

namespace ir2cpp
{

    /**
     * IR 类型种类枚举（参考 Il2CppType.type / MonoType.type）
     * 对应C#类型系统中的各种类型分类
     */
    enum class EIrpTypeKind : uint8_t
    {
        Void        = 0,   // void（System.Void）
        I4          = 1,   // 32位整数（int/uint/short/ushort/byte/sbyte/bool/char）
        I8          = 2,   // 64位整数（long/ulong）
        R4          = 3,   // 32位浮点（float/Single）
        R8          = 4,   // 64位浮点（double/Double）
        Ptr         = 5,   // 原生指针（IntPtr/UIntPtr/void*）
        Ref         = 6,   // 托管引用（IL2CPP_TYPE_BYREF，C#的ref/out）
        ValueType   = 7,   // 值类型（struct，如Vector3/Quaternion）
        Class       = 8,   // 类类型（class，引用类型）
        Array       = 9,   // 多维数组类型（int[,]）
        GenericInst = 10,  // 泛型实例化类型（List<int>）
        ByRef       = 11,  // 引用传递（ref T/out T）
        FnPtr       = 12,  // 函数指针（delegate*）
        GenericVar  = 13,  // 泛型类型参数（类级别，如T）
        GenericMVar = 14,  // 泛型类型参数（方法级别，如TMethod）
        SzArray     = 15,  // 一维零基数组（int[]）
        MVar        = 16,  // 方法泛型参数
        Var         = 17,  // 类型泛型参数
        ModReq      = 18,  // 必需修饰符（CModReqD）
        ModOpt      = 19,  // 可选修饰符（CModOptD）
        Pinned      = 20,  // 固定类型（pinned）
    };

    /**
     * IR 类型信息（参考 Il2CppType / MonoType）
     * 描述C#类型系统中的类型信息
     */
    struct FIrpTypeInfo
    {
        EIrpTypeKind TypeKind;     // 类型枚举
        union {
            int32_t TypeDefIndex;      // Class/ValueType: 引用 IrTypeDef
            int32_t ElementTypeIndex;  // Array/Ptr/SzArray: 元素类型索引
            int32_t GenericInstIndex;  // GenericInst: 泛型实例化信息索引
            int32_t GenericVarIndex;   // GenericVar/GenericMVar: 泛型参数索引
            int32_t FnPtrSigIndex;     // FnPtr: 函数签名索引
        } Data;                     // 类型数据联合体
        uint16_t Attrs;             // 属性标志（对应MonoTypeEnum的属性位）
        bool bIsByRef;              // 是否引用传递
        bool bIsValueType;          // 是否值类型
    };

} // namespace ir2cpp
