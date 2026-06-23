#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Framework/Commands/UICommandList.h"

/**
 * Ir2Cpp 编辑器模块接口
 * 提供 C++ 业务代码到 IR DLL 的编译功能
 */
class IR2CPP_API FIr2CppModule : public IModuleInterface
{
public:
    /** 模块启动 */
    virtual void StartupModule() override;
    /** 模块关闭 */
    virtual void ShutdownModule() override;

    /** 获取模块单例 */
    static FIr2CppModule& Get();

    /** 触发编译（指定模块路径列表） */
    bool CompileModules(const TArray<FString>& ModulePaths);

    /** 获取编译输出日志 */
    const TArray<FString>& GetCompileLog() const;

private:
    /** 注册编辑器菜单和工具栏 */
    void RegisterMenus();
    /** 注册编译命令 */
    void RegisterCommands();

    /** 菜单注册内部实现，由 UToolMenus 启动回调触发 */
    void RegisterMenus_Internal();
    /** 打开 Ir2Cpp 面板 */
    void OnOpenIr2CppPanel();
    /** 编译热更新模块 */
    void OnCompileHotUpdate();

    /** 编译日志 */
    TArray<FString> CompileLog;
    /** 插件命令列表 */
    TSharedPtr<FUICommandList> PluginCommands;
};
