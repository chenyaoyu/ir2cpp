#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeHandle;
class FIrMethodHandle;
class FIrFieldHandle;
class FIrPropertyHandle;
class FIrInterpreter;

/**
 * 参数信息句柄（类似C#的System.Reflection.ParameterInfo）
 * 提供方法参数的名称、类型、修饰符等反射查询能力 
 */
class IR2CPPRUNTIME_API FIrParameterInfo
{
public:
    /** 构造函数 */
    FIrParameterInfo();
    /** 带参数定义的构造函数 */
    explicit FIrParameterInfo(const FIrParameterDef* InParamDef);
    /** 析构函数 */
    ~FIrParameterInfo();

    /** 获取参数名 */
    FString GetName() const;
    /** 获取参数类型种类 */
    EIrTypeKind GetParameterType() const;
    /** 获取参数位置索引（从0开始） */
    int32_t GetPosition() const;
    /** 是否引用传递（ref参数） */
    bool IsByRef() const;
    /** 是否out参数（仅输出不输入） */
    bool IsOut() const;
    /** 是否可选参数 */
    bool IsOptional() const;
    /** 是否有默认值 */
    bool HasDefaultValue() const;
    /** 获取默认值（仅当HasDefaultValue为true时有效） */
    int64_t GetDefaultValue() const;
    /** 获取底层参数定义指针 */
    const FIrParameterDef* GetParameterDef() const;

private:
    /** 底层参数定义指针（非拥有） */
    const FIrParameterDef* ParamDef;
};

/**
 * 特性句柄（类似C#的System.Attribute）
 * 提供运行时特性查询、属性值获取等反射能力 
 */
class IR2CPPRUNTIME_API FIrAttributeHandle
{
public:
    /** 构造函数 */
    FIrAttributeHandle();
    /** 带特性定义的构造函数 */
    explicit FIrAttributeHandle(FIrAttributeDef* InAttributeDef);
    /** 析构函数 */
    ~FIrAttributeHandle();

    /** 获取特性类型句柄 */
    FIrTypeHandle* GetAttributeType() const;
    /** 获取被修饰的目标类型句柄（仅当TargetType==Type时有效） */
    FIrTypeHandle* GetTargetType() const;
    /** 获取被修饰的目标方法句柄（仅当TargetType==Method/Constructor时有效） */
    FIrMethodHandle* GetTargetMethod() const;
    /** 获取被修饰的目标字段句柄（仅当TargetType==Field时有效） */
    FIrFieldHandle* GetTargetField() const;
    /** 获取被修饰的目标属性句柄（仅当TargetType==Property时有效） */
    FIrPropertyHandle* GetTargetProperty() const;
    /** 获取特性属性的值（按属性名查询） */
    FString GetPropertyValue(const FString& PropName) const;
    /** 获取特性所有字段值（字段名到值的映射） */
    TMap<FString, FString> GetFieldValues() const;
    /** 获取特性ID */
    int32_t GetAttributeId() const;
    /** 获取特性类型名 */
    FString GetAttributeTypeName() const;
    /** 获取目标类型（特性所修饰的元素类型） */
    EIrAttributeTarget GetTargetKind() const;
    /** 获取底层特性定义指针 */
    FIrAttributeDef* GetAttributeDef() const;

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层特性定义指针 */
    FIrAttributeDef* AttributeDef;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 缓存的特性类型句柄 */
    mutable FIrTypeHandle* CachedAttributeType;
    /** 缓存的目标类型句柄 */
    mutable FIrTypeHandle* CachedTargetType;
    /** 缓存的目标方法句柄 */
    mutable FIrMethodHandle* CachedTargetMethod;
    /** 缓存的目标字段句柄 */
    mutable FIrFieldHandle* CachedTargetField;
    /** 缓存的目标属性句柄 */
    mutable FIrPropertyHandle* CachedTargetProperty;
};

/**
 * 事件句柄（类似C#的System.Reflection.EventInfo）
 * 提供运行时事件查询、订阅/取消订阅等反射能力 
 */
class IR2CPPRUNTIME_API FIrEventHandle
{
public:
    /** 构造函数 */
    FIrEventHandle();
    /** 带事件定义的构造函数 */
    explicit FIrEventHandle(FIrEventDef* InEventDef);
    /** 析构函数 */
    ~FIrEventHandle();

    /** 获取事件名 */
    FString GetName() const;
    /** 获取声明类型句柄 */
    FIrTypeHandle* GetDeclaringType() const;
    /** 获取事件处理器类型句柄（委托类型） */
    FIrTypeHandle* GetEventHandlerType() const;
    /** 获取订阅方法句柄（add_OnXxx） */
    FIrMethodHandle* GetAddMethod() const;
    /** 获取取消订阅方法句柄（remove_OnXxx） */
    FIrMethodHandle* GetRemoveMethod() const;
    /** 获取触发方法句柄（raise_OnXxx，可为null） */
    FIrMethodHandle* GetRaiseMethod() const;
    /** 订阅事件（调用add方法） */
    bool AddHandler(void* Object, void* Handler) const;
    /** 取消订阅事件（调用remove方法） */
    bool RemoveHandler(void* Object, void* Handler) const;
    /** 是否多播事件 */
    bool IsMulticast() const;
    /** 获取事件ID */
    int32_t GetEventId() const;
    /** 获取底层事件定义指针 */
    FIrEventDef* GetEventDef() const;

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层事件定义指针 */
    FIrEventDef* EventDef;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 缓存的声明类型句柄 */
    mutable FIrTypeHandle* CachedDeclaringType;
    /** 缓存的事件处理器类型句柄 */
    mutable FIrTypeHandle* CachedEventHandlerType;
    /** 缓存的订阅方法句柄 */
    mutable FIrMethodHandle* CachedAddMethod;
    /** 缓存的取消订阅方法句柄 */
    mutable FIrMethodHandle* CachedRemoveMethod;
    /** 缓存的触发方法句柄 */
    mutable FIrMethodHandle* CachedRaiseMethod;
};

/**
 * 属性句柄（类似C#的System.Reflection.PropertyInfo）
 * 提供运行时属性查询、读写、getter/setter访问等反射能力 
 */
class IR2CPPRUNTIME_API FIrPropertyHandle
{
public:
    /** 构造函数 */
    FIrPropertyHandle();
    /** 带属性定义的构造函数 */
    explicit FIrPropertyHandle(FIrPropertyDef* InPropertyDef);
    /** 析构函数 */
    ~FIrPropertyHandle();

    /** 获取属性名 */
    FString GetName() const;
    /** 获取声明类型句柄 */
    FIrTypeHandle* GetDeclaringType() const;
    /** 获取属性类型种类 */
    EIrTypeKind GetPropertyType() const;
    /** 读取属性值（调用getter方法） */
    bool GetValue(void* Object, void* OutValue) const;
    /** 设置属性值（调用setter方法） */
    bool SetValue(void* Object, void* Value) const;
    /** 获取getter方法句柄 */
    FIrMethodHandle* GetGetMethod() const;
    /** 获取setter方法句柄 */
    FIrMethodHandle* GetSetMethod() const;
    /** 是否可读 */
    bool CanRead() const;
    /** 是否可写 */
    bool CanWrite() const;
    /** 获取索引参数列表（用于索引属性，如this[int]） */
    TArray<FIrParameterInfo> GetIndexParameters() const;
    /** 获取属性ID */
    int32_t GetPropertyId() const;
    /** 获取底层属性定义指针 */
    FIrPropertyDef* GetPropertyDef() const;

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层属性定义指针 */
    FIrPropertyDef* PropertyDef;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 缓存的声明类型句柄 */
    mutable FIrTypeHandle* CachedDeclaringType;
    /** 缓存的getter方法句柄 */
    mutable FIrMethodHandle* CachedGetMethod;
    /** 缓存的setter方法句柄 */
    mutable FIrMethodHandle* CachedSetMethod;
};

/**
 * 构造函数句柄（类似C#的System.Reflection.ConstructorInfo）
 * 提供运行时构造函数查询和动态调用能力 
 */
class IR2CPPRUNTIME_API FIrConstructorHandle
{
public:
    /** 构造函数 */
    FIrConstructorHandle();
    /** 带构造函数定义的构造函数 */
    explicit FIrConstructorHandle(FIrConstructorDef* InConstructorDef);
    /** 析构函数 */
    ~FIrConstructorHandle();

    /** 获取声明类型句柄 */
    FIrTypeHandle* GetDeclaringType() const;
    /** 获取参数类型列表 */
    TArray<FIrTypeHandle*> GetParameters() const;
    /** 获取参数信息列表（包含名称、修饰符等详细信息） */
    TArray<FIrParameterInfo> GetParameterInfos() const;
    /** 调用构造函数（创建实例并初始化） */
    bool Invoke(void** Args, int32_t ArgCount, void** RetValue) const;
    /** 获取构造函数ID */
    int32_t GetConstructorId() const;
    /** 是否静态构造函数（.cctor） */
    bool IsStatic() const;
    /** 获取底层构造函数定义指针 */
    FIrConstructorDef* GetConstructorDef() const;

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层构造函数定义指针 */
    FIrConstructorDef* ConstructorDef;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 缓存的声明类型句柄 */
    mutable FIrTypeHandle* CachedDeclaringType;
    /** 缓存的参数类型句柄 */
    mutable TArray<FIrTypeHandle*> CachedParamTypes;
    /** 参数类型缓存是否已构建 */
    mutable bool bParamCacheBuilt;
};
