#include "Dhe/DheEngine.h"
#include "IrTypeRegistry.h"
#include "IrRuntimeOpcodes.h"
#include "HAL/PlatformMath.h"
#include "HAL/Platform.h"

// ========================================================================
// FIrDheEngine 实现
// ========================================================================

/** 构造函数 */
FIrDheEngine::FIrDheEngine()
    : TypeRegistry(nullptr)
{
}

/** 析构函数 */
FIrDheEngine::~FIrDheEngine()
{
    FScopeLock Lock(&EngineLock);
    MethodExecModes.Empty();
    MethodProfiles.Empty();
    Errors.Empty();
    TypeRegistry = nullptr;
}

/** 设置类型注册表引用 */
void FIrDheEngine::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

/**
 * 决定方法执行模式
 * 三级决策：缓存查找 -> L1 静态特征 -> L2 运行时分析 -> L3 复杂度评估
 */
EIrMethodExecMode FIrDheEngine::DecideExecMode(int32_t MethodDefIndex)
{
    FScopeLock Lock(&EngineLock);

    /* 第 0 步：查找缓存 */
    const EIrMethodExecMode* CachedMode = MethodExecModes.Find(MethodDefIndex);
    if (CachedMode != nullptr)
    {
        return *CachedMode;
    }

    /* 获取方法信息 */
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("DecideExecMode: 类型注册表未设置"));
        return EIrMethodExecMode::Aot;
    }

    const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodDefIndex);
    if (MethodInfo == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("DecideExecMode: 未找到方法索引 %d"), MethodDefIndex));
        return EIrMethodExecMode::Aot;
    }

    /* 第 1 步：L1 静态特征决策 */
    FIrDheDecision L1Decision = DecideByStaticFeatures(*MethodInfo);
    if (L1Decision.Confidence >= L1_CONFIDENCE_THRESHOLD)
    {
        MethodExecModes.Add(MethodDefIndex, L1Decision.ExecMode);
        return L1Decision.ExecMode;
    }

    /* 第 2 步：L2 运行时分析决策 */
    FIrDheDecision L2Decision = DecideByRuntimeProfile(MethodDefIndex);
    if (L2Decision.Confidence >= L2_CONFIDENCE_THRESHOLD)
    {
        /* 综合考虑 L1 和 L2 */
        EIrMethodExecMode FinalMode = L2Decision.ExecMode;
        MethodExecModes.Add(MethodDefIndex, FinalMode);
        return FinalMode;
    }

    /* 第 3 步：L3 复杂度评估决策 */
    FIrDheDecision L3Decision = DecideByComplexity(*MethodInfo);

    /* 综合三级决策，选择置信度最高的决策 */
    FIrDheDecision BestDecision = L1Decision;
    if (L2Decision.Confidence > BestDecision.Confidence)
    {
        BestDecision = L2Decision;
    }
    if (L3Decision.Confidence > BestDecision.Confidence)
    {
        BestDecision = L3Decision;
    }

    MethodExecModes.Add(MethodDefIndex, BestDecision.ExecMode);
    return BestDecision.ExecMode;
}

/**
 * 批量更新方法执行模式
 * 更新缓存和虚函数表槽位
 */
void FIrDheEngine::BatchUpdateExecMode(const TArray<int32_t>& MethodDefIndices, EIrMethodExecMode NewMode)
{
    FScopeLock Lock(&EngineLock);

    for (int32_t MethodDefIndex : MethodDefIndices)
    {
        /* 更新缓存 */
        MethodExecModes.Add(MethodDefIndex, NewMode);

        /* 更新虚函数表槽位 */
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodDefIndex);
            if (MethodInfo != nullptr && MethodInfo->bIsVirtual && MethodInfo->Slot >= 0)
            {
                /* 获取声明类型 */
                /* [HIGH-6] const_cast 风险：此处通过 const_cast 移除 const 限定以修改虚函数表。
                 * 若 TypeRegistry 在初始注册后重新分配内部数组（如 TArray 扩容），
                 * 此指针将变为悬垂指针。当前设计要求 TypeRegistry 在初始注册完成后
                 * 不得再重新分配内部数组，此限制应在后续阶段通过改进 TypeRegistry API 解决。 */
                FIrRuntimeTypeInfo* DeclaringType = const_cast<FIrRuntimeTypeInfo*>(
                    TypeRegistry->GetTypeInfo(MethodInfo->DeclaringTypeIndex));
                if (DeclaringType != nullptr && MethodInfo->Slot < DeclaringType->VTable.Num())
                {
                    /* 更新虚函数表槽位的方法索引 */
                    DeclaringType->VTable[MethodInfo->Slot] = MethodDefIndex;
                }
            }
        }
    }

    UE_LOG(LogTemp, Log,
        TEXT("DheEngine: 批量更新执行模式，方法数=%d，新模式=%d"),
        MethodDefIndices.Num(), static_cast<int32_t>(NewMode));
}

/**
 * 失效方法执行模式缓存
 * 从缓存中删除条目，下次调用 DecideExecMode 时重新决策
 * 同时根据方法当前状态更新虚函数表
 */
void FIrDheEngine::InvalidateExecModeCache(const TArray<int32_t>& MethodDefIndices)
{
    FScopeLock Lock(&EngineLock);

    for (int32_t MethodDefIndex : MethodDefIndices)
    {
        /* 从缓存中删除 */
        MethodExecModes.Remove(MethodDefIndex);

        /* 根据方法当前状态更新虚函数表 */
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodDefIndex);
            if (MethodInfo != nullptr && MethodInfo->bIsVirtual && MethodInfo->Slot >= 0)
            {
                /* [HIGH-6] const_cast 风险：同 BatchUpdateExecMode 中的说明，
                 * TypeRegistry 在初始注册完成后不得重新分配内部数组。 */
                FIrRuntimeTypeInfo* DeclaringType = const_cast<FIrRuntimeTypeInfo*>(
                    TypeRegistry->GetTypeInfo(MethodInfo->DeclaringTypeIndex));
                if (DeclaringType != nullptr && MethodInfo->Slot < DeclaringType->VTable.Num())
                {
                    /* 根据方法当前的 bIsHotUpdate 和 IrCode 状态更新虚函数表 */
                    bool bShouldUseHotUpdate = MethodInfo->bIsHotUpdate
                        && MethodInfo->IrCodeSize > 0;

                    if (bShouldUseHotUpdate)
                    {
                        /* 方法仍有热更新代码，保持虚函数表指向该方法 */
                        DeclaringType->VTable[MethodInfo->Slot] = MethodDefIndex;
                    }
                    else
                    {
                        /* 方法已恢复原始状态，需要重新解析虚函数表 */
                        /* 查找该槽位的原始 AOT 方法 */
                        int32_t OriginalMethodIndex = INDEX_NONE;
                        const TArray<FIrRuntimeMethodInfo>& AllMethods = TypeRegistry->GetAllMethodInfos();
                        for (int32_t i = 0; i < AllMethods.Num(); ++i)
                        {
                            const FIrRuntimeMethodInfo& M = AllMethods[i];
                            if (M.DeclaringTypeIndex == MethodInfo->DeclaringTypeIndex
                                && M.Slot == MethodInfo->Slot
                                && !M.bIsHotUpdate
                                && M.MethodDefIndex != MethodDefIndex)
                            {
                                OriginalMethodIndex = M.MethodDefIndex;
                                break;
                            }
                        }

                        if (OriginalMethodIndex != INDEX_NONE)
                        {
                            DeclaringType->VTable[MethodInfo->Slot] = OriginalMethodIndex;
                        }
                        else
                        {
                            /* 未找到原始方法，保持当前方法索引 */
                            DeclaringType->VTable[MethodInfo->Slot] = MethodDefIndex;
                        }
                    }
                }
            }
        }
    }

    UE_LOG(LogTemp, Log,
        TEXT("DheEngine: 执行模式缓存已失效，方法数=%d"),
        MethodDefIndices.Num());
}

/**
 * 获取方法执行模式
 * 线程安全版本，供外部调用
 */
EIrMethodExecMode FIrDheEngine::GetMethodExecMode(int32_t MethodDefIndex) const
{
    FScopeLock Lock(&EngineLock);
    return GetMethodExecModeLocked(MethodDefIndex);
}

/**
 * 记录方法调用统计
 */
void FIrDheEngine::RecordMethodCall(int32_t MethodDefIndex, int64_t ElapsedUs)
{
    FScopeLock Lock(&EngineLock);

    FIrMethodRuntimeProfile* Profile = MethodProfiles.Find(MethodDefIndex);
    if (Profile == nullptr)
    {
        FIrMethodRuntimeProfile NewProfile;
        NewProfile.CallCount = 1;
        NewProfile.TotalTimeUs = ElapsedUs;
        NewProfile.bProfileReady = false;
        MethodProfiles.Add(MethodDefIndex, NewProfile);
    }
    else
    {
        Profile->CallCount++;
        Profile->TotalTimeUs += ElapsedUs;

        /* 当调用次数达到阈值时标记为已收集足够样本 */
        if (Profile->CallCount >= HOT_METHOD_CALL_THRESHOLD)
        {
            Profile->bProfileReady = true;
        }
    }
}

/** 获取错误信息列表 */
const TArray<FString>& FIrDheEngine::GetErrors() const
{
    return Errors;
}

// ========================================================================
// 私有方法实现
// ========================================================================

/**
 * 根据静态特征决策
 * 检查 bIsHotUpdate、IrCode 存在性、方法大小
 */
FIrDheDecision FIrDheEngine::DecideByStaticFeatures(const FIrRuntimeMethodInfo& MethodInfo) const
{
    /* 热更新方法必须有 IrCode 才能走解释器 */
    if (MethodInfo.bIsHotUpdate)
    {
        if (MethodInfo.IrCodeSize > 0)
        {
            /* 热更新方法且有 IrCode，高置信度选择 Interpreter */
            return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.95f);
        }
        else
        {
            /* 热更新方法但无 IrCode，可能是 Deleted 方法，走 AOT */
            return FIrDheDecision(EIrMethodExecMode::Aot, 0.9f);
        }
    }

    /* AOT 方法无 IrCode */
    if (MethodInfo.bIsAotMethod || MethodInfo.IrCodeSize == 0)
    {
        return FIrDheDecision(EIrMethodExecMode::Aot, 0.95f);
    }

    /* 有 IrCode 但非热更新方法，可能是原始解释器方法 */
    if (MethodInfo.IrCodeSize > 0)
    {
        /* 小方法适合 AOT 优化，大方法适合解释器 */
        if (MethodInfo.IrCodeSize < SMALL_METHOD_SIZE_THRESHOLD)
        {
            /* iOS 平台不允许 JIT，Hybrid 降级为 Interpreter */
            if (!IsJitAllowed())
            {
                return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.6f);
            }
            return FIrDheDecision(EIrMethodExecMode::Hybrid, 0.6f);
        }
        else
        {
            return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.7f);
        }
    }

    /* 默认走 AOT */
    return FIrDheDecision(EIrMethodExecMode::Aot, 0.5f);
}

/**
 * 根据运行时分析决策
 * 检查调用次数、热点阈值
 */
FIrDheDecision FIrDheEngine::DecideByRuntimeProfile(int32_t MethodDefIndex) const
{
    /* 使用不加锁版本获取当前执行模式，避免递归加锁死锁（C-1 修复） */
    EIrMethodExecMode CurrentMode = GetMethodExecModeLocked(MethodDefIndex);

    const FIrMethodRuntimeProfile* Profile = MethodProfiles.Find(MethodDefIndex);
    if (Profile == nullptr || !Profile->bProfileReady)
    {
        /* 无运行时数据或样本不足，低置信度 */
        return FIrDheDecision(CurrentMode, 0.3f);
    }

    /* 计算平均耗时 */
    int64_t AvgTimeUs = (Profile->CallCount > 0) ? (Profile->TotalTimeUs / Profile->CallCount) : 0;

    /* 热点方法（调用次数超过阈值） */
    if (Profile->CallCount >= HOT_METHOD_CALL_THRESHOLD)
    {
        if (CurrentMode == EIrMethodExecMode::Interpreter)
        {
            /* 热点方法在解释器中执行，考虑升级到 Hybrid 或 AOT */
            if (AvgTimeUs > 100)
            {
                /* 耗时较高的热点方法，建议升级到 Hybrid */
                /* iOS 平台不允许 JIT，Hybrid 降级为 Interpreter（保持当前模式） */
                if (!IsJitAllowed())
                {
                    return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.75f);
                }
                return FIrDheDecision(EIrMethodExecMode::Hybrid, 0.75f);
            }
            else
            {
                /* 耗时较低，保持 Interpreter 即可 */
                return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.7f);
            }
        }
        else
        {
            /* 热点方法已在 AOT/Hybrid 中，保持当前模式 */
            return FIrDheDecision(CurrentMode, 0.8f);
        }
    }

    /* 非热点方法 */
    return FIrDheDecision(CurrentMode, 0.5f);
}

/**
 * 根据复杂度评估决策
 * 检查指令数量、分支密度
 */
FIrDheDecision FIrDheEngine::DecideByComplexity(const FIrRuntimeMethodInfo& MethodInfo) const
{
    /* 无 IrCode 时无法评估复杂度 */
    if (MethodInfo.IrCodeSize == 0)
    {
        return FIrDheDecision(EIrMethodExecMode::Aot, 0.5f);
    }

    /* 估算指令数量（每条指令约 6~14 字节，取平均 10 字节） */
    int32_t EstimatedInstrCount = MethodInfo.IrCodeSize / 10;

    /* 估算分支密度（假设约 1/4 的指令为分支指令） */
    float BranchDensity = 0.0f;
    if (EstimatedInstrCount > 0)
    {
        /* 简化估算：方法越大，分支密度通常越高 */
        BranchDensity = FMath::Min(
            static_cast<float>(EstimatedInstrCount) / 100.0f,
            1.0f);
    }

    /* 高复杂度方法（指令多、分支密度高）适合解释器 */
    if (EstimatedInstrCount > 100 || BranchDensity > HIGH_BRANCH_DENSITY_THRESHOLD)
    {
        return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.65f);
    }

    /* 低复杂度方法适合 AOT */
    if (EstimatedInstrCount < 20 && BranchDensity < 0.1f)
    {
        return FIrDheDecision(EIrMethodExecMode::Aot, 0.6f);
    }

    /* 中等复杂度方法适合 Hybrid */
    /* iOS 平台不允许 JIT，Hybrid 降级为 Interpreter */
    if (!IsJitAllowed())
    {
        return FIrDheDecision(EIrMethodExecMode::Interpreter, 0.55f);
    }
    return FIrDheDecision(EIrMethodExecMode::Hybrid, 0.55f);
}

/**
 * 获取方法执行模式（不加锁版本）
 * 供已持有 EngineLock 的内部方法调用，避免递归加锁死锁
 */
EIrMethodExecMode FIrDheEngine::GetMethodExecModeLocked(int32_t MethodDefIndex) const
{
    /* 查找缓存 */
    const EIrMethodExecMode* Mode = MethodExecModes.Find(MethodDefIndex);
    if (Mode != nullptr)
    {
        return *Mode;
    }

    /* 缓存未命中，根据方法信息推断 */
    if (TypeRegistry == nullptr)
    {
        return EIrMethodExecMode::Aot;
    }

    const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodDefIndex);
    if (MethodInfo == nullptr)
    {
        return EIrMethodExecMode::Aot;
    }

    /* 热更新方法且有 IrCode -> Interpreter，否则 -> AOT */
    if (MethodInfo->bIsHotUpdate && MethodInfo->IrCodeSize > 0)
    {
        return EIrMethodExecMode::Interpreter;
    }

    return EIrMethodExecMode::Aot;
}

/**
 * 检查当前平台是否允许 JIT
 * iOS 平台不允许 JIT，因此 Hybrid 模式不可用
 */
bool FIrDheEngine::IsJitAllowed() const
{
#if PLATFORM_IOS
    return false;
#else
    return true;
#endif
}
