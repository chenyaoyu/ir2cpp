#pragma once

#include "CoreMinimal.h"
#include "IrDllFormat.h"
#include "IrRuntimeTypes.h"

/**
 * DHE 决策结果 
 * 包含执行模式和置信度 
 */
struct FIrDheDecision
{
    /** 执行模式 */
    EIrMethodExecMode ExecMode;
    /** 置信度（0.0~1.0，越高表示决策越可靠） */
    float Confidence;

    /** 默认构造 */
    FIrDheDecision()
        : ExecMode(EIrMethodExecMode::Aot)
        , Confidence(0.0f)
    {}

    /** 带参数构造 */
    FIrDheDecision(EIrMethodExecMode InMode, float InConfidence)
        : ExecMode(InMode)
        , Confidence(InConfidence)
    {}
};

/**
 * 运行时方法调用统计 
 * 记录方法的运行时调用频率和耗时信息 
 */
struct FIrMethodRuntimeProfile
{
    /** 调用次数 */
    int64_t CallCount;
    /** 累计耗时（微秒） */
    int64_t TotalTimeUs;
    /** 是否已收集足够样本 */
    bool bProfileReady;

    /** 默认构造 */
    FIrMethodRuntimeProfile()
        : CallCount(0)
        , TotalTimeUs(0)
        , bProfileReady(false)
    {}
};

/**
 * DHE 差分混合执行引擎 
 * 根据三级决策机制决定方法的执行模式（AOT/Interpreter/Hybrid）
 * 参考 HybridCLR 的 DHE 差分混合执行技术 
 *
 * 三级决策机制：
 * L1 - 静态特征决策：检查 bIsHotUpdate、IrCode 存在性、方法大小 
 * L2 - 运行时分析决策：检查调用次数、热点阈值 
 * L3 - 复杂度评估决策：检查指令数量、分支密度 
 */
class IR2CPPRUNTIME_API FIrDheEngine
{
public:
    /** 构造函数 */
    FIrDheEngine();
    /** 析构函数 */
    ~FIrDheEngine();

    /** 设置类型注册表引用 */
    void SetTypeRegistry(class FIrTypeRegistry* InRegistry);

    /**
     * 决定方法执行模式 
     * 三级决策：缓存查找 -> L1 静态特征 -> L2 运行时分析 -> L3 复杂度评估 
     * @param MethodDefIndex 方法定义索引 
     * @return 执行模式 
     */
    EIrMethodExecMode DecideExecMode(int32_t MethodDefIndex);

    /**
     * 批量更新方法执行模式 
     * 更新缓存和虚函数表槽位 
     * @param MethodDefIndices 方法定义索引数组 
     * @param NewMode 新的执行模式 
     */
    void BatchUpdateExecMode(const TArray<int32_t>& MethodDefIndices, EIrMethodExecMode NewMode);

    /**
     * 失效方法执行模式缓存 
     * 从缓存中删除条目，下次调用 DecideExecMode 时重新决策 
     * 同时根据方法当前状态更新虚函数表 
     * @param MethodDefIndices 方法定义索引数组 
     */
    void InvalidateExecModeCache(const TArray<int32_t>& MethodDefIndices);

    /**
     * 获取方法执行模式 
     * 线程安全版本，供外部调用 
     * @param MethodDefIndex 方法定义索引 
     * @return 执行模式 
     */
    EIrMethodExecMode GetMethodExecMode(int32_t MethodDefIndex) const;

    /**
     * 记录方法调用统计 
     * @param MethodDefIndex 方法定义索引 
     * @param ElapsedUs 本次调用耗时（微秒）
     */
    void RecordMethodCall(int32_t MethodDefIndex, int64_t ElapsedUs);

    /** 获取错误信息列表 */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 根据静态特征决策 
     * 检查 bIsHotUpdate、IrCode 存在性、方法大小 
     * @param MethodInfo 方法运行时信息 
     * @return 决策结果 
     */
    FIrDheDecision DecideByStaticFeatures(const FIrRuntimeMethodInfo& MethodInfo) const;

    /**
     * 根据运行时分析决策 
     * 检查调用次数、热点阈值 
     * @param MethodDefIndex 方法定义索引 
     * @return 决策结果 
     */
    FIrDheDecision DecideByRuntimeProfile(int32_t MethodDefIndex) const;

    /**
     * 根据复杂度评估决策 
     * 检查指令数量、分支密度 
     * @param MethodInfo 方法运行时信息 
     * @return 决策结果 
     */
    FIrDheDecision DecideByComplexity(const FIrRuntimeMethodInfo& MethodInfo) const;

    /**
     * 获取方法执行模式（不加锁版本）
     * 供已持有 EngineLock 的内部方法调用，避免递归加锁死锁 
     * @param MethodDefIndex 方法定义索引 
     * @return 执行模式 
     */
    EIrMethodExecMode GetMethodExecModeLocked(int32_t MethodDefIndex) const;

    /**
     * 检查当前平台是否允许 JIT 
     * iOS 平台不允许 JIT，因此 Hybrid 模式不可用 
     * @return true 表示允许 JIT，false 表示不允许 
     */
    bool IsJitAllowed() const;

    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** 方法执行模式缓存（方法定义索引→执行模式） */
    TMap<int32_t, EIrMethodExecMode> MethodExecModes;
    /** 方法运行时调用统计（方法定义索引→统计信息） */
    TMap<int32_t, FIrMethodRuntimeProfile> MethodProfiles;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 线程安全锁 */
    mutable FCriticalSection EngineLock;

    /** L1 静态特征决策置信度阈值 */
    static constexpr float L1_CONFIDENCE_THRESHOLD = 0.8f;
    /** L2 运行时分析决策置信度阈值 */
    static constexpr float L2_CONFIDENCE_THRESHOLD = 0.7f;
    /** 热点方法调用次数阈值 */
    static constexpr int64_t HOT_METHOD_CALL_THRESHOLD = 1000;
    /** 小方法 IR 代码大小阈值（字节） */
    static constexpr int32_t SMALL_METHOD_SIZE_THRESHOLD = 256;
    /** 高分支密度阈值（分支指令占比） */
    static constexpr float HIGH_BRANCH_DENSITY_THRESHOLD = 0.3f;
};
