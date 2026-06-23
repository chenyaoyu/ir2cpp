#include "ThreadSafety/IrSafepoint.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Event.h"
#include "Misc/ScopeLock.h"

/** 全局单例指针 */
FIrSafepointManager* FIrSafepointManager::Singleton = nullptr;

/** 构造 Safepoint 管理器 */
FIrSafepointManager::FIrSafepointManager()
    : AllThreadsInSafepointEvent(nullptr)
    , LeaveSafepointEvent(nullptr)
    , bInitialized(false)
{
}

/** 析构 Safepoint 管理器 */
FIrSafepointManager::~FIrSafepointManager()
{
    Shutdown();
}

/** 初始化 Safepoint 管理器 */
void FIrSafepointManager::Initialize()
{
    FScopeLock Lock(&ManagerLock);
    if (bInitialized)
    {
        return;
    }

    /* 初始化状态为 Running */
    State.Set(static_cast<int32>(EIrSafepointState::Running));

    /* 创建事件对象：手动重置，初始为未触发 */
    AllThreadsInSafepointEvent = FPlatformProcess::GetSynchEventFromPool(true);
    LeaveSafepointEvent = FPlatformProcess::GetSynchEventFromPool(true);

    RegisteredThreads.Empty();
    bInitialized = true;
}

/** 关闭 Safepoint 管理器，释放资源 */
void FIrSafepointManager::Shutdown()
{
    /* 修复 P0-5：不能在持有 ManagerLock 期间等待线程离开 safepoint
     * 因为线程在 CheckSafepoint 中需要获取 ManagerLock 才能继续执行到 bInSafepoint.Set(0)
     * 持锁等待会导致死锁 */

    /* 第一步：在持有锁的情况下唤醒所有阻塞线程 */
    {
        FScopeLock Lock(&ManagerLock);
        if (!bInitialized)
        {
            return;
        }

        /* 如果当前在 safepoint 状态，先唤醒所有线程避免死锁 */
        if (GetState() == EIrSafepointState::InSafepoint ||
            GetState() == EIrSafepointState::RequestSafepoint)
        {
            LeaveSafepoint();
        }
    }

    /* 修复 P1-6：等待所有注册线程离开 safepoint 后再继续释放
     * 避免被唤醒的线程从 CheckSafepoint 返回后访问已释放的管理器
     * 导致 use-after-free
     * 注意：此处不持有 ManagerLock，允许线程获取锁执行 bInSafepoint.Set(0) */
    bool bAllThreadsLeft = false;
    while (!bAllThreadsLeft)
    {
        bAllThreadsLeft = true;
        FScopeLock Lock(&ManagerLock);
        for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
        {
            if (Info && Info->bActive.GetValue() == 1 && Info->bInSafepoint.GetValue() == 1)
            {
                bAllThreadsLeft = false;
                break;
            }
        }
        if (!bAllThreadsLeft)
        {
            /* 释放锁后休眠，避免忙等，允许线程获取锁 */
            Lock.Unlock();
            FPlatformProcess::Sleep(0.001f);
        }
    }

    /* 第二步：重新获取锁，清理资源 */
    {
        FScopeLock Lock(&ManagerLock);

        /* 释放事件对象 */
        if (AllThreadsInSafepointEvent)
        {
            FPlatformProcess::ReturnSynchEventToPool(AllThreadsInSafepointEvent);
            AllThreadsInSafepointEvent = nullptr;
        }
        if (LeaveSafepointEvent)
        {
            FPlatformProcess::ReturnSynchEventToPool(LeaveSafepointEvent);
            LeaveSafepointEvent = nullptr;
        }

        /* 清理线程信息（线程对象由注册方负责销毁，此处仅清空数组） */
        RegisteredThreads.Empty();

        bInitialized = false;

        if (Singleton == this)
        {
            Singleton = nullptr;
        }
    }
}

/** 注册当前线程为解释器线程 */
FIrSafepointThreadInfo* FIrSafepointManager::RegisterThread()
{
    FIrSafepointThreadInfo* ThreadInfo = nullptr;
    bool bNeedWaitForSafepoint = false;

    /* 第一步：在持有锁的情况下创建线程信息并检查状态 */
    {
        FScopeLock Lock(&ManagerLock);
        if (!bInitialized)
        {
            return nullptr;
        }

        FThreadID CurrentThreadId = FPlatformTLS::GetCurrentThreadId();
        ThreadInfo = new FIrSafepointThreadInfo(CurrentThreadId);
        ThreadInfo->bActive.Set(1);
        ThreadInfo->bInSafepoint.Set(0);

        RegisteredThreads.Add(ThreadInfo);

        /* 修复 P0-6：若当前处于 safepoint 请求状态，新线程立即进入 safepoint
         * 避免 RequestSafepoint 与 RegisterThread 之间的竞态条件
         * 若不处理，新线程可能在 IR 代码替换期间执行旧代码
         * 修复 P1-1 的同时必须阻塞等待 State==Running，否则新线程会在 InSafepoint 状态执行 IR 代码 */
        if (GetState() != EIrSafepointState::Running)
        {
            ThreadInfo->bInSafepoint.Set(1);
            bNeedWaitForSafepoint = true;
        }
    }
    /* Lock 析构释放锁 */

    /* 第二步：如果需要等待，在锁外阻塞等待 State == Running
     * 修复 P0-6：不能在持有 ManagerLock 时阻塞等待，否则会与 Shutdown 死锁 */
    if (bNeedWaitForSafepoint && ThreadInfo)
    {
        /* 阻塞等待离开 safepoint（LeaveSafepointEvent 在 LeaveSafepoint() 中触发） */
        if (LeaveSafepointEvent)
        {
            while (GetState() != EIrSafepointState::Running)
            {
                LeaveSafepointEvent->Wait(10);
            }
        }

        /* 离开 safepoint，重置线程状态 */
        ThreadInfo->bInSafepoint.Set(0);
    }

    return ThreadInfo;
}

/** 注销当前线程 */
void FIrSafepointManager::UnregisterThread(FIrSafepointThreadInfo* ThreadInfo)
{
    if (!ThreadInfo)
    {
        return;
    }

    FScopeLock Lock(&ManagerLock);
    if (!bInitialized)
    {
        /* 管理器已关闭，直接释放线程信息 */
        delete ThreadInfo;
        return;
    }

    /* 标记线程为非活跃，并从 safepoint 唤醒（避免线程注销时阻塞在 safepoint） */
    ThreadInfo->bActive.Set(0);
    ThreadInfo->bInSafepoint.Set(1);

    /* 如果当前在 RequestSafepoint 状态，需要通知 PatchLoader 此线程已退出 */
    if (GetState() == EIrSafepointState::RequestSafepoint)
    {
        /* 检查是否所有活跃线程都已进入 safepoint */
        bool bAllInSafepoint = true;
        for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
        {
            if (Info != ThreadInfo && Info->bActive.GetValue() == 1 && Info->bInSafepoint.GetValue() == 0)
            {
                bAllInSafepoint = false;
                break;
            }
        }
        if (bAllInSafepoint && AllThreadsInSafepointEvent)
        {
            AllThreadsInSafepointEvent->Trigger();
        }
    }

    /* 从注册列表移除并释放 */
    RegisteredThreads.Remove(ThreadInfo);
    delete ThreadInfo;
}

/** Safepoint 检查点 */
void FIrSafepointManager::CheckSafepoint(FIrSafepointThreadInfo* ThreadInfo)
{
    if (!ThreadInfo || !bInitialized)
    {
        return;
    }

    /* 轻量级检查：仅当全局状态为 RequestSafepoint 时才进入阻塞流程 */
    if (GetState() != EIrSafepointState::RequestSafepoint)
    {
        return;
    }

    /* 标记当前线程已进入 safepoint */
    ThreadInfo->bInSafepoint.Set(1);

    /* 通知 PatchLoader：本线程已进入 safepoint（可能触发 AllThreadsInSafepointEvent） */
    {
        FScopeLock Lock(&ManagerLock);
        bool bAllInSafepoint = true;
        for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
        {
            if (Info->bActive.GetValue() == 1 && Info->bInSafepoint.GetValue() == 0)
            {
                bAllInSafepoint = false;
                break;
            }
        }
        if (bAllInSafepoint && AllThreadsInSafepointEvent)
        {
            AllThreadsInSafepointEvent->Trigger();
        }
    }

    /* 阻塞等待离开 safepoint（LeaveSafepointEvent 在 LeaveSafepoint() 中触发） */
    if (LeaveSafepointEvent)
    {
        /* 自旋等待状态变为 Running，避免事件未触发的边界情况 */
        while (GetState() != EIrSafepointState::Running)
        {
            LeaveSafepointEvent->Wait(10);
        }
    }

    /* 离开 safepoint，重置线程状态 */
    ThreadInfo->bInSafepoint.Set(0);
}

/** 请求所有解释器线程进入 safepoint */
bool FIrSafepointManager::RequestSafepoint(uint32_t TimeoutMs)
{
    if (!bInitialized)
    {
        return true;
    }

    /* 设置全局状态为 RequestSafepoint */
    State.Set(static_cast<int32>(EIrSafepointState::RequestSafepoint));

    /* 重置事件 */
    if (AllThreadsInSafepointEvent)
    {
        AllThreadsInSafepointEvent->Reset();
    }
    if (LeaveSafepointEvent)
    {
        LeaveSafepointEvent->Reset();
    }

    /* 如果没有活跃线程，直接进入 InSafepoint 状态 */
    if (GetRegisteredThreadCount() == 0)
    {
        State.Set(static_cast<int32>(EIrSafepointState::InSafepoint));
        return true;
    }

    /* 等待所有活跃线程进入 safepoint */
    bool bAllInSafepoint = WaitForAllThreadsInSafepoint(TimeoutMs);
    if (bAllInSafepoint)
    {
        State.Set(static_cast<int32>(EIrSafepointState::InSafepoint));
    }
    else
    {
        /* 修复 P0-2：超时回退时必须重置状态为 Running，并唤醒所有已进入 safepoint 的阻塞线程
         * 否则已阻塞的线程会永久等待 State == Running，造成死锁
         * 后续到达检查点的线程也会继续进入 safepoint 并阻塞 */
        State.Set(static_cast<int32>(EIrSafepointState::Running));
        if (LeaveSafepointEvent)
        {
            LeaveSafepointEvent->Trigger();
        }
    }
    return bAllInSafepoint;
}

/** 离开 safepoint，唤醒所有阻塞线程 */
void FIrSafepointManager::LeaveSafepoint()
{
    if (!bInitialized)
    {
        return;
    }

    /* 设置全局状态为 Running */
    State.Set(static_cast<int32>(EIrSafepointState::Running));

    /* 唤醒所有阻塞在 safepoint 的线程 */
    if (LeaveSafepointEvent)
    {
        LeaveSafepointEvent->Trigger();
    }
}

/** 获取已注册的活跃线程数 */
int32 FIrSafepointManager::GetRegisteredThreadCount() const
{
    FScopeLock Lock(&ManagerLock);
    int32 Count = 0;
    for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
    {
        if (Info->bActive.GetValue() == 1)
        {
            ++Count;
        }
    }
    return Count;
}

/** 获取已进入 safepoint 的线程数 */
int32 FIrSafepointManager::GetSafepointThreadCount() const
{
    FScopeLock Lock(&ManagerLock);
    int32 Count = 0;
    for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
    {
        if (Info->bActive.GetValue() == 1 && Info->bInSafepoint.GetValue() == 1)
        {
            ++Count;
        }
    }
    return Count;
}

/** 获取全局单例 */
FIrSafepointManager* FIrSafepointManager::Get()
{
    return Singleton;
}

/** 设置全局单例 */
void FIrSafepointManager::SetSingleton(FIrSafepointManager* InSingleton)
{
    Singleton = InSingleton;
}

/** 等待所有活跃线程进入 safepoint */
bool FIrSafepointManager::WaitForAllThreadsInSafepoint(uint32_t TimeoutMs)
{
    const double StartTime = FPlatformTime::Seconds();
    const double TimeoutSeconds = static_cast<double>(TimeoutMs) / 1000.0;

    while (true)
    {
        bool bAllInSafepoint = true;
        {
            FScopeLock Lock(&ManagerLock);
            for (const FIrSafepointThreadInfo* Info : RegisteredThreads)
            {
                if (Info->bActive.GetValue() == 1 && Info->bInSafepoint.GetValue() == 0)
                {
                    bAllInSafepoint = false;
                    break;
                }
            }
        }

        if (bAllInSafepoint)
        {
            return true;
        }

        /* 检查超时 */
        if (TimeoutMs > 0)
        {
            double Elapsed = FPlatformTime::Seconds() - StartTime;
            if (Elapsed >= TimeoutSeconds)
            {
                return false;
            }
        }

        /* 短暂休眠避免忙等 */
        FPlatformProcess::Sleep(0.0001);
    }
}

/** 唤醒所有阻塞在 safepoint 的线程 */
void FIrSafepointManager::WakeAllThreads()
{
    if (LeaveSafepointEvent)
    {
        LeaveSafepointEvent->Trigger();
    }
}

/** 构造时注册线程 */
FIrSafepointScope::FIrSafepointScope(FIrSafepointManager* InManager)
    : Manager(InManager)
    , ThreadInfo(nullptr)
{
    if (Manager)
    {
        ThreadInfo = Manager->RegisterThread();
    }
}

/** 析构时注销线程 */
FIrSafepointScope::~FIrSafepointScope()
{
    if (Manager && ThreadInfo)
    {
        Manager->UnregisterThread(ThreadInfo);
    }
}

/** 在当前检查点执行 safepoint 检查 */
void FIrSafepointScope::CheckSafepoint()
{
    if (Manager && ThreadInfo)
    {
        Manager->CheckSafepoint(ThreadInfo);
    }
}
