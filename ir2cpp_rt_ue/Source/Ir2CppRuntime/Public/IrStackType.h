#pragma once

#include "CoreMinimal.h"

/**
 * 栈类型枚举，统一 C++ 丰富类型到有限种类
 * 此文件为运行时端副本，与编译器端 ir2cpp/Public/IrStackType.h 保持同步
 */
enum class EIrpStackType : uint8_t
{
    I4        = 0,  // 32位整数（int8_t/int16_t/int32_t/uint8_t/uint16_t/uint32_t/bool/char）
    I8        = 1,  // 64位整数（int64_t/uint64_t）
    R4        = 2,  // 32位浮点（float）
    R8        = 3,  // 64位浮点（double）
    Ptr       = 4,  // 原生指针（void*/intptr_t/uintptr_t）
    Ref       = 5,  // 托管引用（指向数据的引用指针，如 int&、UObject&）
    Obj       = 6,  // 对象引用（堆分配的对象实例）
    ValueType = 7,  // 值类型（内联展开，携带具体类型信息，如FVector/FTransform）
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
    return Type == EIrpStackType::Ptr;
}

/**
 * 判断是否可从 From 隐式转换为 To
 * @param From 源栈类型
 * @param To 目标栈类型
 * @return true 表示可隐式转换
 */
inline bool CanImplicitConvert(EIrpStackType From, EIrpStackType To)
{
    if (From == To)
    {
        return true;
    }

    if ((From == EIrpStackType::I4 || From == EIrpStackType::I8)
        && (To == EIrpStackType::I4 || To == EIrpStackType::I8))
    {
        return true;
    }

    if ((From == EIrpStackType::R4 || From == EIrpStackType::R8)
        && (To == EIrpStackType::R4 || To == EIrpStackType::R8))
    {
        return true;
    }

    if ((From == EIrpStackType::I4 || From == EIrpStackType::I8)
        && (To == EIrpStackType::R4 || To == EIrpStackType::R8))
    {
        return true;
    }

    if ((From == EIrpStackType::Ptr && To == EIrpStackType::Ref)
        || (From == EIrpStackType::Ref && To == EIrpStackType::Ptr))
    {
        return true;
    }

    if ((From == EIrpStackType::Ptr && To == EIrpStackType::Obj)
        || (From == EIrpStackType::Obj && To == EIrpStackType::Ptr))
    {
        return true;
    }

    if (From == EIrpStackType::I4 && To == EIrpStackType::Ptr)
    {
        return true;
    }

    return false;
}
