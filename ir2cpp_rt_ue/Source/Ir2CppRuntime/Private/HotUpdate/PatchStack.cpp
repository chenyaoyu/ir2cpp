#include "HotUpdate/PatchStack.h"
#include "HotUpdate/PatchLoader.h"
#include "Misc/DateTime.h"

FIrPatchStack::FIrPatchStack()
    : bInitialized(false)
{
}

FIrPatchStack::~FIrPatchStack()
{
    Shutdown();
}

bool FIrPatchStack::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    PatchStack.Empty();

    bInitialized = true;
    return true;
}

void FIrPatchStack::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    /* 清空补丁栈 */
    PatchStack.Empty();

    bInitialized = false;
}

bool FIrPatchStack::PushPatch(uint64_t PatchVersion, const FString& PatchDllPath,
                               uint64_t BasePatchVersion, FIrPatchLoader* PatchLoader)
{
    FIrScopeLock Lock(StackLock);

    if (!bInitialized)
    {
        LastError = TEXT("补丁栈未初始化");
        return false;
    }

    /* 检查补丁版本是否已存在 */
    if (IsVersionLoaded(PatchVersion))
    {
        LastError = FString::Printf(TEXT("补丁版本已存在: %llu"), PatchVersion);
        return false;
    }

    /* 校验基补丁版本与当前栈顶版本匹配 */
    uint64_t CurrentBase = GetBaseVersion();
    if (BasePatchVersion != CurrentBase)
    {
        LastError = FString::Printf(TEXT("基补丁版本不匹配: 期望 %llu, 实际 %llu"),
            CurrentBase, BasePatchVersion);
        return false;
    }

    /* 通过 PatchLoader 加载补丁（带基线版本参数） */
    if (PatchLoader)
    {
        EIrPatchLoadResult LoadResult = PatchLoader->LoadPatch(PatchDllPath, BasePatchVersion);
        if (LoadResult != EIrPatchLoadResult::Success)
        {
            LastError = FString::Printf(TEXT("加载补丁失败: %s, 错误: %s"),
                *PatchDllPath, *PatchLoader->GetLastError());
            return false;
        }
    }

    /* 构建补丁栈节点 */
    FPatchStackNode Node;
    Node.PatchVersion = PatchVersion;
    Node.PatchDllPath = PatchDllPath;
    Node.BasePatchVersion = BasePatchVersion;
    Node.LoadTimestamp = FDateTime::UtcNow().ToUnixTimestamp();
    Node.State = EIrPatchState::Active;

    /* 将节点压入栈顶 */
    PatchStack.Add(MoveTemp(Node));

    return true;
}

bool FIrPatchStack::PopPatch(FIrPatchLoader* PatchLoader)
{
    FIrScopeLock Lock(StackLock);

    if (!bInitialized)
    {
        LastError = TEXT("补丁栈未初始化");
        return false;
    }

    if (PatchStack.Num() == 0)
    {
        LastError = TEXT("补丁栈为空，无法回滚");
        return false;
    }

    /* 获取栈顶补丁 */
    int32 TopIndex = PatchStack.Num() - 1;
    FPatchStackNode& TopNode = PatchStack[TopIndex];

    /* 检查栈顶补丁是否处于活跃状态 */
    if (TopNode.State != EIrPatchState::Active)
    {
        LastError = FString::Printf(TEXT("栈顶补丁状态非活跃: 版本 %llu"),
            TopNode.PatchVersion);
        return false;
    }

    /* 通过 PatchLoader 回滚补丁 */
    if (PatchLoader)
    {
        FString PatchName = FPaths::GetBaseFilename(TopNode.PatchDllPath);
        bool bRollbackResult = PatchLoader->UnloadPatch(PatchName);
        if (!bRollbackResult)
        {
            LastError = FString::Printf(TEXT("回滚补丁失败: %s, 错误: %s"),
                *TopNode.PatchDllPath, *PatchLoader->GetLastError());
            return false;
        }
    }

    /* 标记为已回滚并从栈中移除 */
    TopNode.State = EIrPatchState::RolledBack;
    PatchStack.RemoveAt(TopIndex);

    return true;
}

bool FIrPatchStack::PopToVersion(uint64_t TargetVersion, FIrPatchLoader* PatchLoader)
{
    FIrScopeLock Lock(StackLock);

    if (!bInitialized)
    {
        LastError = TEXT("补丁栈未初始化");
        return false;
    }

    /* 查找目标版本在栈中的位置 */
    int32 TargetIndex = FindNodeIndex(TargetVersion);

    if (TargetVersion != 0 && TargetIndex < 0)
    {
        LastError = FString::Printf(TEXT("目标版本未找到: %llu"), TargetVersion);
        return false;
    }

    /* 计算需要回滚的补丁数量 */
    int32 PopCount = 0;
    if (TargetVersion == 0)
    {
        /* 回滚到原始基线，需要回滚所有补丁 */
        PopCount = PatchStack.Num();
    }
    else
    {
        /* 回滚到目标版本之上，保留目标版本 */
        PopCount = PatchStack.Num() - 1 - TargetIndex;
    }

    /* 依次回滚栈顶补丁 */
    for (int32 i = 0; i < PopCount; ++i)
    {
        /* 释放锁后调用 PopPatch，因为 PopPatch 本身会加锁 */
        /* 这里直接操作栈，避免死锁 */
        if (PatchStack.Num() == 0)
        {
            break;
        }

        int32 TopIndex = PatchStack.Num() - 1;
        FPatchStackNode& TopNode = PatchStack[TopIndex];

        /* 通过 PatchLoader 回滚补丁 */
        if (PatchLoader)
        {
            FString PatchName = FPaths::GetBaseFilename(TopNode.PatchDllPath);
            PatchLoader->UnloadPatch(PatchName);
        }

        /* 标记为已回滚并从栈中移除 */
        TopNode.State = EIrPatchState::RolledBack;
        PatchStack.RemoveAt(TopIndex);
    }

    return true;
}

TArray<FPatchChainInfo> FIrPatchStack::GetPatchChain() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(StackLock));

    TArray<FPatchChainInfo> Chain;
    Chain.Reserve(PatchStack.Num());

    for (const FPatchStackNode& Node : PatchStack)
    {
        FPatchChainInfo Info;
        Info.PatchVersion = Node.PatchVersion;
        Info.PatchDllPath = Node.PatchDllPath;
        Info.BasePatchVersion = Node.BasePatchVersion;
        Info.ChangedMethodCount = Node.ChangedMethodIrBackup.Num()
            + Node.AddedMethodNames.Num() + Node.DeletedMethodNames.Num();
        Info.ChangedTypeCount = Node.ChangedTypeLayoutBackup.Num();
        Info.LoadTimestamp = Node.LoadTimestamp;
        Info.State = Node.State;
        Chain.Add(Info);
    }

    return Chain;
}

const FPatchStackNode* FIrPatchStack::GetPatchByVersion(uint64_t PatchVersion) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(StackLock));

    int32 Index = FindNodeIndex(PatchVersion);
    if (Index >= 0)
    {
        return &PatchStack[Index];
    }
    return nullptr;
}

bool FIrPatchStack::IsVersionLoaded(uint64_t PatchVersion) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(StackLock));
    return FindNodeIndex(PatchVersion) >= 0;
}

uint64_t FIrPatchStack::GetBaseVersion() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(StackLock));

    if (PatchStack.Num() == 0)
    {
        return 0;
    }

    /* 返回栈顶补丁的版本号，作为下一个补丁的基线 */
    return PatchStack[PatchStack.Num() - 1].PatchVersion;
}

int32_t FIrPatchStack::GetStackDepth() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(StackLock));
    return PatchStack.Num();
}

void FIrPatchStack::RecordMethodChange(uint64_t PatchVersion, const FString& MethodName,
                                         TArray<uint8>&& OriginalIrCode, uint8* OriginalIrCodePtr,
                                         uint32_t OriginalIrCodeSize, bool OriginalIsHotUpdate,
                                         uint16_t OriginalFlags)
{
    FIrScopeLock Lock(StackLock);

    int32 Index = FindNodeIndex(PatchVersion);
    if (Index < 0)
    {
        return;
    }

    FPatchStackNode& Node = PatchStack[Index];
    Node.ChangedMethodIrBackup.Add(MethodName, MoveTemp(OriginalIrCode));
    Node.ChangedMethodIrPtrBackup.Add(MethodName, OriginalIrCodePtr);
    Node.ChangedMethodIrSizeBackup.Add(MethodName, OriginalIrCodeSize);
    Node.ChangedMethodIsHotUpdateBackup.Add(MethodName, OriginalIsHotUpdate);
    Node.ChangedMethodFlagsBackup.Add(MethodName, OriginalFlags);
}

void FIrPatchStack::RecordAddedMethod(uint64_t PatchVersion, const FString& MethodName)
{
    FIrScopeLock Lock(StackLock);

    int32 Index = FindNodeIndex(PatchVersion);
    if (Index < 0)
    {
        return;
    }

    PatchStack[Index].AddedMethodNames.Add(MethodName);
}

void FIrPatchStack::RecordDeletedMethod(uint64_t PatchVersion, const FString& MethodName)
{
    FIrScopeLock Lock(StackLock);

    int32 Index = FindNodeIndex(PatchVersion);
    if (Index < 0)
    {
        return;
    }

    PatchStack[Index].DeletedMethodNames.Add(MethodName);
}

void FIrPatchStack::RecordTypeChange(uint64_t PatchVersion, const FString& TypeName,
                                       TArray<uint8>&& OriginalLayout)
{
    FIrScopeLock Lock(StackLock);

    int32 Index = FindNodeIndex(PatchVersion);
    if (Index < 0)
    {
        return;
    }

    PatchStack[Index].ChangedTypeLayoutBackup.Add(TypeName, MoveTemp(OriginalLayout));
}

FString FIrPatchStack::GetLastError() const
{
    return LastError;
}

int32_t FIrPatchStack::FindNodeIndex(uint64_t PatchVersion) const
{
    for (int32 i = 0; i < PatchStack.Num(); ++i)
    {
        if (PatchStack[i].PatchVersion == PatchVersion)
        {
            return i;
        }
    }
    return -1;
}
