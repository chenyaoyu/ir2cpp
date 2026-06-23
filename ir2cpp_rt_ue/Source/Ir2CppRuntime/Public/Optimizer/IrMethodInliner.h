#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMethodDef;
class FIrProfiler;

/**
 * 方法内联决策结果
 * 描述方法是否应该被内联以及原因
 */
enum class EIrInlineDecision : uint8_t
{
    /** 应该内联 */
    Inline = 0,
    /** 方法体过大，不内联 */
    TooLarge = 1,
    /** 方法有异常处理，不内联 */
    HasExceptionHandlers = 2,
    /** 方法是递归的，不内联 */
    Recursive = 3,
    /** 方法调用频率不足，不内联 */
    NotHotEnough = 4,
    /** 方法是虚方法，不内联 */
    VirtualMethod = 5,
    /** 方法有 try-finally，不内联 */
    HasFinally = 6,
};

/**
 * 方法内联候选信息
 * 记录方法的内联决策和相关统计数据
 */
struct FIrInlineCandidate
{
    /** 方法定义指针 */
    FIrMethodDef* MethodDef;
    /** 内联决策 */
    EIrInlineDecision Decision;
    /** 方法 IR 代码大小（字节） */
    int32 IrCodeSize;
    /** 方法调用次数（来自 Profiler） */
    int64 CallCount;
    /** 方法平均耗时（微秒，来自 Profiler） */
    double AvgTimeUs;
    /** 是否允许内联 */
    bool bCanInline;

    /** 默认构造 */
    FIrInlineCandidate()
        : MethodDef(nullptr)
        , Decision(EIrInlineDecision::NotHotEnough)
        , IrCodeSize(0)
        , CallCount(0)
        , AvgTimeUs(0.0)
        , bCanInline(false)
    {
    }
};

/**
 * 方法内联优化器
 * 基于 Profiler 数据识别热点方法，决定是否内联
 * 内联可以减少方法调用开销，提升热更新代码的执行性能
 *
 * 内联决策规则：
 *  1. 方法 IR 代码大小 <= MaxInlineSize（默认 128 字节）
 *  2. 方法调用次数 >= MinCallCount（默认 100 次）
 *  3. 方法无异常处理器（try-catch/try-finally）
 *  4. 方法不是递归的（调用自身）
 *  5. 方法不是虚方法（虚方法需要通过 vtable 分派）
 *
 * 参考：
 *  - HotSpot JIT 的内联策略（InlineTree）
 *  - V8 TurboFan 的内联优化（JSInlining）
 *  - .NET CoreCLR 的内联决策（InlinePolicy）
 */
class FIrMethodInliner
{
public:
    /** 构造方法内联优化器 */
    FIrMethodInliner();
    /** 析构方法内联优化器 */
    ~FIrMethodInliner();

    /**
     * 初始化方法内联优化器
     * @param InProfiler Profiler 实例指针（用于获取热点方法数据）
     * @return 初始化是否成功
     */
    bool Initialize(FIrProfiler* InProfiler);

    /** 关闭方法内联优化器 */
    void Shutdown();

    /**
     * 分析方法是否可以内联
     * @param MethodDef 方法定义指针
     * @return 内联候选信息
     */
    FIrInlineCandidate AnalyzeMethod(FIrMethodDef* MethodDef);

    /**
     * 批量分析所有热点方法
     * 从 Profiler 获取热点方法列表，分析每个方法的内联可行性
     * @return 所有可内联的方法列表
     */
    TArray<FIrInlineCandidate> AnalyzeHotMethods();

    /**
     * 检查方法是否应该被内联
     * @param MethodDef 方法定义指针
     * @return true 表示应该内联
     */
    bool ShouldInline(FIrMethodDef* MethodDef);

    /**
     * 获取方法的内联决策缓存
     * @param MethodDef 方法定义指针
     * @return 内联候选信息（未缓存时返回默认值）
     */
    FIrInlineCandidate GetCachedDecision(FIrMethodDef* MethodDef) const;

    /**
     * 清除内联决策缓存
     * 当方法 IR 代码被补丁替换时调用，避免使用过期的决策
     * @param MethodDef 方法定义指针（nullptr 表示清除所有缓存）
     */
    void InvalidateCache(FIrMethodDef* MethodDef = nullptr);

    /**
     * 设置最大内联方法大小
     * @param MaxSize 最大 IR 代码大小（字节）
     */
    void SetMaxInlineSize(int32 MaxSize) { MaxInlineSize = MaxSize; }

    /** 获取最大内联方法大小 */
    int32 GetMaxInlineSize() const { return MaxInlineSize; }

    /**
     * 设置最小调用次数阈值
     * @param MinCount 最小调用次数
     */
    void SetMinCallCount(int64 MinCount) { MinCallCount = MinCount; }

    /** 获取最小调用次数阈值 */
    int64 GetMinCallCount() const { return MinCallCount; }

    /**
     * 启用方法内联优化
     */
    void Enable() { bEnabled = true; }

    /**
     * 禁用方法内联优化
     */
    void Disable() { bEnabled = false; }

    /** 检查是否已启用 */
    bool IsEnabled() const { return bEnabled; }

    /**
     * 获取内联统计信息
     * @return 内联统计信息的文本描述
     */
    FString GetStatsReport() const;

private:
    /**
     * 检查方法是否有异常处理器
     * @param MethodDef 方法定义指针
     * @return true 表示方法有异常处理器
     */
    bool HasExceptionHandlers(FIrMethodDef* MethodDef) const;

    /**
     * 检查方法是否是虚方法
     * @param MethodDef 方法定义指针
     * @return true 表示方法是虚方法
     */
    bool IsVirtualMethod(FIrMethodDef* MethodDef) const;

    /**
     * 检查方法是否是递归的
     * @param MethodDef 方法定义指针
     * @return true 表示方法是递归的
     */
    bool IsRecursiveMethod(FIrMethodDef* MethodDef) const;

    /** Profiler 实例指针（非拥有） */
    FIrProfiler* ProfilerPtr;
    /** 内联决策缓存（方法定义指针 → 候选信息） */
    TMap<FIrMethodDef*, FIrInlineCandidate> DecisionCache;
    /** 缓存锁 */
    mutable FCriticalSection CacheLock;
    /** 最大内联方法大小（字节） */
    int32 MaxInlineSize;
    /** 最小调用次数阈值 */
    int64 MinCallCount;
    /** 是否已启用 */
    bool bEnabled;
    /** 统计：分析的方法数 */
    int64 AnalyzedMethodCount;
    /** 统计：可内联的方法数 */
    int64 InlinableMethodCount;
};
