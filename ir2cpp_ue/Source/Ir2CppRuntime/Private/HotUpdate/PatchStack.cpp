#include "HotUpdate/PatchStack.h"
#include "HotUpdate/PatchLoader.h"

// ========================================================================
// FIrPatchStack 实现
// ========================================================================

/** 构造函数 */
FIrPatchStack::FIrPatchStack()
{
}

/** 析构函数 */
FIrPatchStack::~FIrPatchStack()
{
    FScopeLock Lock(&StackLock);
    PatchStack.Empty();
}

/**
 * 压入补丁到栈顶
 * 验证基线版本与当前栈顶版本匹配
 */
bool FIrPatchStack::PushPatch(uint64_t PatchVersion, const FString& PatchDllPath,
    uint64_t BaselineVersion, FIrPatchLoader* InPatchLoader)
{
    FScopeLock Lock(&StackLock);

    /* 检查补丁加载器 */
    if (InPatchLoader == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("PatchStack::PushPatch: 补丁加载器为空"));
        return false;
    }

    /* 验证基线版本 */
    if (PatchStack.Num() > 0)
    {
        /* 栈非空时，基线版本必须等于当前栈顶版本 */
        const FPatchStackEntry& TopEntry = PatchStack.Last();
        if (BaselineVersion != TopEntry.PatchVersion)
        {
            UE_LOG(LogTemp, Error,
                TEXT("PatchStack::PushPatch: 基线版本不匹配，期望=%llu，实际=%llu"),
                TopEntry.PatchVersion, BaselineVersion);
            return false;
        }
    }
    else
    {
        /* 栈为空时，基线版本必须为 0（表示基于原始基线） */
        if (BaselineVersion != 0)
        {
            UE_LOG(LogTemp, Error,
                TEXT("PatchStack::PushPatch: 栈为空时基线版本必须为 0，实际=%llu"),
                BaselineVersion);
            return false;
        }
    }

    /* 通过补丁加载器加载补丁 */
    if (!InPatchLoader->LoadPatch(PatchDllPath, BaselineVersion))
    {
        UE_LOG(LogTemp, Error, TEXT("PatchStack::PushPatch: 加载补丁失败，路径=%s"), *PatchDllPath);
        return false;
    }

    /* 添加到栈顶 */
    FPatchStackEntry NewEntry;
    NewEntry.PatchVersion = PatchVersion;
    NewEntry.BaselineVersion = BaselineVersion;
    NewEntry.PatchDllPath = PatchDllPath;
    PatchStack.Add(NewEntry);

    UE_LOG(LogTemp, Log,
        TEXT("PatchStack: 补丁已压入栈，版本=%llu，基线=%llu，路径=%s，栈深度=%d"),
        PatchVersion, BaselineVersion, *PatchDllPath, PatchStack.Num());

    return true;
}

/**
 * 弹出栈顶补丁
 * 调用 PatchLoader.UnloadPatch 卸载补丁
 */
bool FIrPatchStack::PopPatch(FIrPatchLoader* InPatchLoader)
{
    FScopeLock Lock(&StackLock);

    if (PatchStack.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("PatchStack::PopPatch: 栈为空，无法弹出"));
        return false;
    }

    /* 检查补丁加载器 */
    if (InPatchLoader == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("PatchStack::PopPatch: 补丁加载器为空"));
        return false;
    }

    /* 获取栈顶条目 */
    const FPatchStackEntry& TopEntry = PatchStack.Last();
    FString TopPatchPath = TopEntry.PatchDllPath;

    /* 通过补丁加载器卸载补丁 */
    if (!InPatchLoader->UnloadPatch(TopPatchPath))
    {
        UE_LOG(LogTemp, Error, TEXT("PatchStack::PopPatch: 卸载补丁失败，路径=%s"), *TopPatchPath);
        return false;
    }

    /* 从栈中移除 */
    PatchStack.Pop(false);

    UE_LOG(LogTemp, Log,
        TEXT("PatchStack: 补丁已弹出，路径=%s，剩余栈深度=%d"),
        *TopPatchPath, PatchStack.Num());

    return true;
}

/**
 * 回滚到指定版本
 * 从栈顶弹出所有版本高于 TargetVersion 的补丁
 */
bool FIrPatchStack::PopToVersion(uint64_t TargetVersion, FIrPatchLoader* InPatchLoader)
{
    FScopeLock Lock(&StackLock);

    if (InPatchLoader == nullptr)
    {
        UE_LOG(LogTemp, Error, TEXT("PatchStack::PopToVersion: 补丁加载器为空"));
        return false;
    }

    /* TargetVersion 为 0 表示清空所有补丁 */
    if (TargetVersion == 0)
    {
        /* 从栈顶依次弹出所有补丁，遇到失败继续卸载其余补丁 */
        bool bAnyFailed = false;
        while (PatchStack.Num() > 0)
        {
            const FPatchStackEntry& TopEntry = PatchStack.Last();
            if (!InPatchLoader->UnloadPatch(TopEntry.PatchDllPath))
            {
                UE_LOG(LogTemp, Error,
                    TEXT("PatchStack::PopToVersion: 卸载补丁失败，路径=%s"),
                    *TopEntry.PatchDllPath);
                bAnyFailed = true;
            }
            PatchStack.Pop(false);
        }
        UE_LOG(LogTemp, Log, TEXT("PatchStack: 已回滚到基线版本，栈已清空"));
        return !bAnyFailed;
    }

    /* 查找目标版本在栈中的位置 */
    int32_t TargetIndex = INDEX_NONE;
    for (int32_t i = 0; i < PatchStack.Num(); ++i)
    {
        if (PatchStack[i].PatchVersion == TargetVersion)
        {
            TargetIndex = i;
            break;
        }
    }

    if (TargetIndex == INDEX_NONE)
    {
        UE_LOG(LogTemp, Error,
            TEXT("PatchStack::PopToVersion: 目标版本 %llu 未在栈中找到"),
            TargetVersion);
        return false;
    }

    /* 从栈顶弹出所有版本高于目标版本的补丁，遇到失败继续卸载其余补丁 */
    bool bAnyFailed = false;
    while (PatchStack.Num() > TargetIndex + 1)
    {
        const FPatchStackEntry& TopEntry = PatchStack.Last();
        if (!InPatchLoader->UnloadPatch(TopEntry.PatchDllPath))
        {
            UE_LOG(LogTemp, Error,
                TEXT("PatchStack::PopToVersion: 卸载补丁失败，路径=%s"),
                *TopEntry.PatchDllPath);
            bAnyFailed = true;
        }
        PatchStack.Pop(false);
    }

    UE_LOG(LogTemp, Log,
        TEXT("PatchStack: 已回滚到版本 %llu，剩余栈深度=%d"),
        TargetVersion, PatchStack.Num());

    return !bAnyFailed;
}

/**
 * 获取补丁链（从栈底到栈顶的有序列表）
 */
TArray<FPatchChainInfo> FIrPatchStack::GetPatchChain() const
{
    FScopeLock Lock(&StackLock);

    TArray<FPatchChainInfo> Chain;
    Chain.SetNum(PatchStack.Num());

    for (int32_t i = 0; i < PatchStack.Num(); ++i)
    {
        const FPatchStackEntry& Entry = PatchStack[i];
        Chain[i].PatchVersion = Entry.PatchVersion;
        Chain[i].BaselineVersion = Entry.BaselineVersion;
        Chain[i].PatchDllPath = Entry.PatchDllPath;
    }

    return Chain;
}

/** 获取栈中补丁数量 */
int32_t FIrPatchStack::GetPatchCount() const
{
    FScopeLock Lock(&StackLock);
    return PatchStack.Num();
}

/** 检查栈是否为空 */
bool FIrPatchStack::IsEmpty() const
{
    FScopeLock Lock(&StackLock);
    return PatchStack.Num() == 0;
}

/** 获取当前栈顶版本号（0 表示空栈） */
uint64_t FIrPatchStack::GetTopVersion() const
{
    FScopeLock Lock(&StackLock);
    if (PatchStack.Num() == 0)
    {
        return 0;
    }
    return PatchStack.Last().PatchVersion;
}
