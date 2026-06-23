#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"

/**
 * IR 类型定义，编译期类型元数据（参考 Il2CppClass） 
 */
struct FIrpTypeDefinition
{
    int32_t TypeIndex;                    // 类型索引 
    int32_t NameStringRef;                // 类型名字符串引用（索引到字符串表） 
    int32_t NamespaceStringRef;           // 命名空间字符串引用 
    int32_t ParentTypeIndex;              // 父类型索引（-1 表示无父类） 
    int32_t OuterTypeIndex;               // 外层类型索引（-1 表示无外层类型，用于嵌套类） 
    int32_t DeclaringMethodIndex;         // 声明方法索引（-1 表示非泛型参数） 
    TArray<int32_t> FieldIndices;         // 字段索引列表
    TArray<int32_t> FieldOffsets;         // 字段偏移量数组（与 FieldIndices 一一对应）
    TArray<int32_t> MethodIndices;        // 方法索引列表 
    TArray<int32_t> InterfaceIndices;     // 接口索引列表 
    TArray<int32_t> GenericArgIndices;    // 泛型参数索引列表 
    int32_t InstanceSize;                 // 实例大小（字节） 
    int32_t Alignment;                    // 对齐要求 
    uint32_t Flags;                       // 类型标志（UCLASS标记等） 
    int32_t VirtualMethodCount;           // 虚方法数量 
    bool bIsValueType;                    // 是否值类型 
    bool bIsAbstract;                     // 是否抽象类 
    bool bIsInterface;                    // 是否接口 
    bool bIsSealed;                       // 是否密封类 
    bool bIsEnum;                         // 是否枚举 
    bool bIsDelegate;                     // 是否委托 
};

/**
 * IR 方法定义，编译期方法元数据（参考 MethodInfo） 
 */
struct FIrpMethodDefinition
{
    int32_t MethodIndex;                  // 方法索引 
    int32_t NameStringRef;                // 方法名字符串引用 
    int32_t DeclaringTypeIndex;           // 声明类型索引 
    int32_t ReturnTypeIndex;              // 返回类型索引 
    TArray<int32_t> ParameterTypeIndices; // 参数类型索引列表 
    int32_t IrCodeOffset;                 // IR 代码偏移（-1 表示 AOT 方法，无 IR） 
    int32_t IrCodeSize;                   // IR 代码大小 
    int32_t LocalCount;                   // 局部变量数 
    int32_t ParamCount;                   // 参数数量 
    int32_t RegCount;                     // 虚拟寄存器数 
    int16_t Slot;                         // 虚表槽位（-1 表示非虚方法） 
    uint16_t Flags;                       // 方法标志 
    bool bIsStatic;                       // 是否静态方法 
    bool bIsVirtual;                      // 是否虚方法 
    bool bIsAbstract;                     // 是否抽象方法 
    bool bIsCtor;                         // 是否构造函数 
    TArray<FIrpExHandler> ExHandlers;     // 异常处理表 
};

/**
 * IR 字段定义，编译期字段元数据（参考 FieldInfo） 
 */
struct FIrpFieldDefinition
{
    int32_t FieldIndex;                   // 字段索引 
    int32_t NameStringRef;                // 字段名字符串引用 
    int32_t DeclaringTypeIndex;           // 声明类型索引 
    int32_t FieldTypeIndex;               // 字段类型索引 
    int32_t Offset;                       // 字段偏移（字节） 
    uint32_t Flags;                       // 字段标志（UPROPERTY标记等） 
    bool bIsStatic;                       // 是否静态字段 
    bool bIsLiteral;                      // 是否常量字段 
};
