#include "Ir2CppRuntimeModule.h"
#include "IrDeserializer.h"
#include "IrTypeRegistry.h"
#include "IrInterpreter.h"
#include "IrCallBridge.h"
#include "IrMemoryManager.h"
#include "HotUpdate/HotUpdateManager.h"
#include "HotUpdate/PatchLoader.h"
#include "HotUpdate/PatchStack.h"
#include "Dhe/DheEngine.h"
#include "AotBridge/AotTypeRegistrar.h"

#define LOCTEXT_NAMESPACE "FIr2CppRuntimeModule"

/** 类型注册表实例 */
static FIrTypeRegistry* GTypeRegistry = nullptr;
/** 解释器实例 */
static FIrInterpreter* GInterpreter = nullptr;
/** AOT 桥接实例 */
static FIrCallBridge* GCallBridge = nullptr;
/** 内存管理器实例 */
static FIrMemoryManager* GMemoryManager = nullptr;
/** 反序列化器实例 */
static FIrDeserializer* GDeserializer = nullptr;

/**
 * 模块启动
 * 创建运行时核心组件
 */
void FIr2CppRuntimeModule::StartupModule()
{
    /* 创建类型注册表 */
    GTypeRegistry = new FIrTypeRegistry();

    /* 创建内存管理器 */
    GMemoryManager = new FIrMemoryManager();
    GMemoryManager->SetTypeRegistry(GTypeRegistry);

    /* 创建 AOT 桥接 */
    GCallBridge = new FIrCallBridge();
    GCallBridge->SetTypeRegistry(GTypeRegistry);

    /* 创建反序列化器 */
    GDeserializer = new FIrDeserializer();

    /* 创建解释器 */
    GInterpreter = new FIrInterpreter();
    GInterpreter->SetTypeRegistry(GTypeRegistry);
    GInterpreter->SetDeserializer(GDeserializer);
    GInterpreter->SetCallBridge(GCallBridge);
    GInterpreter->SetMemoryManager(GMemoryManager);

    /* 创建 AOT 类型注册器 */
    AotTypeRegistrar = new FIrAotTypeRegistrar();

    /* 创建热更新管理器 */
    HotUpdateManager = new FIrHotUpdateManager();
    HotUpdateManager->Initialize(GTypeRegistry, GDeserializer, GInterpreter);

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime module started"));
}

/**
 * 模块关闭
 * 释放运行时核心组件
 */
void FIr2CppRuntimeModule::ShutdownModule()
{
    /* 卸载已加载的 DLL */
    UnloadHotUpdateDll();

    /* 释放热更新管理器 */
    if (HotUpdateManager)
    {
        HotUpdateManager->Shutdown();
        delete HotUpdateManager;
        HotUpdateManager = nullptr;
    }

    /* 释放 AOT 类型注册器 */
    if (AotTypeRegistrar)
    {
        AotTypeRegistrar->Reset();
        delete AotTypeRegistrar;
        AotTypeRegistrar = nullptr;
    }

    /* 按逆序释放组件 */
    if (GInterpreter)
    {
        delete GInterpreter;
        GInterpreter = nullptr;
    }
    if (GDeserializer)
    {
        delete GDeserializer;
        GDeserializer = nullptr;
    }
    if (GCallBridge)
    {
        delete GCallBridge;
        GCallBridge = nullptr;
    }
    if (GMemoryManager)
    {
        delete GMemoryManager;
        GMemoryManager = nullptr;
    }
    if (GTypeRegistry)
    {
        delete GTypeRegistry;
        GTypeRegistry = nullptr;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime module shutdown"));
}

/**
 * 获取模块单例
 */
FIr2CppRuntimeModule& FIr2CppRuntimeModule::Get()
{
    return FModuleManager::GetModuleChecked<FIr2CppRuntimeModule>("Ir2CppRuntime");
}

/**
 * 加载热更新 DLL 文件
 * 通过反序列化器加载 DLL，然后注册所有类型/方法/字段信息
 * @param DllPath DLL 文件路径
 * @return true 表示加载成功
 */
bool FIr2CppRuntimeModule::LoadHotUpdateDll(const FString& DllPath)
{
    RuntimeErrors.Reset();

    if (bDllLoaded)
    {
        /* 先卸载旧的 DLL */
        UnloadHotUpdateDll();
    }

    /* 第 1 步：反序列化 DLL 文件 */
    if (!GDeserializer->LoadFromFile(DllPath))
    {
        const TArray<FString>& LoadErrors = GDeserializer->GetErrors();
        for (const FString& Err : LoadErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[Deserializer] %s"), *Err));
        }
        return false;
    }

    /* 第 2 步：注册类型/方法/字段到类型注册表 */
    if (!GTypeRegistry->RegisterFromDeserializer(*GDeserializer))
    {
        const TArray<FString>& RegErrors = GTypeRegistry->GetErrors();
        for (const FString& Err : RegErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[TypeRegistry] %s"), *Err));
        }
        return false;
    }

    /* 第 3 步：设置解释器的 IR 代码段 */
    GInterpreter->SetIrCodeSection(&GDeserializer->GetIrCodeSection());

    /* 第 4 步：验证 AOT 签名兼容性 */
    uint64_t DllSignature = GDeserializer->GetAotSignatureHash();
    if (DllSignature != 0)
    {
        /* TODO: 与当前 AOT 签名进行兼容性校验 */
        UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: DLL AOT signature hash = 0x%016llX"), DllSignature);
    }

    LoadedDllPath = DllPath;
    bDllLoaded = true;

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: Loaded hot update DLL: %s"), *DllPath);
    UE_LOG(LogTemp, Log, TEXT("  Types: %d, Methods: %d, Fields: %d"),
        GTypeRegistry->GetTypeDefCount(),
        GTypeRegistry->GetMethodDefCount(),
        GTypeRegistry->GetFieldDefCount());

    return true;
}

/**
 * 卸载当前加载的热更新 DLL
 */
void FIr2CppRuntimeModule::UnloadHotUpdateDll()
{
    if (!bDllLoaded)
    {
        return;
    }

    /* 清理解释器引用 */
    GInterpreter->SetIrCodeSection(nullptr);
    GInterpreter->SetDeserializer(nullptr);

    /* 清空类型注册表 */
    GTypeRegistry->Reset();

    /* 重置反序列化器 */
    GDeserializer->Reset();

    /* 执行垃圾回收 */
    GMemoryManager->CollectGarbage();

    LoadedDllPath.Empty();
    bDllLoaded = false;

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: Unloaded hot update DLL"));
}

/**
 * 调用热更新方法
 * @param MethodName 方法名
 * @param RetValue 返回值存储位置
 * @param Args 参数数组
 * @param ArgCount 参数数量
 * @return true 表示调用成功
 */
bool FIr2CppRuntimeModule::InvokeMethod(const FString& MethodName, void* RetValue, void** Args, int32_t ArgCount)
{
    RuntimeErrors.Reset();

    if (!bDllLoaded)
    {
        RuntimeErrors.Add(TEXT("No hot update DLL loaded"));
        return false;
    }

    /* 在类型注册表中查找方法 */
    const FIrRuntimeMethodInfo* MethodInfo = GTypeRegistry->FindMethodInfoByName(MethodName);
    if (MethodInfo == nullptr)
    {
        RuntimeErrors.Add(FString::Printf(TEXT("Method not found: %s"), *MethodName));
        return false;
    }

    /* 将 void* 参数转换为 FIrRuntimeValue 数组 */
    TArray<FIrRuntimeValue> IrArgs;
    IrArgs.SetNum(ArgCount);
    for (int32_t i = 0; i < ArgCount; ++i)
    {
        IrArgs[i].Ptr = (Args != nullptr && Args[i] != nullptr) ? Args[i] : nullptr;
    }

    /* 调用解释器执行 */
    FIrRuntimeValue IrRetValue;
    if (!GInterpreter->Execute(MethodInfo->MethodDefIndex, &IrRetValue, IrArgs.GetData(), ArgCount))
    {
        const TArray<FString>& ExecErrors = GInterpreter->GetErrors();
        for (const FString& Err : ExecErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[Interpreter] %s"), *Err));
        }
        return false;
    }

    /* 将返回值写回 */
    if (RetValue != nullptr)
    {
        FMemory::Memcpy(RetValue, &IrRetValue, sizeof(FIrRuntimeValue));
    }

    return true;
}

/**
 * 检查是否已加载热更新 DLL
 */
bool FIr2CppRuntimeModule::IsDllLoaded() const
{
    return bDllLoaded;
}

/**
 * 获取加载的 DLL 文件路径
 */
const FString& FIr2CppRuntimeModule::GetLoadedDllPath() const
{
    return LoadedDllPath;
}

/**
 * 获取运行时错误日志
 */
const TArray<FString>& FIr2CppRuntimeModule::GetRuntimeErrors() const
{
    return RuntimeErrors;
}

/**
 * 加载差分补丁 DLL
 * 通过热更新管理器加载补丁，自动更新 DHE 执行模式
 */
bool FIr2CppRuntimeModule::LoadPatchDll(const FString& PatchDllPath)
{
    RuntimeErrors.Reset();

    if (HotUpdateManager == nullptr || !HotUpdateManager->IsInitialized())
    {
        RuntimeErrors.Add(TEXT("LoadPatchDll: 热更新管理器未初始化"));
        return false;
    }

    if (!HotUpdateManager->LoadPatchDll(PatchDllPath))
    {
        const TArray<FString>& HuErrors = HotUpdateManager->GetErrors();
        for (const FString& Err : HuErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[HotUpdate] %s"), *Err));
        }
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 补丁加载成功，路径=%s"), *PatchDllPath);
    return true;
}

/**
 * 卸载差分补丁 DLL
 * 通过热更新管理器卸载补丁，自动失效 DHE 缓存
 */
bool FIr2CppRuntimeModule::UnloadPatchDll(const FString& PatchDllPath)
{
    RuntimeErrors.Reset();

    if (HotUpdateManager == nullptr || !HotUpdateManager->IsInitialized())
    {
        RuntimeErrors.Add(TEXT("UnloadPatchDll: 热更新管理器未初始化"));
        return false;
    }

    if (!HotUpdateManager->UnloadPatchDll(PatchDllPath))
    {
        const TArray<FString>& HuErrors = HotUpdateManager->GetErrors();
        for (const FString& Err : HuErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[HotUpdate] %s"), *Err));
        }
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 补丁卸载成功，路径=%s"), *PatchDllPath);
    return true;
}

/**
 * 压入补丁到补丁栈
 * 支持多层补丁叠加
 */
bool FIr2CppRuntimeModule::PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath, uint64_t BaselineVersion)
{
    RuntimeErrors.Reset();

    if (HotUpdateManager == nullptr || !HotUpdateManager->IsInitialized())
    {
        RuntimeErrors.Add(TEXT("PushPatchDll: 热更新管理器未初始化"));
        return false;
    }

    if (!HotUpdateManager->PushPatchDll(PatchVersion, PatchDllPath, BaselineVersion))
    {
        const TArray<FString>& HuErrors = HotUpdateManager->GetErrors();
        for (const FString& Err : HuErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[HotUpdate] %s"), *Err));
        }
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 补丁压入成功，版本=%llu，路径=%s"), PatchVersion, *PatchDllPath);
    return true;
}

/**
 * 弹出栈顶补丁
 */
bool FIr2CppRuntimeModule::PopPatchDll()
{
    RuntimeErrors.Reset();

    if (HotUpdateManager == nullptr || !HotUpdateManager->IsInitialized())
    {
        RuntimeErrors.Add(TEXT("PopPatchDll: 热更新管理器未初始化"));
        return false;
    }

    if (!HotUpdateManager->PopPatchDll())
    {
        const TArray<FString>& HuErrors = HotUpdateManager->GetErrors();
        for (const FString& Err : HuErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[HotUpdate] %s"), *Err));
        }
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 补丁弹出成功"));
    return true;
}

/**
 * 回滚到指定版本
 */
bool FIr2CppRuntimeModule::PopToVersion(uint64_t TargetVersion)
{
    RuntimeErrors.Reset();

    if (HotUpdateManager == nullptr || !HotUpdateManager->IsInitialized())
    {
        RuntimeErrors.Add(TEXT("PopToVersion: 热更新管理器未初始化"));
        return false;
    }

    if (!HotUpdateManager->PopToVersion(TargetVersion))
    {
        const TArray<FString>& HuErrors = HotUpdateManager->GetErrors();
        for (const FString& Err : HuErrors)
        {
            RuntimeErrors.Add(FString::Printf(TEXT("[HotUpdate] %s"), *Err));
        }
        return false;
    }

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 回滚到版本 %llu 成功"), TargetVersion);
    return true;
}

/** 获取热更新管理器引用 */
FIrHotUpdateManager* FIr2CppRuntimeModule::GetHotUpdateManager() const
{
    return HotUpdateManager;
}

/** 获取 AOT 类型注册器引用 */
FIrAotTypeRegistrar* FIr2CppRuntimeModule::GetAotTypeRegistrar() const
{
    return AotTypeRegistrar;
}

/** 获取类型注册表引用 */
FIrTypeRegistry* FIr2CppRuntimeModule::GetTypeRegistry() const
{
    return GTypeRegistry;
}

/** 获取解释器引用 */
FIrInterpreter* FIr2CppRuntimeModule::GetInterpreter() const
{
    return GInterpreter;
}

#undef LOCTEXT_NAMESPACE
