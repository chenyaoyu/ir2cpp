#include "Ir2CppRuntimeModule.h"
#include "Ir2CppRuntimeImpl.h"

#define LOCTEXT_NAMESPACE "FIr2CppRuntimeModule"

/** 模块启动 */
void FIr2CppRuntimeModule::StartupModule()
{
    RuntimeImpl = MakeShared<FIr2CppRuntimeImpl>();
    if (RuntimeImpl.IsValid())
    {
        if (!RuntimeImpl->Initialize())
        {
            UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 运行时初始化失败 "));
            RuntimeImpl.Reset();
        }
        else
        {
            UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 运行时初始化成功 "));
        }
    }
}

/** 模块关闭 */
void FIr2CppRuntimeModule::ShutdownModule()
{
    if (RuntimeImpl.IsValid())
    {
        RuntimeImpl->Shutdown();
        RuntimeImpl.Reset();
        UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 运行时已关闭 "));
    }
}

/** 获取模块单例 */
FIr2CppRuntimeModule& FIr2CppRuntimeModule::Get()
{
    return FModuleManager::GetModuleChecked<FIr2CppRuntimeModule>("Ir2CppRuntime");
}

/** 获取运行时接口 */
IIr2CppRuntime* FIr2CppRuntimeModule::GetRuntime() const
{
    return RuntimeImpl.Get();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FIr2CppRuntimeModule, Ir2CppRuntime)
