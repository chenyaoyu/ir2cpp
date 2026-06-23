#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/**
 * Ir2Cpp 运行时模块接口
 * 提供 IR DLL 的加载、解释执行和 AOT 桥接功能
 * 集成热更新管理器，支持差分补丁加载/卸载/版本回滚
 */
class IR2CPPRUNTIME_API FIr2CppRuntimeModule : public IModuleInterface
{
public:
    /** 模块启动 */
    virtual void StartupModule() override;
    /** 模块关闭 */
    virtual void ShutdownModule() override;

    /** 获取模块单例 */
    static FIr2CppRuntimeModule& Get();

    /** 加载热更新 DLL 文件 */
    bool LoadHotUpdateDll(const FString& DllPath);

    /** 卸载当前加载的热更新 DLL */
    void UnloadHotUpdateDll();

    /** 调用热更新方法（通过方法名） */
    bool InvokeMethod(const FString& MethodName, void* RetValue, void** Args, int32_t ArgCount);

    /** 检查是否已加载热更新 DLL */
    bool IsDllLoaded() const;

    /** 获取加载的 DLL 文件路径 */
    const FString& GetLoadedDllPath() const;

    /** 获取运行时错误日志 */
    const TArray<FString>& GetRuntimeErrors() const;

    /**
     * 加载差分补丁 DLL
     * 通过热更新管理器加载补丁，自动更新 DHE 执行模式 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return true 表示加载成功 
     */
    bool LoadPatchDll(const FString& PatchDllPath);

    /**
     * 卸载差分补丁 DLL
     * 通过热更新管理器卸载补丁，自动失效 DHE 缓存 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return true 表示卸载成功 
     */
    bool UnloadPatchDll(const FString& PatchDllPath);

    /**
     * 压入补丁到补丁栈
     * 支持多层补丁叠加 
     * @param PatchVersion 补丁版本号 
     * @param PatchDllPath 补丁 DLL 路径 
     * @param BaselineVersion 基线版本号 
     * @return true 表示压入成功 
     */
    bool PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath, uint64_t BaselineVersion);

    /**
     * 弹出栈顶补丁
     * @return true 表示弹出成功 
     */
    bool PopPatchDll();

    /**
     * 回滚到指定版本 
     * @param TargetVersion 目标版本号 
     * @return true 表示回滚成功 
     */
    bool PopToVersion(uint64_t TargetVersion);

    /** 获取热更新管理器引用 */
    class FIrHotUpdateManager* GetHotUpdateManager() const;

    /** 获取 AOT 类型注册器引用 */
    class FIrAotTypeRegistrar* GetAotTypeRegistrar() const;

    /** 获取类型注册表引用 */
    class FIrTypeRegistry* GetTypeRegistry() const;

    /** 获取解释器引用 */
    class FIrInterpreter* GetInterpreter() const;

private:
    /** 已加载的 DLL 路径 */
    FString LoadedDllPath;
    /** 是否已加载 DLL */
    bool bDllLoaded = false;
    /** 运行时错误日志 */
    TArray<FString> RuntimeErrors;
    /** 热更新管理器实例 */
    class FIrHotUpdateManager* HotUpdateManager = nullptr;
    /** AOT 类型注册器实例 */
    class FIrAotTypeRegistrar* AotTypeRegistrar = nullptr;
};
