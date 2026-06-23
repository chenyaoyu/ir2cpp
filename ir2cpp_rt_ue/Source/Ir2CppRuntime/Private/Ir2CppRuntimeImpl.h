#pragma once

#include "CoreMinimal.h"
#include "IIr2CppRuntime.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrInterpreter;
class FIrReflectionBridge;
class FIrGCIntegration;
class FIrHotUpdateManager;
class FIrMetadataContext;
class FIrTypeRegistry;
class FIrMethodRegistry;
class FIrFieldRegistry;
class FIrReflectionRegistry;
class FIrReflectionMetadataGenerator;

/**
 * Ir2Cpp 运行时实现类
 * 实现 IIr2CppRuntime 接口，整合所有运行时子模块
 */
class FIr2CppRuntimeImpl : public IIr2CppRuntime
{
public:
    /** 构造函数 */
    FIr2CppRuntimeImpl();
    /** 析构函数 */
    virtual ~FIr2CppRuntimeImpl();

    // IIr2CppRuntime 接口实现
    /** 初始化运行时 */
    virtual bool Initialize() override;
    /** 关闭运行时 */
    virtual void Shutdown() override;
    /** 加载热更新 DLL（从文件路径） */
    virtual bool LoadHotUpdateDll(const FString& DllPath) override;
    /** 卸载热更新 DLL（按模块名） */
    virtual bool UnloadHotUpdateDll(const FString& ModuleName) override;
    /** 获取已加载的热更新模块列表 */
    virtual TArray<FString> GetLoadedModules() const override;
    /** 按类型名查找类型定义 */
    virtual FIrTypeDef* FindType(const FString& TypeName) override;
    /** 按方法名查找方法定义 */
    virtual FIrMethodDef* FindMethod(const FString& MethodName) override;
    /** 调用热更新方法（按方法定义） */
    virtual bool InvokeMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue) override;
    /** 调用热更新方法（按方法名） */
    virtual bool InvokeMethodByName(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue) override;
    /** 创建热更新对象实例 */
    virtual UIrObject* CreateInstance(const FString& TypeName) override;
    /** 获取运行时版本号 */
    virtual FString GetVersion() const override;
    /** 获取反射注册表 */
    virtual FIrReflectionRegistry* GetReflectionRegistry() override;
    /** 按类型名查找类型句柄（反射便捷方法） */
    virtual FIrTypeHandle* FindTypeHandle(const FString& TypeName) override;
    /** 按类型名和方法名查找方法句柄（反射便捷方法） */
    virtual FIrMethodHandle* FindMethodHandle(const FString& TypeName, const FString& MethodName) override;
    /** 按类型名和字段名查找字段句柄（反射便捷方法） */
    virtual FIrFieldHandle* FindFieldHandle(const FString& TypeName, const FString& FieldName) override;

private:
    /** 反射桥接 */
    FIrReflectionBridge* ReflectionBridge;
    /** GC 集成 */
    FIrGCIntegration* GCIntegration;
    /** 热更新管理器（拥有类型/方法/字段注册表、解释器等核心组件） */
    FIrHotUpdateManager* HotUpdateManager;
    /** 元数据上下文（由 HotUpdateManager 管理，此处仅缓存指针） */
    FIrMetadataContext* MetadataContext;
    /** 反射注册表 */
    FIrReflectionRegistry* ReflectionRegistryPtr;
    /** 反射元数据生成器 */
    FIrReflectionMetadataGenerator* MetadataGenerator;
    /** 是否已初始化 */
    bool bInitialized;
    /** 运行时全局锁 */
    FCriticalSection RuntimeLock;
};
