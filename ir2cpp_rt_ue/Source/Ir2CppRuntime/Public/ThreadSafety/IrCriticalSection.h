#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"

/**
 * IR 运行时临界区锁
 * 封装 UE 的 FCriticalSection，提供 RAII 自动加锁/解锁
 */
class FIrScopeLock
{
public:
    /** 构造时加锁 */
    FIrScopeLock(FCriticalSection& InSyncObject) : SyncObject(InSyncObject)
    {
        SyncObject.Lock();
    }
    /** 析构时解锁 */
    ~FIrScopeLock()
    {
        SyncObject.Unlock();
    }

private:
    /** 禁止拷贝 */
    FIrScopeLock(const FIrScopeLock&) = delete;
    FIrScopeLock& operator=(const FIrScopeLock&) = delete;
    /** 同步对象引用 */
    FCriticalSection& SyncObject;
};

/**
 * IR 运行时线程安全工具
 * 提供全局锁和线程安全操作辅助
 */
class FIrThreadSafety
{
public:
    /** 获取全局运行时锁（用于 DLL 加载/卸载等全局操作） */
    static FCriticalSection& GetGlobalLock()
    {
        static FCriticalSection GlobalLock;
        return GlobalLock;
    }
};

/**
 * 条件读锁（FRWLock 版本）
 * 修复 P0-3：用于 STW 机制，当锁指针为 nullptr 时跳过加锁（向后兼容）
 *  当锁指针有效时，构造时获取读锁，析构时释放读锁
 */
class FIrConditionalReadScopeLock
{
public:
    /** 构造时条件获取读锁 */
    FIrConditionalReadScopeLock(FRWLock* InLock) : Lock(InLock)
    {
        if (Lock)
        {
            Lock->ReadLock();
        }
    }
    /** 析构时条件释放读锁 */
    ~FIrConditionalReadScopeLock()
    {
        if (Lock)
        {
            Lock->ReadUnlock();
        }
    }

private:
    /** 禁止拷贝 */
    FIrConditionalReadScopeLock(const FIrConditionalReadScopeLock&) = delete;
    FIrConditionalReadScopeLock& operator=(const FIrConditionalReadScopeLock&) = delete;
    /** 读写锁指针（可为 nullptr） */
    FRWLock* Lock;
};

/**
 * 条件写锁（FRWLock 版本）
 * 修复 P0-3：用于 STW 机制，当锁指针为 nullptr 时跳过加锁（向后兼容）
 *  当锁指针有效时，构造时获取写锁，析构时释放写锁
 */
class FIrConditionalWriteScopeLock
{
public:
    /** 构造时条件获取写锁 */
    FIrConditionalWriteScopeLock(FRWLock* InLock) : Lock(InLock)
    {
        if (Lock)
        {
            Lock->WriteLock();
        }
    }
    /** 析构时条件释放写锁 */
    ~FIrConditionalWriteScopeLock()
    {
        if (Lock)
        {
            Lock->WriteUnlock();
        }
    }

private:
    /** 禁止拷贝 */
    FIrConditionalWriteScopeLock(const FIrConditionalWriteScopeLock&) = delete;
    FIrConditionalWriteScopeLock& operator=(const FIrConditionalWriteScopeLock&) = delete;
    /** 读写锁指针（可为 nullptr） */
    FRWLock* Lock;
};

/**
 * 可重入条件读锁（FRWLock 版本）
 * 修复 P0-3 架构师审查发现的死锁问题：
 *  UE 的 FRWLock 读锁不可重入，同线程二次获取读锁会死锁。
 *  但 Interpreter::Execute 会被递归调用：
 *    - CallDispatcher::CallHotUpdateMethod → Interpreter::Execute
 *    - AotBridge::ReverseCall 回调 → Interpreter::Execute
 *  使用 thread_local 计数实现可重入语义：仅在最外层（计数为 0 时）获取/释放读锁，
 *  内层递归调用仅增加计数，不重复获取读锁。
 *  注意：写锁不可重入，PatchLoader 的写锁调用路径不能递归
 *
 * 架构师审查第二轮建议：使用限制说明
 *  thread_local 计数器是全局静态的，不是 per-lock 的。
 *  当前设计仅支持单一锁实例的可重入（即同一线程内只有一个 FRWLock* 使用此 guard）。
 *  若同一线程嵌套使用不同 FRWLock* 的 FIrReentrantReadScopeLock，
 *  内层（不同锁）会因计数≠0 而跳过加锁，导致第二个锁的读锁从未被获取。
 *  当前代码中只有一个 StwRwLock（HotUpdateManager 拥有），不会触发此问题。
 *  未来若需支持多锁可重入，需将计数器改为 per-lock（如 TMap<FRWLock*, int32> thread_local）。
 */
class FIrReentrantReadScopeLock
{
public:
    /** 构造时条件获取读锁（可重入） */
    FIrReentrantReadScopeLock(FRWLock* InLock) : Lock(InLock), bAcquiredByThis(false)
    {
        if (Lock)
        {
            /* 仅在最外层（线程本地计数为 0 时）获取读锁 */
            if (GetThreadLocalDepth() == 0)
            {
                Lock->ReadLock();
                bAcquiredByThis = true;
            }
            ++GetThreadLocalDepth();
        }
    }
    /** 析构时条件释放读锁（可重入） */
    ~FIrReentrantReadScopeLock()
    {
        if (Lock)
        {
            --GetThreadLocalDepth();
            /* 仅在最外层（计数归零且由本对象获取时）释放读锁 */
            if (bAcquiredByThis && GetThreadLocalDepth() == 0)
            {
                Lock->ReadUnlock();
            }
        }
    }

private:
    /** 禁止拷贝 */
    FIrReentrantReadScopeLock(const FIrReentrantReadScopeLock&) = delete;
    FIrReentrantReadScopeLock& operator=(const FIrReentrantReadScopeLock&) = delete;
    /** 获取线程本地读锁深度计数
     *  使用 thread_local 确保每个线程独立计数，互不影响 */
    static int32_t& GetThreadLocalDepth()
    {
        static thread_local int32_t Depth = 0;
        return Depth;
    }
    /** 读写锁指针（可为 nullptr） */
    FRWLock* Lock;
    /** 是否由本对象获取的读锁（仅最外层为 true） */
    bool bAcquiredByThis;
};
