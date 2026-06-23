#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

/**
 * Ir2Cpp 运行时模块接口
 * 提供热更新 DLL 加载和 IR 解释执行功能 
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

    /** 获取运行时接口 */
    class IIr2CppRuntime* GetRuntime() const;

private:
    /** 运行时实现实例 */
    TSharedPtr<class FIr2CppRuntimeImpl> RuntimeImpl;
};
