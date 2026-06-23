#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformAtomics.h"
#include "HAL/ThreadSafeCounter.h"
#include "Threading.h"

/**
 * Safepoint 状态枚举
 * 描述全局 Safepoint 机制的三态状态机
 * 修复 Phase 5 技术债务 #3：STW 锁粒度优化
 *  原方案：解释器在整个方法执行期间持有读锁，长时间方法会阻塞补丁加载
 *  新方案：解释器仅在 safepoint 检查点（循环回边/方法调用）检查状态，
 *          当 PatchLoader 请求 STW 时，等待所有线程进入 safepoint 后执行 IR 代码替换
 */
enum class EIrSafepointState : int32
{
    /** 正常运行状态：所有线程自由执行，无需进入 safepoint */
    Running = 0,
    /** 已请求 safepoint：等待所有解释器线程进入 safepoint */
    RequestSafepoint = 1,
    /** 所有线程已在 safepoint：PatchLoader 可安全替换 IR 代码 */
    InSafepoint = 2,
};

/**
 * 解释器线程注册信息
 * 每个执行 IR 代码的线程需注册到 SafepointManager
 */
struct FIrSafepointThreadInfo
{
    /** 线程 ID */
    FThreadID ThreadId;
    /** 线程是否已进入 safepoint（原子变量，供 SafepointManager 轮询） */
    FThreadSafeCounter bInSafepoint;
    /** 线程是否活跃（未退出注册） */
    FThreadSafeCounter bActive;

    /** 默认构造 */
    FIrSafepointThreadInfo()
        : ThreadId(0)
    {
    }

    /**
     * 带线程 ID 构造
     * @param InThreadId 线程 ID
     */
    explicit FIrSafepointThreadInfo(FThreadID InThreadId)
        : ThreadId(InThreadId)
    {
    }
};

/**
 * Safepoint 管理器
 * 实现细粒度 STW 机制，替代 Phase 5 的粗粒度读写锁方案
 *
 * 工作原理：
 *  1. 正常运行时，全局状态为 Running，解释器线程自由执行
 *  2. PatchLoader 替换 IR 代码前调用 RequestSafepoint()，状态变为 RequestSafepoint
 *  3. 解释器线程在 safepoint 检查点（循环回边/方法调用）调用 CheckSafepoint()
 *     检测到 RequestSafepoint 状态后，将自己标记为 InSafepoint 并阻塞
 *  4. 所有线程进入 safepoint 后，SafepointManager 状态变为 InSafepoint，唤醒 PatchLoader
 *  5. PatchLoader 执行 IR 代码替换，完成后调用 LeaveSafepoint()，唤醒所有线程
 *
 * 线程安全保证：
 *  - 全局状态使用原子变量，无锁读取
 *  - 线程注册/注销使用 ManagerLock 保护
 *  - 线程阻塞/唤醒使用 ThreadEvent 机制
 *
 * 参考：
 *  - JVM Safepoint 机制（HotSpot SpinWait + SafepointBlob）
 *  - .NET GC Safepoint（GcPreemptiveMode/GcCooperativeMode）
 *  - V8 StackGuard（IsolateStackGuard）
 */
class FIrSafepointManager
{
public:
    /** 构造 Safepoint 管理器 */
    FIrSafepointManager();
    /** 析构 Safepoint 管理器 */
    ~FIrSafepointManager();

    /** 初始化 Safepoint 管理器 */
    void Initialize();
    /** 关闭 Safepoint 管理器，释放资源 */
    void Shutdown();

    /**
     * 注册当前线程为解释器线程
     * 线程开始执行 IR 代码前必须调用
     * @return 线程信息指针（注销时传给 UnregisterThread）
     */
    FIrSafepointThreadInfo* RegisterThread();

    /**
     * 注销当前线程
     * 线程退出 IR 代码执行后必须调用
     * @param ThreadInfo RegisterThread 返回的线程信息指针
     */
    void UnregisterThread(FIrSafepointThreadInfo* ThreadInfo);

    /**
     * Safepoint 检查点（解释器在循环回边/方法调用时调用）
     * 如果全局状态为 RequestSafepoint，当前线程进入 safepoint 并阻塞，
     * 直到全局状态恢复为 Running 后唤醒返回
     * @param ThreadInfo 当前线程信息（RegisterThread 返回）
     */
    void CheckSafepoint(FIrSafepointThreadInfo* ThreadInfo);

    /**
     * 请求所有解释器线程进入 safepoint（阻塞直到所有线程进入）
     * PatchLoader 替换 IR 代码前调用
     * @param TimeoutMs 超时时间（毫秒），0 表示不超时
     * @return true 表示所有线程已进入 safepoint，false 表示超时
     */
    bool RequestSafepoint(uint32_t TimeoutMs = 0);

    /**
     * 离开 safepoint，唤醒所有阻塞线程
     * PatchLoader 替换 IR 代码完成后调用
     */
    void LeaveSafepoint();

    /**
     * 获取当前全局 safepoint 状态（原子读取，无锁）
     * @return 当前状态
     */
    EIrSafepointState GetState() const
    {
        return static_cast<EIrSafepointState>(State.GetValue());
    }

    /**
     * 检查是否需要进入 safepoint（轻量级检查，不阻塞）
     * 解释器可在高频检查点调用此方法，仅在返回 true 时调用 CheckSafepoint
     * @return true 表示全局状态为 RequestSafepoint，需调用 CheckSafepoint
     */
    bool ShouldEnterSafepoint() const
    {
        return GetState() == EIrSafepointState::RequestSafepoint;
    }

    /**
     * 获取已注册的活跃线程数
     * @return 活跃线程数
     */
    int32 GetRegisteredThreadCount() const;

    /**
     * 获取已进入 safepoint 的线程数
     * @return 已进入 safepoint 的线程数
     */
    int32 GetSafepointThreadCount() const;

    /** 获取全局单例（供解释器快速访问） */
    static FIrSafepointManager* Get();

    /**
     * 设置全局单例
     * @param InSingleton 单例指针（HotUpdateManager 初始化时设置）
     */
    static void SetSingleton(FIrSafepointManager* InSingleton);

private:
    /**
     * 等待所有活跃线程进入 safepoint
     * @param TimeoutMs 超时时间（毫秒），0 表示不超时
     * @return true 表示所有线程已进入，false 表示超时
     */
    bool WaitForAllThreadsInSafepoint(uint32_t TimeoutMs);

    /**
     * 唤醒所有阻塞在 safepoint 的线程
     */
    void WakeAllThreads();

    /** 全局 safepoint 状态（原子变量） */
    FThreadSafeCounter State;
    /** 已注册线程列表（使用 ManagerLock 保护） */
    TArray<FIrSafepointThreadInfo*> RegisteredThreads;
    /** 管理器锁（保护 RegisteredThreads 的增删改） */
    mutable FCriticalSection ManagerLock;
    /** PatchLoader 等待线程进入 safepoint 的事件 */
    FEvent* AllThreadsInSafepointEvent;
    /** 解释器线程阻塞等待离开 safepoint 的事件 */
    FEvent* LeaveSafepointEvent;
    /** 全局单例指针 */
    static FIrSafepointManager* Singleton;
    /** 是否已初始化 */
    bool bInitialized;
};

/**
 * Safepoint 检查点 RAII 守卫
 * 在作用域内注册线程，作用域结束自动注销
 * 用于解释器 Execute 方法入口/出口
 */
class FIrSafepointScope
{
public:
    /**
     * 构造时注册线程
     * @param InManager Safepoint 管理器指针（可为 nullptr，跳过注册）
     */
    FIrSafepointScope(FIrSafepointManager* InManager);
    /** 析构时注销线程 */
    ~FIrSafepointScope();

    /** 获取线程信息指针（供 CheckSafepoint 使用） */
    FIrSafepointThreadInfo* GetThreadInfo() const { return ThreadInfo; }

    /**
     * 在当前检查点执行 safepoint 检查
     * 如果全局状态为 RequestSafepoint，阻塞直到离开 safepoint
     */
    void CheckSafepoint();

private:
    /** 禁止拷贝 */
    FIrSafepointScope(const FIrSafepointScope&) = delete;
    FIrSafepointScope& operator=(const FIrSafepointScope&) = delete;
    /** Safepoint 管理器指针（非拥有） */
    FIrSafepointManager* Manager;
    /** 线程信息指针（由 Manager 拥有） */
    FIrSafepointThreadInfo* ThreadInfo;
};
