#include "Ir2CppRuntimeImpl.h"
#include "Interpreter/Interpreter.h"
#include "Bridge/ReflectionBridge.h"
#include "GC/GCIntegration.h"
#include "HotUpdate/HotUpdateManager.h"
#include "Metadata/MetadataTypes.h"
#include "Metadata/TypeRegistry.h"
#include "Metadata/MethodRegistry.h"
#include "Metadata/FieldRegistry.h"
#include "Reflection/ReflectionRegistry.h"
#include "Reflection/ReflectionMetadataGenerator.h"
#include "Reflection/IrReflection.h"

/** 构造函数 */
FIr2CppRuntimeImpl::FIr2CppRuntimeImpl()
    : ReflectionBridge(nullptr)
    , GCIntegration(nullptr)
    , HotUpdateManager(nullptr)
    , MetadataContext(nullptr)
    , ReflectionRegistryPtr(nullptr)
    , MetadataGenerator(nullptr)
    , bInitialized(false)
{
}

/** 析构函数 */
FIr2CppRuntimeImpl::~FIr2CppRuntimeImpl()
{
    if (bInitialized)
    {
        Shutdown();
    }
}

/** 初始化运行时 */
bool FIr2CppRuntimeImpl::Initialize()
{
    FIrScopeLock Lock(RuntimeLock);
    if (bInitialized)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 运行时已经初始化，跳过重复初始化 "));
        return true;
    }

    /* 修复 P0-4：移除重复创建 TypeRegistry/MethodRegistry/FieldRegistry/Interpreter/MetadataContext 的代码
     *  这些组件由 HotUpdateManager 统一创建和拥有，Ir2CppRuntimeImpl 通过 getter 接口访问
     *  避免双重所有权导致的数据不同步和释放冲突 */

    // 创建反射桥接
    ReflectionBridge = new FIrReflectionBridge();
    if (!ReflectionBridge)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 创建反射桥接失败 "));
        Shutdown();
        return false;
    }
    if (!ReflectionBridge->Initialize())
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 反射桥接初始化失败 "));
        Shutdown();
        return false;
    }

    // 创建 GC 集成
    GCIntegration = new FIrGCIntegration();
    if (!GCIntegration)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 创建 GC 集成失败 "));
        Shutdown();
        return false;
    }
    if (!GCIntegration->Initialize())
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: GC 集成初始化失败 "));
        Shutdown();
        return false;
    }

    // 创建热更新管理器（拥有类型/方法/字段注册表、解释器等核心组件）
    HotUpdateManager = new FIrHotUpdateManager();
    if (!HotUpdateManager)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 创建热更新管理器失败 "));
        Shutdown();
        return false;
    }
    if (!HotUpdateManager->Initialize())
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 热更新管理器初始化失败 "));
        Shutdown();
        return false;
    }

    // 创建反射注册表
    ReflectionRegistryPtr = new FIrReflectionRegistry();
    if (!ReflectionRegistryPtr)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 创建反射注册表失败 "));
        Shutdown();
        return false;
    }

    // 创建反射元数据生成器
    MetadataGenerator = new FIrReflectionMetadataGenerator();
    if (!MetadataGenerator)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 创建反射元数据生成器失败 "));
        Shutdown();
        return false;
    }
    MetadataGenerator->SetReflectionRegistry(ReflectionRegistryPtr);
    /* 修复 P0-4：解释器由 HotUpdateManager 拥有，通过 getter 接口获取 */
    MetadataGenerator->SetInterpreter(HotUpdateManager->GetInterpreter());

    bInitialized = true;
    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 运行时初始化完成 "));
    return true;
}

/** 关闭运行时 */
void FIr2CppRuntimeImpl::Shutdown()
{
    FIrScopeLock Lock(RuntimeLock);
    if (!bInitialized)
    {
        return;
    }

    // 按创建的反序关闭和释放子模块

    // 释放反射元数据生成器
    if (MetadataGenerator)
    {
        MetadataGenerator->ClearCache();
        delete MetadataGenerator;
        MetadataGenerator = nullptr;
    }

    // 释放反射注册表（TSharedPtr自动管理句柄内存，Clear后引用释放即销毁）
    if (ReflectionRegistryPtr)
    {
        ReflectionRegistryPtr->Clear();
        delete ReflectionRegistryPtr;
        ReflectionRegistryPtr = nullptr;
    }

    if (HotUpdateManager)
    {
        HotUpdateManager->Shutdown();
        delete HotUpdateManager;
        HotUpdateManager = nullptr;
    }

    if (GCIntegration)
    {
        GCIntegration->Shutdown();
        delete GCIntegration;
        GCIntegration = nullptr;
    }

    if (ReflectionBridge)
    {
        ReflectionBridge->Shutdown();
        delete ReflectionBridge;
        ReflectionBridge = nullptr;
    }

    /* 修复 P0-4：移除释放 Interpreter/FieldRegistry/MethodRegistry/TypeRegistry/MetadataContext 的代码
     *  这些组件由 HotUpdateManager 统一拥有和释放，Ir2CppRuntimeImpl 不再持有所有权
     *  MetadataContext 成员仅缓存指针，实际对象由 HotUpdateManager 按模块管理，无需在此释放 */
    MetadataContext = nullptr;

    bInitialized = false;
    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 运行时已关闭 "));
}

/** 加载热更新 DLL（从文件路径） */
bool FIr2CppRuntimeImpl::LoadHotUpdateDll(const FString& DllPath)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!bInitialized)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 运行时未初始化，无法加载 DLL "));
        return false;
    }

    if (!HotUpdateManager)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 热更新管理器无效 "));
        return false;
    }

    EIrDllLoadResult Result = HotUpdateManager->LoadDll(DllPath);
    if (Result == EIrDllLoadResult::Success)
    {
        UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 热更新 DLL 加载成功: %s "), *DllPath);

        // 加载成功后自动注册反射元数据
        if (MetadataGenerator)
        {
            // 从DLL路径提取模块名
            FString ModuleName = FPaths::GetBaseFilename(DllPath);
            /* 修复 P0-4：从 HotUpdateManager 获取刚加载模块的 MetadataContext
             *  MetadataContext 由 HotUpdateManager 按模块管理，Ir2CppRuntimeImpl 仅缓存指针 */
            FIrMetadataContext* ModuleMetadata = HotUpdateManager->GetModuleMetadata(ModuleName);
            if (ModuleMetadata)
            {
                MetadataContext = ModuleMetadata;
                MetadataGenerator->GenerateAssemblyMetadata(ModuleName, ModuleMetadata);
                MetadataGenerator->CacheReflectionData();
                UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 反射元数据已自动注册: %s "), *ModuleName);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 未找到模块元数据，跳过反射注册: %s "), *ModuleName);
            }
        }

        return true;
    }

    UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 热更新 DLL 加载失败: %s, 原因: %d "), *DllPath, static_cast<int32>(Result));
    return false;
}

/** 卸载热更新 DLL（按模块名） */
bool FIr2CppRuntimeImpl::UnloadHotUpdateDll(const FString& ModuleName)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!bInitialized)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 运行时未初始化，无法卸载 DLL "));
        return false;
    }

    if (!HotUpdateManager)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 热更新管理器无效 "));
        return false;
    }

    /* 架构师审查 P2 修复：卸载前检查 MetadataContext 是否指向待卸载模块
     *  如果是，则置空缓存指针，避免卸载后变成悬空指针
     *  必须在 UnloadDll 调用前检查，因为卸载后 GetModuleMetadata 会返回 nullptr */
    if (MetadataContext && MetadataContext == HotUpdateManager->GetModuleMetadata(ModuleName))
    {
        MetadataContext = nullptr;
    }

    bool bResult = HotUpdateManager->UnloadDll(ModuleName);
    if (bResult)
    {
        // 卸载成功后注销反射元数据
        if (ReflectionRegistryPtr)
        {
            ReflectionRegistryPtr->UnregisterAssembly(ModuleName);
            UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 反射元数据已注销: %s "), *ModuleName);
        }

        UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 热更新 DLL 卸载成功: %s "), *ModuleName);
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 热更新 DLL 卸载失败: %s "), *ModuleName);
    }
    return bResult;
}

/** 获取已加载的热更新模块列表 */
TArray<FString> FIr2CppRuntimeImpl::GetLoadedModules() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RuntimeLock));
    if (!HotUpdateManager)
    {
        return TArray<FString>();
    }
    return HotUpdateManager->GetLoadedModules();
}

/** 按类型名查找类型定义 */
FIrTypeDef* FIr2CppRuntimeImpl::FindType(const FString& TypeName)
{
    FIrScopeLock Lock(RuntimeLock);
    /* 修复 P0-4：通过 HotUpdateManager 访问 TypeRegistry，避免使用已移除的成员变量 */
    FIrTypeRegistry* TypeRegistry = HotUpdateManager ? HotUpdateManager->GetTypeRegistry() : nullptr;
    if (!TypeRegistry)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 类型注册表无效，无法查找类型 "));
        return nullptr;
    }
    return TypeRegistry->FindByName(TypeName);
}

/** 按方法名查找方法定义 */
FIrMethodDef* FIr2CppRuntimeImpl::FindMethod(const FString& MethodName)
{
    FIrScopeLock Lock(RuntimeLock);
    /* 修复 P0-4：通过 HotUpdateManager 访问 MethodRegistry，避免使用已移除的成员变量 */
    FIrMethodRegistry* MethodRegistry = HotUpdateManager ? HotUpdateManager->GetMethodRegistry() : nullptr;
    if (!MethodRegistry)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 方法注册表无效，无法查找方法 "));
        return nullptr;
    }
    return MethodRegistry->FindByName(MethodName);
}

/** 调用热更新方法（按方法定义） */
bool FIr2CppRuntimeImpl::InvokeMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!bInitialized)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 运行时未初始化，无法调用方法 "));
        return false;
    }

    if (!Method)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 方法定义为空，无法调用 "));
        return false;
    }

    /* 修复 P0-4：通过 HotUpdateManager 访问 Interpreter，避免使用已移除的成员变量 */
    FIrInterpreter* Interpreter = HotUpdateManager ? HotUpdateManager->GetInterpreter() : nullptr;
    if (!Interpreter)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: IR 解释器无效，无法调用方法 "));
        return false;
    }

    EIrExecResult Result = Interpreter->Execute(Method, Args, ArgCount, RetValue);
    if (Result == EIrExecResult::Success)
    {
        return true;
    }

    UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 方法调用失败: %s, 执行结果: %d "), *Method->Name, static_cast<int32>(Result));
    return false;
}

/** 调用热更新方法（按方法名） */
bool FIr2CppRuntimeImpl::InvokeMethodByName(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue)
{
    FIrScopeLock Lock(RuntimeLock);
    FIrMethodDef* Method = FindMethod(MethodName);
    if (!Method)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 未找到方法: %s "), *MethodName);
        return false;
    }
    return InvokeMethod(Method, Args, ArgCount, RetValue);
}

/** 创建热更新对象实例 */
UIrObject* FIr2CppRuntimeImpl::CreateInstance(const FString& TypeName)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!bInitialized)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 运行时未初始化，无法创建实例 "));
        return nullptr;
    }

    // 查找类型定义
    FIrTypeDef* TypeDef = FindType(TypeName);
    if (!TypeDef)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 未找到类型: %s "), *TypeName);
        return nullptr;
    }

    // 确保类型已初始化（懒加载）
    TypeDef->Initialize();

    // 通过 GC 集成分配对象内存
    if (!GCIntegration)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: GC 集成无效，无法分配对象 "));
        return nullptr;
    }

    UIrObject* Instance = GCIntegration->AllocateObject(TypeDef->Size, TypeDef);
    if (!Instance)
    {
        UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 分配对象内存失败: %s "), *TypeName);
        return nullptr;
    }

    // 初始化对象头部
    Instance->TypeId = TypeDef->TypeId;
    Instance->VTable = &TypeDef->VTable;
    Instance->UeObject = nullptr;
    // FieldsData 指向对象头之后的字段数据区域
    Instance->FieldsData = reinterpret_cast<uint8*>(Instance) + sizeof(UIrObject);

    // 将对象注册到 GC 追踪系统
    GCIntegration->TrackObject(Instance);

    UE_LOG(LogTemp, Log, TEXT("Ir2CppRuntime: 创建热更新对象实例成功: %s "), *TypeName);
    return Instance;
}

/** 获取运行时版本号 */
FString FIr2CppRuntimeImpl::GetVersion() const
{
    return TEXT("1.0.0");
}

/** 获取反射注册表 */
FIrReflectionRegistry* FIr2CppRuntimeImpl::GetReflectionRegistry()
{
    FIrScopeLock Lock(RuntimeLock);
    return ReflectionRegistryPtr;
}

/** 按类型名查找类型句柄（反射便捷方法） */
FIrTypeHandle* FIr2CppRuntimeImpl::FindTypeHandle(const FString& TypeName)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!ReflectionRegistryPtr)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 反射注册表无效，无法查找类型句柄 "));
        return nullptr;
    }
    return ReflectionRegistryPtr->FindTypeByName(TypeName);
}

/** 按类型名和方法名查找方法句柄（反射便捷方法） */
FIrMethodHandle* FIr2CppRuntimeImpl::FindMethodHandle(const FString& TypeName, const FString& MethodName)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!ReflectionRegistryPtr)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 反射注册表无效，无法查找方法句柄 "));
        return nullptr;
    }
    return ReflectionRegistryPtr->FindMethodByName(TypeName, MethodName);
}

/** 按类型名和字段名查找字段句柄（反射便捷方法） */
FIrFieldHandle* FIr2CppRuntimeImpl::FindFieldHandle(const FString& TypeName, const FString& FieldName)
{
    FIrScopeLock Lock(RuntimeLock);
    if (!ReflectionRegistryPtr)
    {
        UE_LOG(LogTemp, Warning, TEXT("Ir2CppRuntime: 反射注册表无效，无法查找字段句柄 "));
        return nullptr;
    }
    return ReflectionRegistryPtr->FindFieldByName(TypeName, FieldName);
}
