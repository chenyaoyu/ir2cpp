#pragma once

#include "CoreMinimal.h"

/**
 * IR 类型种类枚举（参考 Il2CppType.type） 
 */
enum class EIrpTypeKind : uint8_t
{
    Void        = 0,   // void 
    I4          = 1,   // 32位整数 
    I8          = 2,   // 64位整数 
    R4          = 3,   // 32位浮点 
    R8          = 4,   // 64位浮点 
    Ptr         = 5,   // 原生指针 
    Ref         = 6,   // 托管引用 
    ValueType   = 7,   // 值类型 
    Class       = 8,   // 类类型 
    Array       = 9,   // 数组类型 
    GenericInst = 10,  // 泛型实例化类型 
    ByRef       = 11,  // 引用传递 
    FnPtr       = 12,  // 函数指针 
    GenericVar  = 13,  // 泛型类型参数（类级别） 
    GenericMVar = 14,  // 泛型类型参数（方法级别） 
    SzArray     = 15,  // 一维零基数组 
};

/**
 * IR 类型信息（参考 Il2CppType） 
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
    uint16_t Attrs;             // 属性标志 
    bool bIsByRef;              // 是否引用传递 
    bool bIsValueType;          // 是否值类型 
};
