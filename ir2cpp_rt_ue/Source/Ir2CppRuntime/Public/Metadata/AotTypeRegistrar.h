#pragma once

#include "CoreMinimal.h"

class FIrTypeRegistry;
class FIrMethodRegistry;

/**
 * AOT 类型信息注册器
 * 将 Unreal 反射类型映射到运行时类型系统
 * 在运行时初始化时注册 AOT 侧的类型信息，使热更新代码可引用 AOT 类型
 */
class FIrAotTypeRegistrar
{
public:
    /** 构造函数 */
    FIrAotTypeRegistrar();
    /** 析构函数 */
    ~FIrAotTypeRegistrar();

    /** 设置类型注册表 */
    void SetTypeRegistry(FIrTypeRegistry* InTypeRegistry);
    /** 设置方法注册表 */
    void SetMethodRegistry(FIrMethodRegistry* InMethodRegistry);

    /** 注册所有 AOT 类型（从 Unreal 反射系统获取） */
    bool RegisterAllAotTypes();

    /** 注册指定 UClass 为 AOT 类型 */
    bool RegisterAotType(UClass* Class);

    /** 注册指定 UFunction 为 AOT 方法 */
    bool RegisterAotMethod(UFunction* Function, const FString& DeclaringTypeName);

    /** 获取注册错误信息 */
    const TArray<FString>& GetErrors() const;

    /** 获取已注册的 AOT 类型数量 */
    int32_t GetRegisteredTypeCount() const;

    /** 获取已注册的 AOT 方法数量 */
    int32_t GetRegisteredMethodCount() const;

private:
    /** 为 UClass 创建 FIrTypeDef 并注册到类型注册表 */
    FIrTypeDef* CreateIrTypeDefForUClass(UClass* Class);

    /** 为 UFunction 创建 FIrMethodDef 并注册到方法注册表 */
    FIrMethodDef* CreateIrMethodDefForUFunction(UFunction* Function, const FString& DeclaringTypeName);

    /** 类型注册表 */
    FIrTypeRegistry* TypeRegistry = nullptr;
    /** 方法注册表 */
    FIrMethodRegistry* MethodRegistry = nullptr;
    /** 已注册的 AOT 类型集合 */
    TSet<TWeakObjectPtr<UClass>> RegisteredAotTypes;
    /** 已注册的 AOT 方法集合 */
    TSet<TWeakObjectPtr<UFunction>> RegisteredAotMethods;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
