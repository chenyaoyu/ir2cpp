#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeHandle;
class FIrMethodHandle;
class FIrFieldHandle;
class FIrAssemblyHandle;
class FIrReflectionRegistry;
class FIrInterpreter;
class FIrAttributeHandle;
class FIrEventHandle;
class FIrPropertyHandle;
class FIrConstructorHandle;
class FIrParameterInfo;

/**
 * 反射方法标志枚举
 * 描述方法的各种属性标志 
 */
enum class EIrMethodFlags : uint16_t
{
    None = 0,           // 无标志 
    Static = 1 << 0,    // 静态方法 
    Virtual = 1 << 1,   // 虚方法 
    Abstract = 1 << 2,  // 抽象方法 
    Public = 1 << 3,    // 公有方法 
    Private = 1 << 4,   // 私有方法 
    Protected = 1 << 5, // 保护方法 
};

/** 位运算操作符支持 */
inline EIrMethodFlags operator|(EIrMethodFlags Lhs, EIrMethodFlags Rhs)
{
    return static_cast<EIrMethodFlags>(static_cast<uint16_t>(Lhs) | static_cast<uint16_t>(Rhs));
}

inline EIrMethodFlags operator&(EIrMethodFlags Lhs, EIrMethodFlags Rhs)
{
    return static_cast<EIrMethodFlags>(static_cast<uint16_t>(Lhs) & static_cast<uint16_t>(Rhs));
}

inline bool HasFlag(EIrMethodFlags Flags, EIrMethodFlags Flag)
{
    return (Flags & Flag) != EIrMethodFlags::None;
}

/**
 * 反射字段标志枚举
 * 描述字段的各种属性标志 
 */
enum class EIrFieldFlags : uint32_t
{
    None = 0,           // 无标志 
    Static = 1 << 0,    // 静态字段 
    Literal = 1 << 1,   // 常量字段 
    Public = 1 << 2,    // 公有字段 
    Private = 1 << 3,   // 私有字段 
    Protected = 1 << 4, // 保护字段 
};

/** 位运算操作符支持 */
inline EIrFieldFlags operator|(EIrFieldFlags Lhs, EIrFieldFlags Rhs)
{
    return static_cast<EIrFieldFlags>(static_cast<uint32_t>(Lhs) | static_cast<uint32_t>(Rhs));
}

inline EIrFieldFlags operator&(EIrFieldFlags Lhs, EIrFieldFlags Rhs)
{
    return static_cast<EIrFieldFlags>(static_cast<uint32_t>(Lhs) & static_cast<uint32_t>(Rhs));
}

inline bool HasFlag(EIrFieldFlags Flags, EIrFieldFlags Flag)
{
    return (Flags & Flag) != EIrFieldFlags::None;
}

/**
 * 类型句柄（类似C#的System.Type）
 * 提供运行时类型查询、字段/方法枚举、实例创建等反射能力 
 */
class IR2CPPRUNTIME_API FIrTypeHandle
{
public:
    /** 构造函数 */
    FIrTypeHandle();
    /** 带类型定义的构造函数 */
    explicit FIrTypeHandle(FIrTypeDef* InTypeDef);
    /** 析构函数 */
    ~FIrTypeHandle();

    /** 获取类型名（不含命名空间） */
    FString GetName() const;
    /** 获取命名空间 */
    FString GetNamespace() const;
    /** 获取全名（命名空间.类型名） */
    FString GetFullName() const;
    /** 获取父类型句柄 */
    FIrTypeHandle* GetBaseType() const;
    /** 是否值类型 */
    bool IsValueType() const;
    /** 是否引用类型（class） */
    bool IsClass() const;
    /** 是否接口 */
    bool IsInterface() const;
    /** 是否抽象类型 */
    bool IsAbstract() const;
    /** 是否枚举类型 */
    bool IsEnum() const;
    /** 获取所有字段句柄 */
    TArray<FIrFieldHandle*> GetFields() const;
    /** 获取所有方法句柄 */
    TArray<FIrMethodHandle*> GetMethods() const;
    /** 获取所有接口句柄 */
    TArray<FIrTypeHandle*> GetInterfaces() const;
    /** 获取所有事件句柄 */
    TArray<FIrEventHandle*> GetEvents() const;
    /** 获取所有属性句柄 */
    TArray<FIrPropertyHandle*> GetProperties() const;
    /** 获取所有构造函数句柄 */
    TArray<FIrConstructorHandle*> GetConstructors() const;
    /** 获取类型上的所有特性句柄 */
    TArray<FIrAttributeHandle*> GetCustomAttributes() const;
    /** 按名查找字段句柄 */
    FIrFieldHandle* GetFieldByName(const FString& Name) const;
    /** 按名查找方法句柄 */
    FIrMethodHandle* GetMethodByName(const FString& Name) const;
    /** 按名查找事件句柄 */
    FIrEventHandle* GetEventByName(const FString& Name) const;
    /** 按名查找属性句柄 */
    FIrPropertyHandle* GetPropertyByName(const FString& Name) const;
    /** 按参数类型查找构造函数句柄 */
    FIrConstructorHandle* GetConstructor(const TArray<FIrTypeHandle*>& ParamTypes) const;
    /** 动态创建实例 */
    UIrObject* CreateInstance() const;
    /** 继承判断 */
    bool IsSubclassOf(FIrTypeHandle* Other) const;
    /** 获取类型大小（字节） */
    int32_t GetSize() const;
    /** 获取类型ID */
    int32_t GetTypeId() const;
    /** 获取底层类型定义指针 */
    FIrTypeDef* GetTypeDef() const;

    /** 设置解释器实例（用于方法调用） */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层类型定义指针 */
    FIrTypeDef* TypeDef;
    /** 解释器实例（用于方法调用） */
    FIrInterpreter* Interpreter;
    /** 缓存的字段句柄 */
    mutable TArray<FIrFieldHandle*> CachedFieldHandles;
    /** 缓存的方法句柄 */
    mutable TArray<FIrMethodHandle*> CachedMethodHandles;
    /** 缓存的接口句柄 */
    mutable TArray<FIrTypeHandle*> CachedInterfaceHandles;
    /** 缓存的事件句柄 */
    mutable TArray<FIrEventHandle*> CachedEventHandles;
    /** 缓存的属性句柄 */
    mutable TArray<FIrPropertyHandle*> CachedPropertyHandles;
    /** 缓存的构造函数句柄 */
    mutable TArray<FIrConstructorHandle*> CachedConstructorHandles;
    /** 缓存的特性句柄 */
    mutable TArray<FIrAttributeHandle*> CachedAttributeHandles;
    /** 缓存的父类型句柄 */
    mutable FIrTypeHandle* CachedBaseType;
    /** 字段句柄缓存是否已构建 */
    mutable bool bFieldCacheBuilt;
    /** 方法句柄缓存是否已构建 */
    mutable bool bMethodCacheBuilt;
    /** 接口句柄缓存是否已构建 */
    mutable bool bInterfaceCacheBuilt;
    /** 事件句柄缓存是否已构建 */
    mutable bool bEventCacheBuilt;
    /** 属性句柄缓存是否已构建 */
    mutable bool bPropertyCacheBuilt;
    /** 构造函数句柄缓存是否已构建 */
    mutable bool bConstructorCacheBuilt;
    /** 特性句柄缓存是否已构建 */
    mutable bool bAttributeCacheBuilt;

    /** 构建字段句柄缓存 */
    void BuildFieldCache() const;
    /** 构建方法句柄缓存 */
    void BuildMethodCache() const;
    /** 构建接口句柄缓存 */
    void BuildInterfaceCache() const;
    /** 构建事件句柄缓存 */
    void BuildEventCache() const;
    /** 构建属性句柄缓存 */
    void BuildPropertyCache() const;
    /** 构建构造函数句柄缓存 */
    void BuildConstructorCache() const;
    /** 构建特性句柄缓存 */
    void BuildAttributeCache() const;
    /** 清理缓存 */
    void ClearCache();
};

/**
 * 方法句柄（类似C#的System.Reflection.MethodInfo）
 * 提供运行时方法查询和动态调用能力 
 */
class IR2CPPRUNTIME_API FIrMethodHandle
{
public:
    /** 构造函数 */
    FIrMethodHandle();
    /** 带方法定义的构造函数 */
    explicit FIrMethodHandle(FIrMethodDef* InMethodDef);
    /** 析构函数 */
    ~FIrMethodHandle();

    /** 获取方法名 */
    FString GetName() const;
    /** 获取声明类型句柄 */
    FIrTypeHandle* GetDeclaringType() const;
    /** 获取返回类型句柄 */
    FIrTypeHandle* GetReturnType() const;
    /** 获取参数类型列表 */
    TArray<FIrTypeHandle*> GetParameters() const;
    /** 获取参数信息列表（包含名称、修饰符等详细信息） */
    TArray<FIrParameterInfo> GetParameterInfos() const;
    /** 获取方法上的所有特性句柄 */
    TArray<FIrAttributeHandle*> GetCustomAttributes() const;
    /** 动态调用方法 */
    bool Invoke(void* Object, void** Args, int32_t ArgCount, void** RetValue) const;
    /** 是否静态方法 */
    bool IsStatic() const;
    /** 是否虚方法 */
    bool IsVirtual() const;
    /** 是否抽象方法 */
    bool IsAbstract() const;
    /** 获取方法ID */
    int32_t GetMethodId() const;
    /** 获取底层方法定义指针 */
    FIrMethodDef* GetMethodDef() const;
    /** 获取方法标志 */
    EIrMethodFlags GetMethodFlags() const;

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

private:
    /** 底层方法定义指针 */
    FIrMethodDef* MethodDef;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 缓存的声明类型句柄 */
    mutable FIrTypeHandle* CachedDeclaringType;
    /** 缓存的返回类型句柄 */
    mutable FIrTypeHandle* CachedReturnType;
    /** 缓存的参数类型句柄 */
    mutable TArray<FIrTypeHandle*> CachedParamTypes;
    /** 缓存的特性句柄 */
    mutable TArray<FIrAttributeHandle*> CachedAttributeHandles;
    /** 参数类型缓存是否已构建 */
    mutable bool bParamCacheBuilt;
    /** 特性句柄缓存是否已构建 */
    mutable bool bAttributeCacheBuilt;
};

/**
 * 字段句柄（类似C#的System.Reflection.FieldInfo）
 * 提供运行时字段查询和动态访问能力 
 */
class IR2CPPRUNTIME_API FIrFieldHandle
{
public:
    /** 构造函数 */
    FIrFieldHandle();
    /** 带字段定义的构造函数 */
    explicit FIrFieldHandle(FIrFieldDef* InFieldDef);
    /** 析构函数 */
    ~FIrFieldHandle();

    /** 获取字段名 */
    FString GetName() const;
    /** 获取声明类型句柄 */
    FIrTypeHandle* GetDeclaringType() const;
    /** 获取字段类型句柄 */
    FIrTypeHandle* GetFieldType() const;
    /** 读取字段值 */
    bool GetValue(void* Object, void* OutValue) const;
    /** 设置字段值 */
    bool SetValue(void* Object, void* Value) const;
    /** 获取字段偏移（字节） */
    int32_t GetOffset() const;
    /** 是否静态字段 */
    bool IsStatic() const;
    /** 是否常量字段 */
    bool IsLiteral() const;
    /** 获取字段标志 */
    EIrFieldFlags GetFieldFlags() const;
    /** 获取字段上的所有特性句柄 */
    TArray<FIrAttributeHandle*> GetCustomAttributes() const;
    /** 获取底层字段定义指针 */
    FIrFieldDef* GetFieldDef() const;

private:
    /** 底层字段定义指针 */
    FIrFieldDef* FieldDef;
    /** 缓存的声明类型句柄 */
    mutable FIrTypeHandle* CachedDeclaringType;
    /** 缓存的字段类型句柄 */
    mutable FIrTypeHandle* CachedFieldType;
    /** 缓存的特性句柄 */
    mutable TArray<FIrAttributeHandle*> CachedAttributeHandles;
    /** 特性句柄缓存是否已构建 */
    mutable bool bAttributeCacheBuilt;
};

/**
 * 程序集句柄（类似C#的System.Reflection.Assembly）
 * 提供运行时程序集查询能力 
 */
class IR2CPPRUNTIME_API FIrAssemblyHandle
{
public:
    /** 构造函数 */
    FIrAssemblyHandle();
    /** 带模块名的构造函数 */
    explicit FIrAssemblyHandle(const FString& InModuleName);
    /** 析构函数 */
    ~FIrAssemblyHandle();

    /** 获取程序集名 */
    FString GetName() const;
    /** 获取所有类型句柄 */
    TArray<FIrTypeHandle*> GetTypes() const;
    /** 按名查找类型句柄 */
    FIrTypeHandle* GetType(const FString& TypeName) const;
    /** 获取入口方法句柄 */
    FIrMethodHandle* GetEntryPoint() const;
    /** 获取模块名 */
    FString GetModuleName() const;

    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext);
    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);
    /** 添加类型定义到程序集 */
    void AddTypeDef(FIrTypeDef* TypeDef);

private:
    /** 模块名 */
    FString ModuleName;
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 程序集包含的类型定义 */
    TArray<FIrTypeDef*> TypeDefs;
    /** 缓存的类型句柄 */
    mutable TMap<FString, FIrTypeHandle*> CachedTypeHandles;
    /** 缓存的入口方法句柄 */
    mutable FIrMethodHandle* CachedEntryPoint;
    /** 类型句柄缓存是否已构建 */
    mutable bool bTypeCacheBuilt;
};
