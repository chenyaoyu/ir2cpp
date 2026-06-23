#pragma once

#include "CoreMinimal.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "DllFormat.h"

/**
 * 序列化异常处理表项，用于 DLL 二进制格式中的异常处理器存储 
 */
struct FIrpSerializedExHandler
{
    int32_t TryStart;       // try 块起始偏移 
    int32_t TryEnd;         // try 块结束偏移 
    int32_t HandlerStart;   // handler 起始偏移 
    int32_t HandlerEnd;     // handler 结束偏移 
    int32_t FilterStart;    // filter 起始偏移（-1 表示无 filter） 
    int32_t CatchTypeIndex; // catch 类型索引（-1 表示 catch all） 
    uint8_t HandlerKind;    // 处理器类型（0=catch, 1=filter, 2=finally, 3=fault） 
};

/**
 * 运行时类型种类枚举（参考 Il2CppType.type） 
 */
enum class EIrTypeKind : uint8_t
{
    Void = 0,        // 无返回值 
    I4 = 1,          // 32位整数 
    I8 = 2,          // 64位整数 
    R4 = 3,          // 32位浮点 
    R8 = 4,          // 64位浮点 
    Ptr = 5,         // 原生指针 
    Ref = 6,         // 托管引用 
    ValueType = 7,   // 值类型 
    Class = 8,       // 引用类型 
    Array = 9,       // 多维数组 
    GenericInst = 10,// 泛型实例化 
    ByRef = 11,      // 按引用传递 
    FnPtr = 12,      // 函数指针 
    GenericVar = 13, // 泛型类型参数 
    GenericMVar = 14,// 泛型方法参数 
    SzArray = 15,    // 一维零基数组 
};

/**
 * 运行时类型信息（参考 Il2CppType） 
 */
struct FIrTypeInfo
{
    EIrTypeKind TypeKind;     // 类型枚举 
    union {
        int32_t TypeDefIndex;      // Class/ValueType: 引用 IrTypeDef 
        int32_t ElementTypeIndex;  // Array/Ptr/SzArray: 元素类型索引 
        int32_t GenericInstIndex;  // GenericInst: 泛型实例化信息索引 
        int32_t GenericVarIndex;   // GenericVar/GenericMVar: 泛型参数索引 
        int32_t FnPtrSigIndex;     // FnPtr: 函数签名索引 
    } Data;
    uint16_t Attrs;            // 属性标志 
    bool bIsByRef;             // 是否引用传递 
    bool bIsValueType;         // 是否值类型 
};

// 前向声明
class UIrObject;
class FIrTypeDef;
class FIrMethodDef;
class FIrVTable;
struct FIrAttributeDef;
struct FIrEventDef;
struct FIrPropertyDef;
struct FIrConstructorDef;
struct FIrParameterDef;

/**
 * 热更新对象基类（参考 Il2CppObject）
 * 所有热更新对象在运行时都以此结构作为头部 
 */
class UIrObject : public UObject
{
    GENERATED_BODY()
public:
    int32_t TypeId;              // 类型ID（对应 Il2CppObject.klass） 
    FIrVTable* VTable;           // 虚表指针（对应 Il2CppObject.vtable） 
    UObject* UeObject;           // 关联的UObject（可为null） 
    uint8* FieldsData;           // 实例字段数据起始指针 
};

/**
 * 虚函数表槽位（参考 Il2CppClass.vtable[] 中的 VirtualInvokeData） 
 */
struct FIrVTableSlot
{
    FIrMethodDef* Method;        // 方法定义指针 
    union {
        uint8* IrCode;           // 热更新方法的IR代码指针 
        void* FnPtr;             // AOT方法的函数指针 
    } Impl;
    bool bIsHotUpdate;           // 是否热更新方法 
};

/**
 * 虚函数表（参考 Il2CppClass.vtable[]）
 * 采用数组索引 O(1) 分发，替代 il2cpp 的 switch-case O(n) 分发 
 */
class FIrVTable
{
public:
    /** 虚表槽位数组 */
    TArray<FIrVTableSlot> Slots;
    /** 方法名到槽位索引映射（参考 il2cpp 的 EntryMap） */
    TMap<FString, int32> EntryMap;

    /** 根据方法名查找槽位索引，O(1) 复杂度 */
    int32 FindSlot(const FString& MethodName) const;
    /** 根据槽位索引获取方法定义 */
    FIrMethodDef* GetMethod(int32 SlotIndex) const;
    /** 根据槽位索引获取 IR 代码指针（热更新方法） */
    uint8* GetIrCode(int32 SlotIndex) const;
    /** 根据槽位索引获取函数指针（AOT方法） */
    void* GetFnPtr(int32 SlotIndex) const;
    /** 判断槽位是否为热更新方法 */
    bool IsHotUpdateSlot(int32 SlotIndex) const;
};

/**
 * 运行时方法定义（参考 MethodInfo） 
 */
class FIrMethodDef
{
public:
    /** 方法唯一名（对应 MethodInfo.name） */
    FString Name;
    /** 声明类型指针 */
    FIrTypeDef* DeclaringType;
    /** 方法签名引用 */
    int32_t SignatureIndex;
    /** 寄存器IR字节码指针（对应 MethodInfo.methodPointer） */
    uint8* IrCode;
    /** IR代码大小 */
    uint32_t IrCodeSize;
    /** 局部变量数 */
    uint16_t LocalCount;
    /** 参数数量（对应 MethodInfo.parameters_count） */
    uint16_t ParamCount;
    /** 虚拟寄存器数 */
    uint16_t RegCount;
    /** 虚表槽位（对应 MethodInfo.slot） */
    int16_t Slot;
    /** 方法标志（对应 MethodInfo.flags） */
    uint16_t Flags;
    /** 异常处理表 */
    TArray<FIrpSerializedExHandler> ExHandlers;
    /** 返回值类型 */
    EIrTypeKind ReturnType;
    /** 参数类型数组 */
    TArray<EIrTypeKind> ParamTypes;
    /** 局部变量类型数组 */
    TArray<EIrTypeKind> LocalTypes;
    /** 是否静态方法 */
    bool bIsStatic;
    /** 是否虚方法 */
    bool bIsVirtual;
    /** 是否热更新方法（有IR代码） */
    bool bIsHotUpdate;
    /** DHE 执行模式（差分混合执行时决定方法走 AOT 还是解释器） */
    EIrMethodExecMode ExecMode;
    /** 方法签名哈希（用于 DHE 运行时快速匹配 AOT/解释器方法） */
    uint64_t MethodSignatureHash;
    /** 方法参数定义列表（包含参数名、修饰符等详细信息） */
    TArray<FIrParameterDef> ParameterDefs;
    /** 方法上的特性定义数组 */
    TArray<FIrAttributeDef*> MethodAttributes;
};

/**
 * 运行时字段定义（参考 FieldInfo） 
 */
class FIrFieldDef
{
public:
    /** 字段唯一名 */
    FString Name;
    /** 声明类型 */
    FIrTypeDef* DeclaringType;
    /** 字段类型索引 */
    int32_t FieldTypeIndex;
    /** 字段类型种类（修复 P0-2：FieldTypeIndex 是类型表索引而非 EIrTypeKind，
     *  新增 FieldKind 字段直接存储字段的类型种类，避免错误的强转） */
    EIrTypeKind FieldKind;
    /** 字段偏移（字节） */
    int32_t Offset;
    /** 字段标志（UPROPERTY标记等） */
    uint32_t Flags;
    /** 是否静态字段 */
    bool bIsStatic;
    /** 是否引用类型（用于GC扫描） */
    bool bIsReference;
    /** 字段上的特性定义数组 */
    TArray<FIrAttributeDef*> FieldAttributes;
};

/**
 * 运行时类型定义（参考 Il2CppClass）
 * 采用懒加载设计，仅在首次访问时初始化
 */
class FIrTypeDef
{
public:
    /** 析构函数：释放拥有的字段、方法、事件、属性、构造函数、特性定义指针
     *  Phase 7 架构师审查 P0 修复：原实现无析构函数，TArray 只销毁容器不释放元素指针
     *  导致 FIrFieldDef/FIrMethodDef 等定义在类型注销时内存泄漏
     *  注意：Parent 和 Interfaces 中的 FIrTypeDef* 指针不在此释放，由 TypeRegistry 统一管理 */
    ~FIrTypeDef();

    /** 类型唯一名（对应 Il2CppClass.name） */
    FString Name;
    /** 父类型（对应 Il2CppClass.parent） */
    FIrTypeDef* Parent;
    /** 实例大小（对应 Il2CppClass.instance_size） */
    uint32_t Size;
    /** 字段定义数组（对应 Il2CppClass.fields[]） */
    TArray<FIrFieldDef*> Fields;
    /** 方法定义数组（对应 Il2CppClass.methods[]） */
    TArray<FIrMethodDef*> Methods;
    /** 接口列表 */
    TArray<FIrTypeDef*> Interfaces;
    /** 虚函数表（对应 Il2CppClass.vtable[]） */
    FIrVTable VTable;
    /** 类型标志（UCLASS等） */
    uint32_t Flags;
    /** GC描述符（对应 Il2CppClass.gc_desc），标记哪些字段是引用类型 */
    void* GCDesc;
    /** 静态字段存储 */
    uint8* StaticFields;
    /** 类型ID（全局唯一） */
    int32_t TypeId;
    /** 对齐要求 */
    int32_t Alignment;
    /** 是否值类型 */
    bool bIsValueType;
    /** 是否抽象类 */
    bool bIsAbstract;
    /** 是否接口 */
    bool bIsInterface;
    /** 是否密封类 */
    bool bIsSealed;
    /** 是否枚举 */
    bool bIsEnum;
    /** 是否委托 */
    bool bIsDelegate;
    /** 是否已初始化（懒加载标志） */
    bool bIsInitialized;
    /** 关联的UClass（可为null） */
    UClass* UeClass;
    /** 事件定义数组（对应类型的所有event） */
    TArray<FIrEventDef*> Events;
    /** 属性定义数组（对应类型的所有property） */
    TArray<FIrPropertyDef*> Properties;
    /** 构造函数定义数组（对应类型的所有constructor） */
    TArray<FIrConstructorDef*> Constructors;
    /** 类型上的特性定义数组 */
    TArray<FIrAttributeDef*> TypeAttributes;

    /** 初始化类型（懒加载，对应 Il2CppClass::Init） */
    void Initialize();
    /** 查找方法（按名称和签名） */
    FIrMethodDef* FindMethod(const FString& MethodName) const;
    /** 查找字段（按名称） */
    FIrFieldDef* FindField(const FString& FieldName) const;
    /** 查找事件（按名称） */
    FIrEventDef* FindEvent(const FString& EventName) const;
    /** 查找属性（按名称） */
    FIrPropertyDef* FindProperty(const FString& PropertyName) const;
    /** 查找构造函数（按参数数量） */
    FIrConstructorDef* FindConstructor(int32_t ParamCount) const;
    /** 判断是否为指定类型的子类 */
    bool IsSubclassOf(const FIrTypeDef* Other) const;
    /** 分配实例（对应 il2cpp_codegen_object_new） */
    UIrObject* AllocateInstance();
    /** 获取GC引用字段列表（用于 AddReferencedObjects） */
    void GetGCReferenceFields(TArray<FIrFieldDef*>& OutRefFields) const;
};

/**
 * 泛型实例化信息 
 */
struct FIrGenericInst
{
    /** 泛型类型定义索引 */
    int32_t GenericTypeDefIndex;
    /** 泛型参数数量 */
    int32_t Arity;
    /** 泛型参数类型索引数组 */
    TArray<int32_t> ArgTypeIndices;
};

/**
 * 运行时元数据上下文，持有所有已加载的元数据 
 */
class FIrMetadataContext
{
public:
    /** 所有已加载的类型定义（按TypeId索引） */
    TArray<FIrTypeDef*> TypeDefs;
    /** 所有已加载的方法定义（按MethodId索引） */
    TArray<FIrMethodDef*> MethodDefs;
    /** 所有已加载的字段定义（按FieldId索引） */
    TArray<FIrFieldDef*> FieldDefs;
    /** 类型名到TypeId映射 */
    TMap<FString, int32> TypeNameToId;
    /** 方法名到MethodId映射 */
    TMap<FString, int32> MethodNameToId;
    /** 泛型实例化信息 */
    TArray<FIrGenericInst> GenericInsts;
    /** 字符串表 */
    TArray<FString> StringTable;

    /** 按类型名查找类型定义 */
    FIrTypeDef* FindTypeByName(const FString& TypeName) const;
    /** 按方法名查找方法定义 */
    FIrMethodDef* FindMethodByName(const FString& MethodName) const;
    /** 获取字符串（按索引） */
    FString GetString(int32_t StringRef) const;
};

/**
 * 参数定义（参考 System.Reflection.ParameterInfo）
 * 描述方法参数的元数据信息，包括名称、类型、修饰符等 
 */
struct FIrParameterDef
{
    /** 参数名 */
    FString Name;
    /** 参数类型种类 */
    EIrTypeKind ParameterType;
    /** 参数位置索引（从0开始） */
    int32_t Position;
    /** 参数类型索引（引用元数据上下文中的类型定义，<0表示基本类型） */
    int32_t ParameterTypeIndex;
    /** 参数标志（对应ECMA-335 ParamAttributes） */
    uint16_t Flags;
    /** 默认值（可选，仅当bHasDefaultValue为true时有效） */
    int64_t DefaultValue;
    /** 是否按引用传递（ref/out参数） */
    bool bIsByRef;
    /** 是否out参数（仅输出不输入） */
    bool bIsOut;
    /** 是否可选参数 */
    bool bIsOptional;
    /** 是否有默认值 */
    bool bHasDefaultValue;
};

/**
 * 特性目标类型枚举
 * 描述特性所修饰的目标元素类型 
 */
enum class EIrAttributeTarget : uint8_t
{
    None      = 0,  // 未指定 
    Type      = 1,  // 类型 
    Method    = 2,  // 方法 
    Field     = 3,  // 字段 
    Property  = 4,  // 属性 
    Event     = 5,  // 事件 
    Parameter = 6,  // 参数 
    Constructor = 7, // 构造函数 
    Assembly  = 8,  // 程序集 
};

/**
 * 特性定义（参考 System.Attribute）
 * 描述特性的元数据信息，包括特性类型、目标、属性值等 
 */
struct FIrAttributeDef
{
    /** 特性类型名（全名） */
    FString AttributeTypeName;
    /** 特性类型定义指针（可为null，表示特性类型未加载） */
    FIrTypeDef* AttributeType;
    /** 目标类型（特性所修饰的元素类型） */
    EIrAttributeTarget TargetType;
    /** 目标类型定义指针（被修饰的类型，仅当TargetType==Type时有效） */
    FIrTypeDef* TargetTypeDef;
    /** 目标方法定义指针（被修饰的方法，仅当TargetType==Method/Constructor时有效） */
    FIrMethodDef* TargetMethodDef;
    /** 目标字段定义指针（被修饰的字段，仅当TargetType==Field时有效） */
    FIrFieldDef* TargetFieldDef;
    /** 目标属性名（仅当TargetType==Property时有效） */
    FString TargetPropertyName;
    /** 目标事件名（仅当TargetType==Event时有效） */
    FString TargetEventName;
    /** 特性属性名到属性值字符串的映射（用于GetPropertyValue查询） */
    TMap<FString, FString> PropertyValues;
    /** 特性字段名到字段值字符串的映射（用于GetFieldValues查询） */
    TMap<FString, FString> FieldValues;
    /** 特性ID（全局唯一） */
    int32_t AttributeId;
    /** 特性标志（对应ECMA-335 CustomAttributeFlags） */
    uint16_t Flags;
};

/**
 * 事件定义（参考 System.Reflection.EventInfo）
 * 描述事件的元数据信息，包括事件处理器类型、订阅/取消订阅方法等 
 */
struct FIrEventDef
{
    /** 事件名 */
    FString Name;
    /** 声明类型指针 */
    FIrTypeDef* DeclaringType;
    /** 事件处理器类型（委托类型）定义指针 */
    FIrTypeDef* EventHandlerType;
    /** 订阅方法定义指针（add_OnXxx） */
    FIrMethodDef* AddMethod;
    /** 取消订阅方法定义指针（remove_OnXxx） */
    FIrMethodDef* RemoveMethod;
    /** 触发方法定义指针（raise_OnXxx，可为null） */
    FIrMethodDef* RaiseMethod;
    /** 事件标志（对应ECMA-335 EventAttributes） */
    uint16_t Flags;
    /** 是否多播事件 */
    bool bIsMulticast;
    /** 事件ID（全局唯一） */
    int32_t EventId;
};

/**
 * 属性定义（参考 System.Reflection.PropertyInfo）
 * 描述属性的元数据信息，包括getter/setter方法、属性类型等 
 */
struct FIrPropertyDef
{
    /** 属性名 */
    FString Name;
    /** 声明类型指针 */
    FIrTypeDef* DeclaringType;
    /** 属性类型种类 */
    EIrTypeKind PropertyType;
    /** 属性类型索引（引用元数据上下文中的类型定义，<0表示基本类型） */
    int32_t PropertyTypeIndex;
    /** getter方法定义指针（可为null表示只写属性） */
    FIrMethodDef* GetMethod;
    /** setter方法定义指针（可为null表示只读属性） */
    FIrMethodDef* SetMethod;
    /** 索引参数定义列表（用于索引属性，如this[int]） */
    TArray<FIrParameterDef> IndexParameters;
    /** 属性标志（对应ECMA-335 PropertyAttributes） */
    uint16_t Flags;
    /** 是否可读 */
    bool bCanRead;
    /** 是否可写 */
    bool bCanWrite;
    /** 属性ID（全局唯一） */
    int32_t PropertyId;
};

/**
 * 构造函数定义（参考 System.Reflection.ConstructorInfo）
 * 描述构造函数的元数据信息，包括参数列表、IR代码等 
 */
struct FIrConstructorDef
{
    /** 声明类型指针 */
    FIrTypeDef* DeclaringType;
    /** 构造函数对应的方法定义指针（.ctor方法） */
    FIrMethodDef* MethodDef;
    /** 参数定义列表 */
    TArray<FIrParameterDef> Parameters;
    /** 构造函数标志（对应ECMA-335 MethodAttributes） */
    uint16_t Flags;
    /** 是否静态构造函数（.cctor） */
    bool bIsStatic;
    /** 构造函数ID（全局唯一） */
    int32_t ConstructorId;
};
