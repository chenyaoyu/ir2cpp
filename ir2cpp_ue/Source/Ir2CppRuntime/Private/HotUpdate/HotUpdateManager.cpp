#include "HotUpdate/HotUpdateManager.h"
#include "HotUpdate/PatchLoader.h"
#include "HotUpdate/PatchStack.h"
#include "Dhe/DheEngine.h"
#include "IrTypeRegistry.h"
#include "IrDeserializer.h"
#include "IrInterpreter.h"
#include "IrDllFormat.h"
#include "Misc/Paths.h"

// ========================================================================
// FIrHotUpdateManager 实现
// ========================================================================

/** 构造函数 */
FIrHotUpdateManager::FIrHotUpdateManager()
    : PatchLoaderPtr(nullptr)
    , PatchStackPtr(nullptr)
    , DheEnginePtr(nullptr)
    , TypeRegistry(nullptr)
    , Deserializer(nullptr)
    , Interpreter(nullptr)
    , bInitialized(false)
{
}

/** 析构函数 */
FIrHotUpdateManager::~FIrHotUpdateManager()
{
    Shutdown();
}

/**
 * 初始化热更新管理器
 * 创建 PatchLoader、PatchStack、DheEngine 实例
 */
bool FIrHotUpdateManager::Initialize(FIrTypeRegistry* InTypeRegistry,
    FIrDeserializer* InDeserializer,
    FIrInterpreter* InInterpreter)
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (bInitialized)
    {
        UE_LOG(LogTemp, Warning, TEXT("HotUpdateManager: 已初始化，跳过重复初始化"));
        return true;
    }

    /* 验证输入参数 */
    if (InTypeRegistry == nullptr)
    {
        Errors.Add(TEXT("Initialize: 类型注册表为空"));
        return false;
    }

    if (InDeserializer == nullptr)
    {
        Errors.Add(TEXT("Initialize: 反序列化器为空"));
        return false;
    }

    if (InInterpreter == nullptr)
    {
        Errors.Add(TEXT("Initialize: 解释器为空"));
        return false;
    }

    /* 保存外部引用 */
    TypeRegistry = InTypeRegistry;
    Deserializer = InDeserializer;
    Interpreter = InInterpreter;

    /* 创建补丁加载器 */
    PatchLoaderPtr = new FIrPatchLoader();
    PatchLoaderPtr->SetTypeRegistry(TypeRegistry);
    PatchLoaderPtr->SetDeserializer(Deserializer);

    /* 创建补丁栈 */
    PatchStackPtr = new FIrPatchStack();

    /* 创建 DHE 引擎 */
    DheEnginePtr = new FIrDheEngine();
    DheEnginePtr->SetTypeRegistry(TypeRegistry);

    bInitialized = true;

    UE_LOG(LogTemp, Log, TEXT("HotUpdateManager: 初始化成功"));

    return true;
}

/** 关闭热更新管理器，释放所有资源 */
void FIrHotUpdateManager::Shutdown()
{
    FScopeLock Lock(&ManagerLock);

    if (!bInitialized)
    {
        return;
    }

    /* 按逆序释放组件 */
    if (DheEnginePtr != nullptr)
    {
        delete DheEnginePtr;
        DheEnginePtr = nullptr;
    }

    if (PatchStackPtr != nullptr)
    {
        delete PatchStackPtr;
        PatchStackPtr = nullptr;
    }

    if (PatchLoaderPtr != nullptr)
    {
        delete PatchLoaderPtr;
        PatchLoaderPtr = nullptr;
    }

    TypeRegistry = nullptr;
    Deserializer = nullptr;
    Interpreter = nullptr;
    bInitialized = false;

    UE_LOG(LogTemp, Log, TEXT("HotUpdateManager: 已关闭"));
}

/**
 * 加载补丁 DLL
 * 反序列化 DLL -> 注册类型 -> 更新解释器 -> 通知 DHE
 */
bool FIrHotUpdateManager::LoadPatchDll(const FString& PatchDllPath)
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (!bInitialized)
    {
        Errors.Add(TEXT("LoadPatchDll: 热更新管理器未初始化"));
        return false;
    }

    /* 第 1 步：通过补丁加载器加载补丁（显式传递 BaselineVersion=0，表示无基线版本约束） */
    if (!PatchLoaderPtr->LoadPatch(PatchDllPath, 0))
    {
        const TArray<FString>& LoadErrors = PatchLoaderPtr->GetErrors();
        for (const FString& Err : LoadErrors)
        {
            Errors.Add(FString::Printf(TEXT("[PatchLoader] %s"), *Err));
        }
        return false;
    }

    /* 第 2 步：更新解释器的 IR 代码段引用 */
    if (Interpreter != nullptr && Deserializer != nullptr)
    {
        Interpreter->SetIrCodeSection(&Deserializer->GetIrCodeSection());
    }

    /* 第 3 步：获取变更方法并通知 DHE 引擎 */
    FString PatchName = FPaths::GetBaseFilename(PatchDllPath);
    TArray<FIrRuntimeMethodInfo*> ChangedMethods = PatchLoaderPtr->GetPatchChangedMethods(PatchDllPath);

    if (ChangedMethods.Num() > 0 && DheEnginePtr != nullptr)
    {
        /* 收集变更方法的方法定义索引 */
        TArray<int32_t> ChangedMethodIndices;
        for (FIrRuntimeMethodInfo* Method : ChangedMethods)
        {
            if (Method != nullptr)
            {
                ChangedMethodIndices.Add(Method->MethodDefIndex);
            }
        }

        /* 批量更新 DHE 执行模式为 Interpreter */
        DheEnginePtr->BatchUpdateExecMode(ChangedMethodIndices, EIrMethodExecMode::Interpreter);
    }

    UE_LOG(LogTemp, Log,
        TEXT("HotUpdateManager: 补丁加载成功，路径=%s，变更方法数=%d"),
        *PatchDllPath, ChangedMethods.Num());

    return true;
}

/**
 * 卸载补丁 DLL
 * 获取恢复方法 -> 卸载补丁 -> 失效 DHE 缓存 -> 清理
 */
bool FIrHotUpdateManager::UnloadPatchDll(const FString& PatchDllPath)
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (!bInitialized)
    {
        Errors.Add(TEXT("UnloadPatchDll: 热更新管理器未初始化"));
        return false;
    }

    /* 第 1 步：获取恢复方法列表（在卸载前获取，卸载后数据不可用） */
    TArray<FIrRuntimeMethodInfo*> RestoredMethods = PatchLoaderPtr->GetPatchRestoredMethods(PatchDllPath);

    /* 收集恢复方法的方法定义索引 */
    TArray<int32_t> RestoredMethodIndices;
    for (FIrRuntimeMethodInfo* Method : RestoredMethods)
    {
        if (Method != nullptr)
        {
            RestoredMethodIndices.Add(Method->MethodDefIndex);
        }
    }

    /* 第 2 步：卸载补丁 */
    if (!PatchLoaderPtr->UnloadPatch(PatchDllPath))
    {
        const TArray<FString>& UnloadErrors = PatchLoaderPtr->GetErrors();
        for (const FString& Err : UnloadErrors)
        {
            Errors.Add(FString::Printf(TEXT("[PatchLoader] %s"), *Err));
        }
        return false;
    }

    /* 第 3 步：失效 DHE 缓存（让下次 DecideExecMode 重新决策） */
    if (RestoredMethodIndices.Num() > 0 && DheEnginePtr != nullptr)
    {
        DheEnginePtr->InvalidateExecModeCache(RestoredMethodIndices);
    }

    UE_LOG(LogTemp, Log,
        TEXT("HotUpdateManager: 补丁卸载成功，路径=%s，恢复方法数=%d"),
        *PatchDllPath, RestoredMethodIndices.Num());

    return true;
}

/**
 * 压入补丁 DLL 到栈
 * 压入栈 -> 加载补丁 -> 更新 DHE
 */
bool FIrHotUpdateManager::PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath,
    uint64_t BaselineVersion)
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (!bInitialized)
    {
        Errors.Add(TEXT("PushPatchDll: 热更新管理器未初始化"));
        return false;
    }

    /* 第 1 步：压入补丁栈（内部会调用 PatchLoader.LoadPatch） */
    if (!PatchStackPtr->PushPatch(PatchVersion, PatchDllPath, BaselineVersion, PatchLoaderPtr))
    {
        Errors.Add(FString::Printf(TEXT("PushPatchDll: 压入补丁栈失败，路径=%s"), *PatchDllPath));
        return false;
    }

    /* 第 2 步：更新解释器的 IR 代码段引用 */
    if (Interpreter != nullptr && Deserializer != nullptr)
    {
        Interpreter->SetIrCodeSection(&Deserializer->GetIrCodeSection());
    }

    /* 第 3 步：获取变更方法并通知 DHE 引擎 */
    TArray<FIrRuntimeMethodInfo*> ChangedMethods = PatchLoaderPtr->GetPatchChangedMethods(PatchDllPath);

    if (ChangedMethods.Num() > 0 && DheEnginePtr != nullptr)
    {
        TArray<int32_t> ChangedMethodIndices;
        for (FIrRuntimeMethodInfo* Method : ChangedMethods)
        {
            if (Method != nullptr)
            {
                ChangedMethodIndices.Add(Method->MethodDefIndex);
            }
        }

        DheEnginePtr->BatchUpdateExecMode(ChangedMethodIndices, EIrMethodExecMode::Interpreter);
    }

    UE_LOG(LogTemp, Log,
        TEXT("HotUpdateManager: 补丁压入成功，版本=%llu，路径=%s，变更方法数=%d"),
        PatchVersion, *PatchDllPath, ChangedMethods.Num());

    return true;
}

/**
 * 弹出栈顶补丁 DLL
 * 获取栈顶恢复方法 -> 弹出栈 -> 失效 DHE 缓存
 */
bool FIrHotUpdateManager::PopPatchDll()
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (!bInitialized)
    {
        Errors.Add(TEXT("PopPatchDll: 热更新管理器未初始化"));
        return false;
    }

    /* 第 1 步：获取补丁链，确定栈顶补丁 */
    TArray<FPatchChainInfo> PatchChain = PatchStackPtr->GetPatchChain();
    if (PatchChain.Num() == 0)
    {
        Errors.Add(TEXT("PopPatchDll: 补丁栈为空"));
        return false;
    }

    /* 第 2 步：获取栈顶补丁的恢复方法（在弹出前获取） */
    const FPatchChainInfo& TopPatch = PatchChain[PatchChain.Num() - 1];
    FString TopPatchName = TopPatch.PatchDllPath;
    TArray<FIrRuntimeMethodInfo*> RestoredMethods = PatchLoaderPtr->GetPatchRestoredMethods(TopPatchName);

    /* 收集恢复方法的方法定义索引 */
    TArray<int32_t> RestoredMethodIndices;
    for (FIrRuntimeMethodInfo* Method : RestoredMethods)
    {
        if (Method != nullptr)
        {
            RestoredMethodIndices.Add(Method->MethodDefIndex);
        }
    }

    /* 第 3 步：弹出补丁栈（内部会调用 PatchLoader.UnloadPatch） */
    if (!PatchStackPtr->PopPatch(PatchLoaderPtr))
    {
        Errors.Add(TEXT("PopPatchDll: 弹出补丁栈失败"));
        return false;
    }

    /* 第 4 步：失效 DHE 缓存 */
    if (RestoredMethodIndices.Num() > 0 && DheEnginePtr != nullptr)
    {
        DheEnginePtr->InvalidateExecModeCache(RestoredMethodIndices);
    }

    UE_LOG(LogTemp, Log,
        TEXT("HotUpdateManager: 补丁弹出成功，路径=%s，恢复方法数=%d"),
        *TopPatchName, RestoredMethodIndices.Num());

    return true;
}

/**
 * 回滚到指定版本
 * 确定回滚范围 -> 收集恢复方法 -> 弹出到版本 -> 失效 DHE 缓存
 */
bool FIrHotUpdateManager::PopToVersion(uint64_t TargetVersion)
{
    FScopeLock Lock(&ManagerLock);
    Errors.Reset();

    if (!bInitialized)
    {
        Errors.Add(TEXT("PopToVersion: 热更新管理器未初始化"));
        return false;
    }

    /* 第 1 步：获取补丁链，确定回滚范围 */
    TArray<FPatchChainInfo> PatchChain = PatchStackPtr->GetPatchChain();

    /* 查找目标版本在链中的位置 */
    int32_t TargetIndex = -1;
    if (TargetVersion != 0)
    {
        for (int32_t i = 0; i < PatchChain.Num(); ++i)
        {
            if (PatchChain[i].PatchVersion == TargetVersion)
            {
                TargetIndex = i;
                break;
            }
        }

        /* 目标版本未找到时直接返回失败 */
        if (TargetIndex < 0)
        {
            Errors.Add(FString::Printf(TEXT("PopToVersion: 目标版本 %llu 未在补丁链中找到"), TargetVersion));
            return false;
        }
    }

    /* 第 2 步：收集将被回滚的补丁的恢复方法 */
    int32_t StartIndex = (TargetVersion == 0) ? 0 : (TargetIndex + 1);
    TArray<int32_t> AllRestoredMethodIndices;

    for (int32_t i = StartIndex; i < PatchChain.Num(); ++i)
    {
        FString PatchPath = PatchChain[i].PatchDllPath;
        TArray<FIrRuntimeMethodInfo*> PatchRestored = PatchLoaderPtr->GetPatchRestoredMethods(PatchPath);

        for (FIrRuntimeMethodInfo* Method : PatchRestored)
        {
            if (Method != nullptr)
            {
                /* 使用 AddUnique 避免重复（性能优化建议用 TSet，当前保持简单） */
                AllRestoredMethodIndices.AddUnique(Method->MethodDefIndex);
            }
        }
    }

    /* 第 3 步：执行补丁栈回滚 */
    if (!PatchStackPtr->PopToVersion(TargetVersion, PatchLoaderPtr))
    {
        Errors.Add(FString::Printf(TEXT("PopToVersion: 回滚到版本 %llu 失败"), TargetVersion));
        return false;
    }

    /* 第 4 步：失效 DHE 缓存 */
    if (AllRestoredMethodIndices.Num() > 0 && DheEnginePtr != nullptr)
    {
        DheEnginePtr->InvalidateExecModeCache(AllRestoredMethodIndices);
    }

    UE_LOG(LogTemp, Log,
        TEXT("HotUpdateManager: 回滚到版本 %llu 成功，恢复方法数=%d"),
        TargetVersion, AllRestoredMethodIndices.Num());

    return true;
}

/** 检查是否已初始化 */
bool FIrHotUpdateManager::IsInitialized() const
{
    return bInitialized;
}

/** 获取补丁加载器引用 */
FIrPatchLoader* FIrHotUpdateManager::GetPatchLoader() const
{
    return PatchLoaderPtr;
}

/** 获取补丁栈引用 */
FIrPatchStack* FIrHotUpdateManager::GetPatchStack() const
{
    return PatchStackPtr;
}

/** 获取 DHE 引擎引用 */
FIrDheEngine* FIrHotUpdateManager::GetDheEngine() const
{
    return DheEnginePtr;
}

/** 获取错误信息列表 */
const TArray<FString>& FIrHotUpdateManager::GetErrors() const
{
    return Errors;
}
