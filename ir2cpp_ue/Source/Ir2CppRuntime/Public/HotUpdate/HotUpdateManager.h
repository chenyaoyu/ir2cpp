#pragma once

#include "CoreMinimal.h"
#include "IrDllFormat.h"
#include "IrRuntimeTypes.h"

/**
 * 热更新管理器 
 * 协调补丁加载器、补丁栈和 DHE 引擎，提供统一的热更新接口 
 * 参考 HybridCLR 的 RuntimeApi 和 il2cpp 的 RuntimeApi
 */
class IR2CPPRUNTIME_API FIrHotUpdateManager
{
public:
    /** 构造函数 */
    FIrHotUpdateManager();
    /** 析构函数 */
    ~FIrHotUpdateManager();

    /**
     * 初始化热更新管理器 
     * 创建 PatchLoader、PatchStack、DheEngine 实例 
     * @param InTypeRegistry 类型注册表引用 
     * @param InDeserializer 反序列化器引用 
     * @param InInterpreter 解释器引用 
     * @return true 表示初始化成功 
     */
    bool Initialize(class FIrTypeRegistry* InTypeRegistry,
        class FIrDeserializer* InDeserializer,
        class FIrInterpreter* InInterpreter);

    /** 关闭热更新管理器，释放所有资源 */
    void Shutdown();

    /**
     * 加载补丁 DLL
     * 反序列化 DLL -> 注册类型 -> 更新解释器 -> 通知 DHE
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return true 表示加载成功 
     */
    bool LoadPatchDll(const FString& PatchDllPath);

    /**
     * 卸载补丁 DLL
     * 获取恢复方法 -> 卸载补丁 -> 失效 DHE 缓存 -> 清理 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return true 表示卸载成功 
     */
    bool UnloadPatchDll(const FString& PatchDllPath);

    /**
     * 压入补丁 DLL 到栈 
     * 压入栈 -> 加载补丁 -> 更新 DHE
     * @param PatchVersion 补丁版本号 
     * @param PatchDllPath 补丁 DLL 路径 
     * @param BaselineVersion 基线版本号 
     * @return true 表示压入成功 
     */
    bool PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath,
        uint64_t BaselineVersion);

    /**
     * 弹出栈顶补丁 DLL
     * 获取栈顶恢复方法 -> 弹出栈 -> 失效 DHE 缓存 
     * @return true 表示弹出成功 
     */
    bool PopPatchDll();

    /**
     * 回滚到指定版本 
     * 确定回滚范围 -> 收集恢复方法 -> 弹出到版本 -> 失效 DHE 缓存 
     * @param TargetVersion 目标版本号 
     * @return true 表示回滚成功 
     */
    bool PopToVersion(uint64_t TargetVersion);

    /** 检查是否已初始化 */
    bool IsInitialized() const;

    /** 获取补丁加载器引用 */
    class FIrPatchLoader* GetPatchLoader() const;

    /** 获取补丁栈引用 */
    class FIrPatchStack* GetPatchStack() const;

    /** 获取 DHE 引擎引用 */
    class FIrDheEngine* GetDheEngine() const;

    /** 获取错误信息列表 */
    const TArray<FString>& GetErrors() const;

private:
    /** 补丁加载器实例 */
    FIrPatchLoader* PatchLoaderPtr;
    /** 补丁栈实例 */
    FIrPatchStack* PatchStackPtr;
    /** DHE 引擎实例 */
    class FIrDheEngine* DheEnginePtr;
    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** 反序列化器引用 */
    FIrDeserializer* Deserializer;
    /** 解释器引用 */
    FIrInterpreter* Interpreter;
    /** 是否已初始化 */
    bool bInitialized;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 线程安全锁 */
    FCriticalSection ManagerLock;
};
