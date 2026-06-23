#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrReflectionRegistry;
class FIrTypeHandle;
class FIrMethodHandle;
class FIrFieldHandle;

/**
 * ir2cpp 运行时公共接口
 * 提供热更新 DLL 加载、方法调用、类型查询等核心功能
 */
class IR2CPPRUNTIME_API IIr2CppRuntime
{
public:
    /** 虚析构函数 */
    virtual ~IIr2CppRuntime() = default;

    /** 初始化运行时 */
    virtual bool Initialize() = 0;
    /** 关闭运行时 */
    virtual void Shutdown() = 0;

    /** 加载热更新 DLL（从文件路径） */
    virtual bool LoadHotUpdateDll(const FString& DllPath) = 0;
    /** 卸载热更新 DLL（按模块名） */
    virtual bool UnloadHotUpdateDll(const FString& ModuleName) = 0;
    /** 获取已加载的热更新模块列表 */
    virtual TArray<FString> GetLoadedModules() const = 0;

    /** 按类型名查找类型定义 */
    virtual FIrTypeDef* FindType(const FString& TypeName) = 0;
    /** 按方法名查找方法定义 */
    virtual FIrMethodDef* FindMethod(const FString& MethodName) = 0;

    /** 调用热更新方法（按方法定义） */
    virtual bool InvokeMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue) = 0;
    /** 调用热更新方法（按方法名） */
    virtual bool InvokeMethodByName(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue) = 0;

    /** 创建热更新对象实例 */
    virtual UIrObject* CreateInstance(const FString& TypeName) = 0;

    /** 获取运行时版本号 */
    virtual FString GetVersion() const = 0;

    /** 获取反射注册表 */
    virtual FIrReflectionRegistry* GetReflectionRegistry() = 0;

    /** 按类型名查找类型句柄（反射便捷方法） */
    virtual FIrTypeHandle* FindTypeHandle(const FString& TypeName) = 0;
    /** 按类型名和方法名查找方法句柄（反射便捷方法） */
    virtual FIrMethodHandle* FindMethodHandle(const FString& TypeName, const FString& MethodName) = 0;
    /** 按类型名和字段名查找字段句柄（反射便捷方法） */
    virtual FIrFieldHandle* FindFieldHandle(const FString& TypeName, const FString& FieldName) = 0;

    /** 获取单例实例 */
    static IIr2CppRuntime& Get();
};
