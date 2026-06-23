#pragma once

#include "CoreMinimal.h"

/**
 * 运行时值类型联合体
 * 用于 IR 解释器中存储操作数和计算结果
 * 参考 il2cpp 的 Il2CppVar
 */
union FIrRuntimeValue
{
    int32_t I4;         // 32位整数值
    int64_t I8;         // 64位整数值
    float R4;           // 32位浮点值
    double R8;          // 64位浮点值
    void* Ptr;          // 原生指针值
    void* Obj;          // 对象引用指针

    /** 默认构造，零初始化 */
    FIrRuntimeValue() : I4(0) {}

    /** 从 int32 构造 */
    explicit FIrRuntimeValue(int32_t InI4) : I4(InI4) {}

    /** 从 int64 构造 */
    explicit FIrRuntimeValue(int64_t InI8) : I8(InI8) {}

    /** 从 float 构造 */
    explicit FIrRuntimeValue(float InR4) : R4(InR4) {}

    /** 从 double 构造 */
    explicit FIrRuntimeValue(double InR8) : R8(InR8) {}

    /** 从指针构造 */
    explicit FIrRuntimeValue(void* InPtr) : Ptr(InPtr) {}
};

/**
 * 运行时栈帧
 * 保存方法调用的执行上下文，包括局部变量、参数和求值栈
 * 参考 il2cpp 的 Il2CppStackFrame
 */
struct FIrStackFrame
{
    /** 局部变量数组 */
    TArray<FIrRuntimeValue> Locals;
    /** 参数数组（含 this 指针） */
    TArray<FIrRuntimeValue> Params;
    /** 求值栈 */
    TArray<FIrRuntimeValue> EvalStack;
    /** 当前指令索引（PC） */
    int32_t PC;
    /** 方法定义索引 */
    int32_t MethodDefIndex;
    /** 返回值存储位置 */
    FIrRuntimeValue ReturnValue;

    /** 默认构造 */
    FIrStackFrame()
        : PC(0)
        , MethodDefIndex(INDEX_NONE)
    {
        ReturnValue.I4 = 0;
    }
};

/**
 * 运行时对象头
 * 每个 IR 运行时分配的对象都带有此头部
 * 参考 il2cpp 的 Il2CppObject
 */
struct FIrRuntimeObjectHeader
{
    /** 类型定义索引（指向类型注册表） */
    int32_t TypeDefIndex;
    /** 虚函数表指针 */
    void** VTablePtr;
    /** 监视锁（用于同步） */
    volatile int32_t MonitorLock;
    /** 引用计数（用于 GC） */
    int32_t RefCount;

    /** 默认构造 */
    FIrRuntimeObjectHeader()
        : TypeDefIndex(INDEX_NONE)
        , VTablePtr(nullptr)
        , MonitorLock(0)
        , RefCount(1)
    {}
};

/**
 * 运行时类型信息
 * 保存类型在运行时需要的元数据
 * 参考 il2cpp 的 Il2CppClass 运行时表示
 */
struct FIrRuntimeTypeInfo
{
    /** 类型定义索引 */
    int32_t TypeDefIndex;
    /** 类型名字符串 */
    FString TypeName;
    /** 命名空间字符串 */
    FString Namespace;
    /** 父类型索引 */
    int32_t ParentTypeIndex;
    /** 实例大小（字节） */
    int32_t InstanceSize;
    /** 对齐要求 */
    int32_t Alignment;
    /** 是否值类型 */
    bool bIsValueType;
    /** 是否抽象类 */
    bool bIsAbstract;
    /** 是否接口 */
    bool bIsInterface;
    /** 是否枚举 */
    bool bIsEnum;
    /** 是否委托 */
    bool bIsDelegate;
    /** 虚方法数量 */
    int32_t VirtualMethodCount;
    /** 虚函数表（方法定义索引数组，按槽位排列） */
    TArray<int32_t> VTable;
    /** 接口方法映射（接口类型索引→方法槽位数组） */
    TMap<int32_t, TArray<int32_t>> InterfaceMethodMap;
    /** 字段偏移量数组 */
    TArray<int32_t> FieldOffsets;
    /** 静态字段存储区 */
    TArray<FIrRuntimeValue> StaticFields;
    /** 是否已初始化（类构造器是否已执行） */
    bool bInitialized;

    /** 默认构造 */
    FIrRuntimeTypeInfo()
        : TypeDefIndex(INDEX_NONE)
        , ParentTypeIndex(INDEX_NONE)
        , InstanceSize(0)
        , Alignment(sizeof(void*))
        , bIsValueType(false)
        , bIsAbstract(false)
        , bIsInterface(false)
        , bIsEnum(false)
        , bIsDelegate(false)
        , VirtualMethodCount(0)
        , bInitialized(false)
    {}
};

/**
 * 运行时方法信息
 * 保存方法在运行时需要的元数据
 * 参考 il2cpp 的 MethodInfo 运行时表示
 */
struct FIrRuntimeMethodInfo
{
    /** 方法定义索引 */
    int32_t MethodDefIndex;
    /** 方法名字符串 */
    FString MethodName;
    /** 声明类型索引 */
    int32_t DeclaringTypeIndex;
    /** 返回类型栈类型 */
    uint8_t ReturnTypeKind;
    /** 参数数量 */
    int32_t ParamCount;
    /** 参数栈类型数组 */
    TArray<uint8_t> ParamTypeKinds;
    /** 是否静态方法 */
    bool bIsStatic;
    /** 是否虚方法 */
    bool bIsVirtual;
    /** 虚表槽位（-1 表示非虚方法） */
    int32_t Slot;
    /** IR 代码偏移（在 IR 代码段中的偏移） */
    int32_t IrCodeOffset;
    /** IR 代码大小 */
    int32_t IrCodeSize;
    /** 是否 AOT 方法（无 IR 代码，直接调用原生函数） */
    bool bIsAotMethod;
    /** AOT 函数指针（bIsAotMethod 为 true 时有效） */
    void* AotFunctionPtr;
    /** 是否热更新方法（由补丁加载器设置，DHE 引擎用于决策执行模式） */
    bool bIsHotUpdate;

    /** 默认构造 */
    FIrRuntimeMethodInfo()
        : MethodDefIndex(INDEX_NONE)
        , DeclaringTypeIndex(INDEX_NONE)
        , ReturnTypeKind(0)
        , ParamCount(0)
        , bIsStatic(false)
        , bIsVirtual(false)
        , Slot(INDEX_NONE)
        , IrCodeOffset(0)
        , IrCodeSize(0)
        , bIsAotMethod(false)
        , AotFunctionPtr(nullptr)
        , bIsHotUpdate(false)
    {}
};

/**
 * 运行时字段信息
 * 保存字段在运行时需要的元数据
 */
struct FIrRuntimeFieldInfo
{
    /** 字段定义索引 */
    int32_t FieldDefIndex;
    /** 字段名字符串 */
    FString FieldName;
    /** 声明类型索引 */
    int32_t DeclaringTypeIndex;
    /** 字段类型栈类型 */
    uint8_t FieldTypeKind;
    /** 字段偏移（字节） */
    int32_t Offset;
    /** 是否静态字段 */
    bool bIsStatic;
    /** 静态字段值索引（在类型注册表的 StaticFields 中的位置） */
    int32_t StaticFieldIndex;

    /** 默认构造 */
    FIrRuntimeFieldInfo()
        : FieldDefIndex(INDEX_NONE)
        , DeclaringTypeIndex(INDEX_NONE)
        , FieldTypeKind(0)
        , Offset(0)
        , bIsStatic(false)
        , StaticFieldIndex(INDEX_NONE)
    {}
};
