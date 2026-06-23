#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "Interpreter/ThreadedInterpreter.h"

class FIrMethodDef;
class FIrTypeDef;
class FIrInterpreter;
class FIrCallDispatcher;
class FIrAotBridge;
class FIrProfiler;
class FIrUEProfilerBridge;
class FIrPlatformAdapter;

/**
 * 方法调用统计信息
 * 记录单个方法的运行时调用频率和耗时数据
 */
struct FIrMethodCallStats
{
    /** 方法定义指针 */
    FIrMethodDef* Method;
    /** 调用次数 */
    int64_t CallCount;
    /** 总耗时（微秒） */
    int64_t TotalTimeUs;
    /** 平均耗时（微秒），由 CallCount 和 TotalTimeUs 计算 */
    double AvgTimeUs;
    /** 是否为热点方法 */
    bool bIsHotspot;
    /** 最后一次调用的时间戳 */
    double LastCallTimestamp;

    /** 默认构造 */
    FIrMethodCallStats()
        : Method(nullptr)
        , CallCount(0)
        , TotalTimeUs(0)
        , AvgTimeUs(0.0)
        , bIsHotspot(false)
        , LastCallTimestamp(0.0)
    {
    }
};

/**
 * 方法执行决策结果
 * 包含决策后的执行模式以及决策依据
 */
struct FIrExecDecision
{
    /** 决策后的执行模式 */
    EIrMethodExecMode ExecMode;
    /** 决策置信度（0.0~1.0，越高表示决策越确定） */
    float Confidence;
    /** 决策原因描述 */
    FString Reason;

    /** 默认构造 */
    FIrExecDecision()
        : ExecMode(EIrMethodExecMode::Aot)
        , Confidence(0.0f)
        , Reason(TEXT(""))
    {
    }
};

/**
 * DHE 混合执行决策引擎
 * 负责管理 AOT 方法与解释器方法的执行路径选择，
 * 实现三级决策机制：静态特征检测、运行时性能分析、代码复杂度评估
 */
class FIrDheEngine
{
public:
    /** 构造 DHE 引擎 */
    FIrDheEngine();
    /** 析构 DHE 引擎 */
    ~FIrDheEngine();

    /** 初始化 DHE 引擎 */
    bool Initialize();
    /** 关闭 DHE 引擎 */
    void Shutdown();

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);
    /** 设置调用分派器 */
    void SetCallDispatcher(FIrCallDispatcher* InDispatcher);
    /** 设置 AOT 桥接器 */
    void SetAotBridge(FIrAotBridge* InAotBridge);
    /** 设置 Profiler 实例 */
    void SetProfiler(FIrProfiler* InProfiler);
    /** 设置 UE Profiler 桥接器实例 */
    void SetUEProfilerBridge(FIrUEProfilerBridge* InBridge);
    /** 设置平台适配器实例（Phase 7：iOS 平台降级支持）
     *  设置后 DHE 引擎会根据平台能力自动将 Hybrid 模式降级为 Interpreter */
    void SetPlatformAdapter(FIrPlatformAdapter* InPlatformAdapter);

    /**
     * 决定方法的执行模式（核心决策接口）
     * 依次执行三级决策：静态特征检测 → 运行时性能分析 → 代码复杂度评估
     * @param Method 方法定义
     * @return 执行决策结果
     */
    FIrExecDecision DecideExecMode(FIrMethodDef* Method);

    /**
     * 执行方法（根据决策结果选择 AOT 或解释器路径）
     * @param Method 方法定义
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @return 执行是否成功
     */
    bool ExecuteMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue);

    /**
     * 切换方法执行模式（补丁加载时调用）
     * 将 AOT 方法切换为解释器执行，或将解释器方法切换回 AOT 执行
     * @param Method 方法定义
     * @param NewMode 新的执行模式
     * @return 切换是否成功
     */
    bool SwitchMethodExecMode(FIrMethodDef* Method, EIrMethodExecMode NewMode);

    /**
     * 记录方法调用统计（每次方法调用结束后调用）
     * @param Method 方法定义
     * @param ElapsedUs 本次调用耗时（微秒）
     */
    void RecordMethodCall(FIrMethodDef* Method, int64_t ElapsedUs);

    /**
     * 检测热点方法
     * 遍历所有方法统计，将超过阈值的方法标记为热点
     * @param CallCountThreshold 调用次数阈值
     * @param AvgTimeUsThreshold 平均耗时阈值（微秒）
     * @return 新检测到的热点方法列表
     */
    TArray<FIrMethodDef*> DetectHotspotMethods(int64_t CallCountThreshold, double AvgTimeUsThreshold);

    /**
     * 获取方法调用统计
     * @param Method 方法定义
     * @return 调用统计信息指针（不存在则返回 nullptr）
     */
    const FIrMethodCallStats* GetMethodCallStats(FIrMethodDef* Method) const;

    /**
     * 获取方法的当前执行模式
     * @param Method 方法定义
     * @return 执行模式
     */
    EIrMethodExecMode GetMethodExecMode(FIrMethodDef* Method) const;

    /**
     * 批量更新方法执行模式（补丁加载后调用）
     * @param Methods 方法列表
     * @param NewMode 新的执行模式
     */
    void BatchUpdateExecMode(const TArray<FIrMethodDef*>& Methods, EIrMethodExecMode NewMode);

    /**
     * 批量失效方法执行模式缓存（补丁卸载后调用）
     * 修复 M-6：补丁卸载后统一切换 AOT 不正确
     *  原实现将所有恢复的方法统一切换为 AOT，但有些方法可能本身是热更新方法
     *  （原始 bIsHotUpdate=true），应该回到 Interpreter 模式
     *  修复方案：从 MethodExecModes 缓存中删除条目，让下次调用 DecideExecMode 时重新决策
     *  DecideExecMode 会根据方法当前的 bIsHotUpdate 和 IrCode 状态自动选择正确的模式
     * @param Methods 需要失效缓存的方法列表
     */
    void InvalidateExecModeCache(const TArray<FIrMethodDef*>& Methods);

    /** 清空所有方法统计和执行模式映射 */
    void ClearAll();

    /** 获取热点方法列表 */
    TArray<FIrMethodDef*> GetHotspotMethods() const;

    /** 获取方法执行模式映射数量 */
    int32_t GetTrackedMethodCount() const;

    /**
     * 设置解释器执行模式
     * 热点方法自动切换到 Threaded 模式，非热点方法使用 Switch 模式
     * @param Mode 解释执行模式（Switch/Threaded/Auto）
     */
    void SetInterpMode(EIrInterpMode Mode);

    /** 获取当前解释器执行模式 */
    EIrInterpMode GetInterpMode() const { return CurrentInterpMode; }

private:
    /**
     * 第一级决策：静态特征检测
     * 检查方法是否有 IR 代码、是否标记为强制解释等
     * @param Method 方法定义
     * @return 执行决策结果
     */
    FIrExecDecision DecideByStaticFeatures(FIrMethodDef* Method);

    /**
     * 第二级决策：运行时性能分析
     * 根据调用频率和平均耗时判断是否需要优化
     * @param Method 方法定义
     * @return 执行决策结果
     */
    FIrExecDecision DecideByRuntimeProfile(FIrMethodDef* Method);

    /**
     * 第三级决策：代码复杂度评估
     * 根据指令数量、是否有异常处理等评估代码复杂度
     * @param Method 方法定义
     * @return 执行决策结果
     */
    FIrExecDecision DecideByComplexity(FIrMethodDef* Method);

    /**
     * 获取方法的当前执行模式（不加锁版本）
     * 仅供已持有 EngineLock 的内部方法调用，避免递归加锁死锁
     * 修复 C-1：DecideByRuntimeProfile 调用 GetMethodExecMode 导致递归加锁死锁
     * @param Method 方法定义
     * @return 执行模式
     */
    EIrMethodExecMode GetMethodExecModeLocked(FIrMethodDef* Method) const;

    /**
     * 平台降级处理（Phase 7：iOS 平台适配）
     *  如果当前平台不支持 JIT（如 iOS），将 Hybrid 模式降级为 Interpreter
     *  保留 AOT 模式不变，因为 AOT 代码是编译时生成的，不依赖运行时 JIT
     * @param Decision 原始决策结果
     * @return 降级后的决策结果
     */
    FIrExecDecision ApplyPlatformDowngrade(const FIrExecDecision& Decision) const;

    /** 方法执行模式映射 */
    TMap<FIrMethodDef*, EIrMethodExecMode> MethodExecModes;
    /** 方法调用统计映射 */
    TMap<FIrMethodDef*, FIrMethodCallStats> MethodCallStatsMap;
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 调用分派器 */
    FIrCallDispatcher* CallDispatcher;
    /** AOT 桥接器 */
    FIrAotBridge* AotBridge;
    /** Profiler 实例指针（非拥有） */
    FIrProfiler* ProfilerPtr;
    /** UE Profiler 桥接器指针（非拥有） */
    FIrUEProfilerBridge* UEProfilerBridgePtr;
    /** 平台适配器指针（非拥有，Phase 7：iOS 平台降级支持） */
    FIrPlatformAdapter* PlatformAdapterPtr;
    /** 当前解释器执行模式 */
    EIrInterpMode CurrentInterpMode;
    /** 引擎锁 */
    FCriticalSection EngineLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 热点方法调用次数阈值 */
    static constexpr int64_t DEFAULT_HOTSPOT_CALL_THRESHOLD = 1000;
    /** 热点方法平均耗时阈值（微秒） */
    static constexpr double DEFAULT_HOTSPOT_AVG_TIME_THRESHOLD = 100.0;
    /** 复杂度评估：指令数量阈值（超过此值视为复杂方法） */
    static constexpr int32_t COMPLEXITY_INSTRUCTION_THRESHOLD = 100;
};
