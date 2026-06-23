#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "Templates/SharedPointer.h"

class FIrTypeHandle;
class FIrMethodHandle;
class FIrFieldHandle;
class FIrAssemblyHandle;
class FIrAttributeHandle;
class FIrEventHandle;
class FIrPropertyHandle;
class FIrConstructorHandle;

/** 类型句柄共享指针类型 */
using FIrTypeHandlePtr = TSharedPtr<FIrTypeHandle>;
/** 方法句柄共享指针类型 */
using FIrMethodHandlePtr = TSharedPtr<FIrMethodHandle>;
/** 字段句柄共享指针类型 */
using FIrFieldHandlePtr = TSharedPtr<FIrFieldHandle>;
/** 程序集句柄共享指针类型 */
using FIrAssemblyHandlePtr = TSharedPtr<FIrAssemblyHandle>;
/** 特性句柄共享指针类型 */
using FIrAttributeHandlePtr = TSharedPtr<FIrAttributeHandle>;
/** 事件句柄共享指针类型 */
using FIrEventHandlePtr = TSharedPtr<FIrEventHandle>;
/** 属性句柄共享指针类型 */
using FIrPropertyHandlePtr = TSharedPtr<FIrPropertyHandle>;
/** 构造函数句柄共享指针类型 */
using FIrConstructorHandlePtr = TSharedPtr<FIrConstructorHandle>;

/**
 * 反射注册表
 * 集中管理所有反射句柄的注册、查找和注销
 * 线程安全，使用FCriticalSection保护并发访问
 * 使用TSharedPtr管理句柄生命周期，UnregisterAssembly时从注册表移除但不立即释放，
 * 外部持有的TSharedPtr仍然有效，直到所有引用释放 
 */
class IR2CPPRUNTIME_API FIrReflectionRegistry
{
public:
    /** 构造函数 */
    FIrReflectionRegistry();
    /** 析构函数 */
    ~FIrReflectionRegistry();

    /** 注册类型句柄 */
    bool RegisterType(FIrTypeHandle* Type);

    /** 注册方法句柄 */
    bool RegisterMethod(FIrMethodHandle* Method);

    /** 注册字段句柄 */
    bool RegisterField(FIrFieldHandle* Field);

    /** 注册程序集句柄 */
    bool RegisterAssembly(FIrAssemblyHandle* Assembly);

    /** 注册特性句柄 */
    bool RegisterAttribute(FIrAttributeHandle* Attribute);

    /** 注册事件句柄 */
    bool RegisterEvent(FIrEventHandle* Event);

    /** 注册属性句柄 */
    bool RegisterProperty(FIrPropertyHandle* Property);

    /** 注册构造函数句柄 */
    bool RegisterConstructor(FIrConstructorHandle* Constructor);

    /** 按名查找类型句柄（返回共享指针，安全持有） */
    FIrTypeHandlePtr FindTypeByNameShared(const FString& Name) const;

    /** 按名查找方法句柄（返回共享指针，安全持有） */
    FIrMethodHandlePtr FindMethodByNameShared(const FString& TypeName, const FString& MethodName) const;

    /** 按名查找字段句柄（返回共享指针，安全持有） */
    FIrFieldHandlePtr FindFieldByNameShared(const FString& TypeName, const FString& FieldName) const;

    /** 按特性ID查找特性句柄（返回共享指针，安全持有） */
    FIrAttributeHandlePtr FindAttributeShared(int32_t AttributeId) const;

    /** 按名查找事件句柄（返回共享指针，安全持有） */
    FIrEventHandlePtr FindEventByNameShared(const FString& TypeName, const FString& EventName) const;

    /** 按名查找属性句柄（返回共享指针，安全持有） */
    FIrPropertyHandlePtr FindPropertyByNameShared(const FString& TypeName, const FString& PropertyName) const;

    /** 按构造函数ID查找构造函数句柄（返回共享指针，安全持有） */
    FIrConstructorHandlePtr FindConstructorShared(int32_t ConstructorId) const;

    /** 按名查找类型句柄 */
    FIrTypeHandle* FindTypeByName(const FString& Name) const;

    /** 按名查找方法句柄 */
    FIrMethodHandle* FindMethodByName(const FString& TypeName, const FString& MethodName) const;

    /** 按名查找字段句柄 */
    FIrFieldHandle* FindFieldByName(const FString& TypeName, const FString& FieldName) const;

    /** 按特性ID查找特性句柄 */
    FIrAttributeHandle* FindAttribute(int32_t AttributeId) const;

    /** 按名查找事件句柄 */
    FIrEventHandle* FindEventByName(const FString& TypeName, const FString& EventName) const;

    /** 按名查找属性句柄 */
    FIrPropertyHandle* FindPropertyByName(const FString& TypeName, const FString& PropertyName) const;

    /** 按构造函数ID查找构造函数句柄 */
    FIrConstructorHandle* FindConstructor(int32_t ConstructorId) const;

    /** 获取所有已注册类型句柄 */
    TArray<FIrTypeHandle*> GetAllTypes() const;

    /** 获取所有已注册程序集句柄 */
    TArray<FIrAssemblyHandle*> GetAllAssemblies() const;

    /** 注销程序集（卸载时调用，从注册表移除但不立即释放句柄） */
    bool UnregisterAssembly(const FString& ModuleName);

    /** 获取已注册类型数量 */
    int32_t GetTypeCount() const;

    /** 获取已注册方法数量 */
    int32_t GetMethodCount() const;

    /** 获取已注册字段数量 */
    int32_t GetFieldCount() const;

    /** 获取已注册程序集数量 */
    int32_t GetAssemblyCount() const;

    /** 获取已注册特性数量 */
    int32_t GetAttributeCount() const;

    /** 获取已注册事件数量 */
    int32_t GetEventCount() const;

    /** 获取已注册属性数量 */
    int32_t GetPropertyCount() const;

    /** 获取已注册构造函数数量 */
    int32_t GetConstructorCount() const;

    /** 清空所有注册数据 */
    void Clear();

private:
    /** 类型全名到类型句柄共享指针映射 */
    TMap<FString, FIrTypeHandlePtr> TypeNameToHandle;
    /** 类型ID到类型句柄共享指针映射 */
    TMap<int32_t, FIrTypeHandlePtr> TypeIdToHandle;
    /** 方法名到方法句柄共享指针映射（支持重载：同一方法名可能对应多个句柄） */
    TMap<FString, TArray<FIrMethodHandlePtr>> MethodNameToHandles;
    /** "类型名.方法名"到方法句柄共享指针映射 */
    TMap<FString, FIrMethodHandlePtr> QualifiedMethodToHandle;
    /** "类型名.字段名"到字段句柄共享指针映射 */
    TMap<FString, FIrFieldHandlePtr> QualifiedFieldToHandle;
    /** 字段名到字段句柄共享指针映射 */
    TMap<FString, TArray<FIrFieldHandlePtr>> FieldNameToHandles;
    /** 模块名到程序集句柄共享指针映射 */
    TMap<FString, FIrAssemblyHandlePtr> ModuleNameToAssembly;
    /** 特性ID到特性句柄共享指针映射 */
    TMap<int32_t, FIrAttributeHandlePtr> AttributeIdToHandle;
    /** "类型名.事件名"到事件句柄共享指针映射 */
    TMap<FString, FIrEventHandlePtr> QualifiedEventToHandle;
    /** 事件名到事件句柄共享指针映射 */
    TMap<FString, TArray<FIrEventHandlePtr>> EventNameToHandles;
    /** "类型名.属性名"到属性句柄共享指针映射 */
    TMap<FString, FIrPropertyHandlePtr> QualifiedPropertyToHandle;
    /** 属性名到属性句柄共享指针映射 */
    TMap<FString, TArray<FIrPropertyHandlePtr>> PropertyNameToHandles;
    /** 构造函数ID到构造函数句柄共享指针映射 */
    TMap<int32_t, FIrConstructorHandlePtr> ConstructorIdToHandle;
    /** 所有类型句柄共享指针列表 */
    TArray<FIrTypeHandlePtr> AllTypeHandles;
    /** 所有方法句柄共享指针列表 */
    TArray<FIrMethodHandlePtr> AllMethodHandles;
    /** 所有字段句柄共享指针列表 */
    TArray<FIrFieldHandlePtr> AllFieldHandles;
    /** 所有程序集句柄共享指针列表 */
    TArray<FIrAssemblyHandlePtr> AllAssemblyHandles;
    /** 所有特性句柄共享指针列表 */
    TArray<FIrAttributeHandlePtr> AllAttributeHandles;
    /** 所有事件句柄共享指针列表 */
    TArray<FIrEventHandlePtr> AllEventHandles;
    /** 所有属性句柄共享指针列表 */
    TArray<FIrPropertyHandlePtr> AllPropertyHandles;
    /** 所有构造函数句柄共享指针列表 */
    TArray<FIrConstructorHandlePtr> AllConstructorHandles;
    /** 注册表锁 */
    mutable FCriticalSection RegistryLock;
};
