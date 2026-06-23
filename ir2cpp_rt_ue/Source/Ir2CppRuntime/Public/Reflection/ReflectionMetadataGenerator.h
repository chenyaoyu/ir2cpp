#pragma once

#include "CoreMinimal.h"
#include "Reflection/IrReflection.h"
#include "Reflection/IrReflectionExtended.h"
#include "Reflection/ReflectionRegistry.h"

class FIrTypeDef;
class FIrMethodDef;
class FIrFieldDef;
class FIrAttributeDef;
class FIrEventDef;
class FIrPropertyDef;
class FIrConstructorDef;
class FIrParameterDef;
class FIrMetadataContext;
class FIrReflectionRegistry;

/**
 * 反射元数据生成器
 * 从类型定义、方法定义、字段定义生成反射句柄，并注册到反射注册表
 * 在加载热更新DLL时调用，将元数据转换为可查询的反射句柄
 * 内部缓存使用TSharedPtr，确保句柄生命周期安全 
 */
class IR2CPPRUNTIME_API FIrReflectionMetadataGenerator
{
public:
    /** 构造函数 */
    FIrReflectionMetadataGenerator();
    /** 析构函数 */
    ~FIrReflectionMetadataGenerator();

    /** 设置反射注册表 */
    void SetReflectionRegistry(FIrReflectionRegistry* InRegistry);
    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);

    /** 从类型定义生成反射元数据 */
    FIrTypeHandle* GenerateTypeMetadata(FIrTypeDef* TypeDef);

    /** 从方法定义生成反射元数据 */
    FIrMethodHandle* GenerateMethodMetadata(FIrMethodDef* MethodDef);

    /** 从字段定义生成反射元数据 */
    FIrFieldHandle* GenerateFieldMetadata(FIrFieldDef* FieldDef);

    /** 从特性定义生成反射元数据 */
    FIrAttributeHandle* GenerateAttributeMetadata(FIrAttributeDef* AttributeDef);

    /** 从事件定义生成反射元数据 */
    FIrEventHandle* GenerateEventMetadata(FIrEventDef* EventDef);

    /** 从属性定义生成反射元数据 */
    FIrPropertyHandle* GeneratePropertyMetadata(FIrPropertyDef* PropertyDef);

    /** 从构造函数定义生成反射元数据 */
    FIrConstructorHandle* GenerateConstructorMetadata(FIrConstructorDef* ConstructorDef);

    /** 从参数定义生成参数信息 */
    FIrParameterInfo GenerateParameterMetadata(const FIrParameterDef* ParamDef);

    /** 生成程序集元数据 */
    FIrAssemblyHandle* GenerateAssemblyMetadata(const FString& ModuleName, FIrMetadataContext* Context);

    /** 缓存反射数据避免重复生成 */
    void CacheReflectionData();

    /** 清除缓存 */
    void ClearCache();

    /** 获取已生成的类型句柄数量 */
    int32_t GetCachedTypeCount() const;
    /** 获取已生成的方法句柄数量 */
    int32_t GetCachedMethodCount() const;
    /** 获取已生成的字段句柄数量 */
    int32_t GetCachedFieldCount() const;
    /** 获取已生成的特性句柄数量 */
    int32_t GetCachedAttributeCount() const;
    /** 获取已生成的事件句柄数量 */
    int32_t GetCachedEventCount() const;
    /** 获取已生成的属性句柄数量 */
    int32_t GetCachedPropertyCount() const;
    /** 获取已生成的构造函数句柄数量 */
    int32_t GetCachedConstructorCount() const;

private:
    /** 反射注册表指针 */
    FIrReflectionRegistry* Registry;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 类型定义到类型句柄共享指针的缓存 */
    TMap<FIrTypeDef*, FIrTypeHandlePtr> TypeDefToHandle;
    /** 方法定义到方法句柄共享指针的缓存 */
    TMap<FIrMethodDef*, FIrMethodHandlePtr> MethodDefToHandle;
    /** 字段定义到字段句柄共享指针的缓存 */
    TMap<FIrFieldDef*, FIrFieldHandlePtr> FieldDefToHandle;
    /** 特性定义到特性句柄共享指针的缓存 */
    TMap<FIrAttributeDef*, FIrAttributeHandlePtr> AttributeDefToHandle;
    /** 事件定义到事件句柄共享指针的缓存 */
    TMap<FIrEventDef*, FIrEventHandlePtr> EventDefToHandle;
    /** 属性定义到属性句柄共享指针的缓存 */
    TMap<FIrPropertyDef*, FIrPropertyHandlePtr> PropertyDefToHandle;
    /** 构造函数定义到构造函数句柄共享指针的缓存 */
    TMap<FIrConstructorDef*, FIrConstructorHandlePtr> ConstructorDefToHandle;
    /** 模块名到程序集句柄共享指针的缓存 */
    TMap<FString, FIrAssemblyHandlePtr> ModuleToAssembly;
    /** 是否已缓存 */
    bool bCached;
};
