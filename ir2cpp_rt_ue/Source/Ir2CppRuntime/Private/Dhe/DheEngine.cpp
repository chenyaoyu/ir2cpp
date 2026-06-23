#include "Dhe/DheEngine.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/CallDispatcher.h"
#include "Bridge/AotBridge.h"
#include "Metadata/MetadataTypes.h"
#include "Profiler/IrProfiler.h"
#include "Profiler/UEProfilerBridge.h"
#include "Platform/PlatformAdapter.h"
#include "HAL/PlatformTime.h"

FIrDheEngine::FIrDheEngine()
    : Interpreter(nullptr)
    , CallDispatcher(nullptr)
    , AotBridge(nullptr)
    , ProfilerPtr(nullptr)
    , UEProfilerBridgePtr(nullptr)
    , PlatformAdapterPtr(nullptr)
    , CurrentInterpMode(EIrInterpMode::Auto)
    , bInitialized(false)
{
}

FIrDheEngine::~FIrDheEngine()
{
    Shutdown();
}

bool FIrDheEngine::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    /* 清空所有映射 */
    MethodExecModes.Empty();
    MethodCallStatsMap.Empty();

    bInitialized = true;
    return true;
}

void FIrDheEngine::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    MethodExecModes.Empty();
    MethodCallStatsMap.Empty();

    Interpreter = nullptr;
    CallDispatcher = nullptr;
    AotBridge = nullptr;
    ProfilerPtr = nullptr;
    UEProfilerBridgePtr = nullptr;
    PlatformAdapterPtr = nullptr;

    bInitialized = false;
}

void FIrDheEngine::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

void FIrDheEngine::SetCallDispatcher(FIrCallDispatcher* InDispatcher)
{
    CallDispatcher = InDispatcher;
}

void FIrDheEngine::SetAotBridge(FIrAotBridge* InAotBridge)
{
    AotBridge = InAotBridge;
}

void FIrDheEngine::SetProfiler(FIrProfiler* InProfiler)
{
    ProfilerPtr = InProfiler;
}

void FIrDheEngine::SetUEProfilerBridge(FIrUEProfilerBridge* InBridge)
{
    UEProfilerBridgePtr = InBridge;
}

void FIrDheEngine::SetPlatformAdapter(FIrPlatformAdapter* InPlatformAdapter)
{
    /* Phase 7 第二轮审查 P2 修复：加锁保护 PlatformAdapterPtr 写入
     *  原实现无锁写入，与 DecideExecMode 中的读取（持有 EngineLock）无同步
     *  修复方案：获取 EngineLock，与 DecideExecMode/ApplyPlatformDowngrade 同步 */
    FIrScopeLock Lock(EngineLock);
    PlatformAdapterPtr = InPlatformAdapter;
}

FIrExecDecision FIrDheEngine::DecideExecMode(FIrMethodDef* Method)
{
    if (!Method)
    {
        FIrExecDecision Decision;
        Decision.ExecMode = EIrMethodExecMode::Aot;
        Decision.Confidence = 0.0f;
        Decision.Reason = TEXT("方法定义为空");
        return Decision;
    }

    /* 修复 P1-1：为 DecideExecMode 加锁，避免并发读写 MethodExecModes 导致 TMap 损坏
     *  原实现不加锁，但读写 MethodExecModes 共享 Map，多线程场景下会导致迭代器失效、节点损坏 */
    FIrScopeLock Lock(EngineLock);

    /* 检查是否已有缓存的执行模式 */
    EIrMethodExecMode* CachedMode = MethodExecModes.Find(Method);
    if (CachedMode)
    {
        FIrExecDecision Decision;
        Decision.ExecMode = *CachedMode;
        Decision.Confidence = 1.0f;
        Decision.Reason = TEXT("使用缓存执行模式");
        return Decision;
    }

    /* 三级决策机制：静态特征检测 → 运行时性能分析 → 代码复杂度评估 */

    /* 第一级：静态特征检测 */
    FIrExecDecision StaticDecision = DecideByStaticFeatures(Method);
    if (StaticDecision.Confidence >= 0.8f)
    {
        /* 静态特征置信度足够高，直接使用 */
        FIrExecDecision Downgraded = ApplyPlatformDowngrade(StaticDecision);
        MethodExecModes.Add(Method, Downgraded.ExecMode);
        return Downgraded;
    }

    /* 第二级：运行时性能分析 */
    FIrExecDecision ProfileDecision = DecideByRuntimeProfile(Method);
    if (ProfileDecision.Confidence >= 0.7f)
    {
        /* 运行时分析置信度足够高 */
        FIrExecDecision Downgraded = ApplyPlatformDowngrade(ProfileDecision);
        MethodExecModes.Add(Method, Downgraded.ExecMode);
        return Downgraded;
    }

    /* 第三级：代码复杂度评估 */
    FIrExecDecision ComplexityDecision = DecideByComplexity(Method);

    /* 综合三级决策：选择置信度最高的结果 */
    FIrExecDecision BestDecision = StaticDecision;
    if (ProfileDecision.Confidence > BestDecision.Confidence)
    {
        BestDecision = ProfileDecision;
    }
    if (ComplexityDecision.Confidence > BestDecision.Confidence)
    {
        BestDecision = ComplexityDecision;
    }

    /* 如果所有决策置信度都较低，使用默认策略：
     * 有 IR 代码的方法使用解释器执行，否则使用 AOT 执行 */
    if (BestDecision.Confidence < 0.3f)
    {
        BestDecision.ExecMode = Method->bIsHotUpdate ? EIrMethodExecMode::Interpreter : EIrMethodExecMode::Aot;
        BestDecision.Confidence = 0.3f;
        BestDecision.Reason = TEXT("默认策略：热更新方法走解释器，AOT方法走原生");
    }

    /* Phase 7：平台降级处理，iOS 平台将 Hybrid 降级为 Interpreter */
    BestDecision = ApplyPlatformDowngrade(BestDecision);

    MethodExecModes.Add(Method, BestDecision.ExecMode);
    return BestDecision;
}

bool FIrDheEngine::ExecuteMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue)
{
    if (!Method)
    {
        return false;
    }

    /* 修复 P1-1：ExecuteMethod 不能长时间持锁（会阻塞其他线程）
     *  在入口处加锁获取决策结果，锁外执行方法
     *  DecideExecMode 内部已加锁，这里直接调用即可 */
    /* 获取执行决策 */
    FIrExecDecision Decision = DecideExecMode(Method);

    /* 通过 UE Profiler 桥接器记录方法调用 trace 开始
     * 使用 RAII 守卫确保异常安全 */
    FIrScopedTraceEvent MethodTraceScope(
        UEProfilerBridgePtr,
        Method->Name,
        EIrTraceEventType::MethodCall);

    /* Profiler 采集：方法调用开始（仅在 Profiler 启用时采集） */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        ProfilerPtr->BeginMethodCall(Method->Name);
    }

    /* 记录调用开始时间 */
    double StartTime = FPlatformTime::Seconds();

    bool bSuccess = false;

    switch (Decision.ExecMode)
    {
    case EIrMethodExecMode::Aot:
    {
        /* AOT 原生执行：通过 AOT 桥接器调用 */
        if (AotBridge)
        {
            bSuccess = AotBridge->InvokeAotMethod(Method->Name, Args, ArgCount, RetValue);
        }
        break;
    }
    case EIrMethodExecMode::Interpreter:
    {
        /* 解释器执行：通过调用分派器调用热更新方法 */
        if (CallDispatcher)
        {
            bSuccess = CallDispatcher->CallHotUpdateMethod(Method, Args, ArgCount, RetValue);
        }
        else if (Interpreter)
        {
            /* 直接通过解释器执行 */
            EIrExecResult Result = Interpreter->Execute(Method, Args, ArgCount, RetValue);
            bSuccess = (Result == EIrExecResult::Success);
        }
        break;
    }
    case EIrMethodExecMode::Hybrid:
    {
        /* 修复 P1-8：Hybrid 模式的正确语义
         *  原实现优先 AOT，AOT 成功就不走解释器，导致被补丁修改的方法（bIsHotUpdate=true）
         *  仍走 AOT 原生路径，补丁永远不会执行
         *  修复方案：如果方法被补丁修改（bIsHotUpdate=true 且有 IrCode），优先走解释器；
         *  否则走 AOT 原生路径
         *  这符合 DHE 的核心目标：被补丁修改的方法必须走解释器执行新实现 */
        if (Method->bIsHotUpdate && Method->IrCode && Method->IrCodeSize > 0)
        {
            /* 方法已被补丁修改，优先走解释器执行新实现 */
            if (CallDispatcher)
            {
                bSuccess = CallDispatcher->CallHotUpdateMethod(Method, Args, ArgCount, RetValue);
            }
            else if (Interpreter)
            {
                EIrExecResult Result = Interpreter->Execute(Method, Args, ArgCount, RetValue);
                bSuccess = (Result == EIrExecResult::Success);
            }
        }
        else
        {
            /* 方法未被补丁修改，走 AOT 原生路径 */
            if (AotBridge)
            {
                bSuccess = AotBridge->InvokeAotMethod(Method->Name, Args, ArgCount, RetValue);
            }
            if (!bSuccess)
            {
                /* AOT 执行失败，回退到解释器（如果方法有 IR 代码） */
                if (Method->IrCode && Method->IrCodeSize > 0)
                {
                    if (CallDispatcher)
                    {
                        bSuccess = CallDispatcher->CallHotUpdateMethod(Method, Args, ArgCount, RetValue);
                    }
                    else if (Interpreter)
                    {
                        EIrExecResult Result = Interpreter->Execute(Method, Args, ArgCount, RetValue);
                        bSuccess = (Result == EIrExecResult::Success);
                    }
                }
            }
        }
        break;
    }
    default:
        break;
    }

    /* 记录调用统计 */
    double EndTime = FPlatformTime::Seconds();
    int64_t ElapsedUs = static_cast<int64_t>((EndTime - StartTime) * 1000000.0);
    RecordMethodCall(Method, ElapsedUs);

    /* Profiler 采集：方法调用结束（仅在 Profiler 启用时采集） */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        ProfilerPtr->EndMethodCall(Method->Name);
    }

    /* 热点方法检测结果与 Profiler 数据联动：
     * 如果 Profiler 记录了该方法的平均耗时较高，自动标记为热点方法 */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        const FIrMethodProfileData* ProfileData = ProfilerPtr->GetMethodProfile(Method->Name);
        if (ProfileData && ProfileData->AvgTimeMs > DEFAULT_HOTSPOT_AVG_TIME_THRESHOLD / 1000.0
            && ProfileData->CallCount >= DEFAULT_HOTSPOT_CALL_THRESHOLD)
        {
            /* Profiler 数据表明该方法为热点，同步到 DHE 统计 */
            FIrScopeLock Lock(EngineLock);
            FIrMethodCallStats* Stats = MethodCallStatsMap.Find(Method);
            if (Stats && !Stats->bIsHotspot)
            {
                Stats->bIsHotspot = true;

                /* 热点方法升级时通过 UE Profiler 桥接器记录 trace 事件 */
                if (UEProfilerBridgePtr)
                {
                    FIrTraceEventData EventData;
                    EventData.EventType = EIrTraceEventType::MethodCall;
                    EventData.Timestamp = static_cast<int64_t>(EndTime * 1000000.0);
                    EventData.ThreadId = static_cast<uint32_t>(FPlatformTLS::GetCurrentThreadId());
                    EventData.EventName = FString::Printf(TEXT("HotspotUpgrade:%s"), *Method->Name);
                    EventData.DurationUs = ElapsedUs;
                    EventData.Metadata.Add(TEXT("MethodName"), Method->Name);
                    EventData.Metadata.Add(TEXT("CallCount"), FString::Printf(TEXT("%lld"), ProfileData->CallCount));
                    EventData.Metadata.Add(TEXT("AvgTimeMs"), FString::Printf(TEXT("%.3f"), ProfileData->AvgTimeMs));
                    UEProfilerBridgePtr->RecordTraceEvent(EventData);
                }
            }
        }
    }

    return bSuccess;
}

bool FIrDheEngine::SwitchMethodExecMode(FIrMethodDef* Method, EIrMethodExecMode NewMode)
{
    if (!Method)
    {
        return false;
    }

    FIrScopeLock Lock(EngineLock);

    /* 更新执行模式映射 */
    EIrMethodExecMode OldMode = EIrMethodExecMode::Aot;
    EIrMethodExecMode* ExistingMode = MethodExecModes.Find(Method);
    if (ExistingMode)
    {
        OldMode = *ExistingMode;
    }

    MethodExecModes.Add(Method, NewMode);

    /* 如果从 AOT 切换到解释器，需要更新方法的 bIsHotUpdate 标记 */
    if (OldMode == EIrMethodExecMode::Aot && NewMode == EIrMethodExecMode::Interpreter)
    {
        /* 标记方法为热更新方法（补丁替换后通过解释器执行） */
        Method->bIsHotUpdate = true;
    }
    else if (OldMode == EIrMethodExecMode::Interpreter && NewMode == EIrMethodExecMode::Aot)
    {
        /* 恢复为 AOT 方法 */
        Method->bIsHotUpdate = false;
    }

    /* 更新虚函数表中对应槽位的执行路径 */
    if (Method->DeclaringType && Method->Slot >= 0)
    {
        FIrVTable& VTable = Method->DeclaringType->VTable;
        int32_t SlotIndex = VTable.FindSlot(Method->Name);
        if (SlotIndex >= 0 && SlotIndex < VTable.Slots.Num())
        {
            FIrVTableSlot& Slot = VTable.Slots[SlotIndex];
            Slot.bIsHotUpdate = (NewMode == EIrMethodExecMode::Interpreter || NewMode == EIrMethodExecMode::Hybrid);
            if (Slot.bIsHotUpdate && Method->IrCode)
            {
                Slot.Impl.IrCode = Method->IrCode;
            }
        }
    }

    return true;
}

void FIrDheEngine::RecordMethodCall(FIrMethodDef* Method, int64_t ElapsedUs)
{
    if (!Method)
    {
        return;
    }

    FIrScopeLock Lock(EngineLock);

    FIrMethodCallStats* Stats = MethodCallStatsMap.Find(Method);
    if (!Stats)
    {
        /* 首次调用，创建统计记录 */
        FIrMethodCallStats NewStats;
        NewStats.Method = Method;
        NewStats.CallCount = 1;
        NewStats.TotalTimeUs = ElapsedUs;
        NewStats.AvgTimeUs = static_cast<double>(ElapsedUs);
        NewStats.LastCallTimestamp = FPlatformTime::Seconds();
        NewStats.bIsHotspot = false;
        MethodCallStatsMap.Add(Method, NewStats);
    }
    else
    {
        /* 累加统计 */
        Stats->CallCount += 1;
        Stats->TotalTimeUs += ElapsedUs;
        Stats->AvgTimeUs = static_cast<double>(Stats->TotalTimeUs) / static_cast<double>(Stats->CallCount);
        Stats->LastCallTimestamp = FPlatformTime::Seconds();

        /* 检查是否达到热点阈值 */
        if (Stats->CallCount >= DEFAULT_HOTSPOT_CALL_THRESHOLD
            && Stats->AvgTimeUs >= DEFAULT_HOTSPOT_AVG_TIME_THRESHOLD)
        {
            Stats->bIsHotspot = true;
        }
    }
}

TArray<FIrMethodDef*> FIrDheEngine::DetectHotspotMethods(int64_t CallCountThreshold, double AvgTimeUsThreshold)
{
    FIrScopeLock Lock(EngineLock);

    TArray<FIrMethodDef*> NewHotspots;

    for (auto& Pair : MethodCallStatsMap)
    {
        FIrMethodCallStats& Stats = Pair.Value;
        if (!Stats.bIsHotspot
            && Stats.CallCount >= CallCountThreshold
            && Stats.AvgTimeUs >= AvgTimeUsThreshold)
        {
            Stats.bIsHotspot = true;
            NewHotspots.Add(Stats.Method);
        }
    }

    return NewHotspots;
}

const FIrMethodCallStats* FIrDheEngine::GetMethodCallStats(FIrMethodDef* Method) const
{
    if (!Method)
    {
        return nullptr;
    }

    /* 修复 P1-1：为 const 读取方法加锁，避免并发读写 MethodCallStatsMap 导致 TMap 损坏
     *  原实现不加锁，多线程场景下读取共享 Map 不安全 */
    FIrScopeLock Lock(const_cast<FCriticalSection&>(EngineLock));

    const FIrMethodCallStats* Stats = MethodCallStatsMap.Find(Method);
    return Stats;
}

EIrMethodExecMode FIrDheEngine::GetMethodExecMode(FIrMethodDef* Method) const
{
    if (!Method)
    {
        return EIrMethodExecMode::Aot;
    }

    /* 修复 P1-1：为 const 读取方法加锁，避免并发读写 MethodExecModes 导致 TMap 损坏 */
    FIrScopeLock Lock(const_cast<FCriticalSection&>(EngineLock));

    const EIrMethodExecMode* Mode = MethodExecModes.Find(Method);
    if (Mode)
    {
        return *Mode;
    }

    /* 未跟踪的方法，根据静态特征返回默认模式 */
    return Method->bIsHotUpdate ? EIrMethodExecMode::Interpreter : EIrMethodExecMode::Aot;
}

EIrMethodExecMode FIrDheEngine::GetMethodExecModeLocked(FIrMethodDef* Method) const
{
    /* 修复 C-1：提供不加锁的内部版本，供已持有 EngineLock 的内部方法调用
     *  原实现 DecideByRuntimeProfile 调用 GetMethodExecMode，后者尝试再次加锁 EngineLock
     *  FCriticalSection 不可重入，导致死锁
     *  修复方案：DecideByRuntimeProfile 改为调用此方法，避免递归加锁
     *  注意：调用方必须已持有 EngineLock */
    if (!Method)
    {
        return EIrMethodExecMode::Aot;
    }

    const EIrMethodExecMode* Mode = MethodExecModes.Find(Method);
    if (Mode)
    {
        return *Mode;
    }

    /* 未跟踪的方法，根据静态特征返回默认模式 */
    return Method->bIsHotUpdate ? EIrMethodExecMode::Interpreter : EIrMethodExecMode::Aot;
}

void FIrDheEngine::BatchUpdateExecMode(const TArray<FIrMethodDef*>& Methods, EIrMethodExecMode NewMode)
{
    FIrScopeLock Lock(EngineLock);

    for (FIrMethodDef* Method : Methods)
    {
        if (Method)
        {
            MethodExecModes.Add(Method, NewMode);

            /* 修复 M-5：删除修改 bIsHotUpdate 的代码
             *  原实现根据 NewMode 修改 Method->bIsHotUpdate，但 bIsHotUpdate 标记
             *  应由补丁加载/卸载逻辑（PatchLoader）维护，DHE 引擎不应修改
             *  DHE 引擎修改 bIsHotUpdate 会导致：
             *  1. 补丁卸载后 bIsHotUpdate 被错误重置为 false，但 PatchLoader 已恢复原始标记
             *  2. 与 PatchLoader 的备份恢复逻辑冲突，造成状态不一致
             *  修复方案：仅更新 MethodExecModes 缓存和虚函数表，不修改 bIsHotUpdate */

            /* 更新虚函数表 */
            if (Method->DeclaringType && Method->Slot >= 0)
            {
                FIrVTable& VTable = Method->DeclaringType->VTable;
                int32_t SlotIndex = VTable.FindSlot(Method->Name);
                if (SlotIndex >= 0 && SlotIndex < VTable.Slots.Num())
                {
                    FIrVTableSlot& Slot = VTable.Slots[SlotIndex];
                    Slot.bIsHotUpdate = (NewMode == EIrMethodExecMode::Interpreter || NewMode == EIrMethodExecMode::Hybrid);
                    if (Slot.bIsHotUpdate && Method->IrCode)
                    {
                        Slot.Impl.IrCode = Method->IrCode;
                    }
                }
            }
        }
    }
}

void FIrDheEngine::InvalidateExecModeCache(const TArray<FIrMethodDef*>& Methods)
{
    /* 修复 M-6：补丁卸载后统一切换 AOT 不正确
     *  原实现将所有恢复的方法统一切换为 AOT 模式，但有些方法可能本身是热更新方法
     *  （原始 bIsHotUpdate=true 且有 IrCode），应该回到 Interpreter 模式
     *  修复方案：从 MethodExecModes 缓存中删除条目，让下次调用 DecideExecMode 时重新决策
     *  DecideExecMode 会根据方法当前的 bIsHotUpdate 和 IrCode 状态自动选择正确的模式
     *  这样避免了 DHE 引擎猜测方法应该走哪种模式，由决策机制自动判断 */
    FIrScopeLock Lock(EngineLock);

    for (FIrMethodDef* Method : Methods)
    {
        if (Method)
        {
            /* 从缓存中删除条目，下次调用 DecideExecMode 时会重新决策 */
            MethodExecModes.Remove(Method);

            /* 更新虚函数表，根据方法当前状态设置槽位
             *  补丁卸载后，PatchLoader 已恢复方法的原始 bIsHotUpdate 和 IrCode
             *  这里根据恢复后的状态更新虚函数表 */
            if (Method->DeclaringType && Method->Slot >= 0)
            {
                FIrVTable& VTable = Method->DeclaringType->VTable;
                int32_t SlotIndex = VTable.FindSlot(Method->Name);
                if (SlotIndex >= 0 && SlotIndex < VTable.Slots.Num())
                {
                    FIrVTableSlot& Slot = VTable.Slots[SlotIndex];
                    /* 根据方法当前状态设置槽位，而非假设为 AOT */
                    Slot.bIsHotUpdate = Method->bIsHotUpdate && Method->IrCode && Method->IrCodeSize > 0;
                    if (Slot.bIsHotUpdate)
                    {
                        Slot.Impl.IrCode = Method->IrCode;
                    }
                    else
                    {
                        /* 修复 Min-3：显式置空 IrCode，避免残留悬空指针
                         *  补丁卸载后原 IrCode 指针可能已失效，必须清除 */
                        Slot.Impl.IrCode = nullptr;
                    }
                }
            }
        }
    }
}

void FIrDheEngine::ClearAll()
{
    FIrScopeLock Lock(EngineLock);

    MethodExecModes.Empty();
    MethodCallStatsMap.Empty();
}

TArray<FIrMethodDef*> FIrDheEngine::GetHotspotMethods() const
{
    /* 修复 P1-1：为 const 读取方法加锁，避免并发读写 MethodCallStatsMap 导致 TMap 损坏 */
    FIrScopeLock Lock(const_cast<FCriticalSection&>(EngineLock));

    TArray<FIrMethodDef*> Hotspots;

    for (const auto& Pair : MethodCallStatsMap)
    {
        if (Pair.Value.bIsHotspot)
        {
            Hotspots.Add(Pair.Value.Method);
        }
    }

    return Hotspots;
}

int32_t FIrDheEngine::GetTrackedMethodCount() const
{
    return MethodExecModes.Num();
}

FIrExecDecision FIrDheEngine::DecideByStaticFeatures(FIrMethodDef* Method)
{
    FIrExecDecision Decision;
    Decision.Confidence = 0.0f;

    if (!Method)
    {
        Decision.ExecMode = EIrMethodExecMode::Aot;
        Decision.Reason = TEXT("方法定义为空，默认 AOT");
        return Decision;
    }

    /* 检查方法是否有 IR 代码 */
    if (Method->bIsHotUpdate && Method->IrCode && Method->IrCodeSize > 0)
    {
        /* 方法有 IR 代码，应通过解释器执行 */
        Decision.ExecMode = EIrMethodExecMode::Interpreter;
        Decision.Confidence = 0.9f;
        Decision.Reason = TEXT("静态特征：方法有 IR 代码，标记为热更新方法");
        return Decision;
    }

    /* 检查方法是否标记为强制解释（通过 Flags 判断） */
    const uint16_t METHOD_FLAG_FORCE_INTERPRET = 0x0100;
    if (Method->Flags & METHOD_FLAG_FORCE_INTERPRET)
    {
        Decision.ExecMode = EIrMethodExecMode::Interpreter;
        Decision.Confidence = 0.95f;
        Decision.Reason = TEXT("静态特征：方法标记为强制解释执行");
        return Decision;
    }

    /* 方法无 IR 代码且未标记强制解释，应通过 AOT 执行 */
    Decision.ExecMode = EIrMethodExecMode::Aot;
    Decision.Confidence = 0.85f;
    Decision.Reason = TEXT("静态特征：方法无 IR 代码，走 AOT 原生执行");
    return Decision;
}

FIrExecDecision FIrDheEngine::DecideByRuntimeProfile(FIrMethodDef* Method)
{
    FIrExecDecision Decision;
    Decision.Confidence = 0.0f;

    if (!Method)
    {
        Decision.ExecMode = EIrMethodExecMode::Aot;
        Decision.Reason = TEXT("方法定义为空");
        return Decision;
    }

    /* 修复 P1-1：此方法为 private 方法，仅在 DecideExecMode 中被调用
     *  DecideExecMode 已持有 EngineLock，此处无需再次加锁（FCriticalSection 不可重入）
     *  读取 MethodCallStatsMap 在调用方锁保护下是安全的 */
    const FIrMethodCallStats* Stats = MethodCallStatsMap.Find(Method);
    if (!Stats || Stats->CallCount == 0)
    {
        /* 无运行时数据，置信度低 */
        Decision.ExecMode = Method->bIsHotUpdate ? EIrMethodExecMode::Interpreter : EIrMethodExecMode::Aot;
        Decision.Confidence = 0.1f;
        Decision.Reason = TEXT("运行时分析：无调用统计数据");
        return Decision;
    }

    /* 热点方法检测：调用频率高且耗时长的方法应考虑优化 */
    if (Stats->bIsHotspot)
    {
        /* 热点方法如果当前走解释器，建议切换为混合模式（尝试 AOT 优化） */
        /* 修复 C-1：改用 GetMethodExecModeLocked，避免递归加锁死锁
         *  此方法由 DecideExecMode 调用，已持有 EngineLock
         *  原实现调用 GetMethodExecMode 会尝试再次加锁，FCriticalSection 不可重入导致死锁 */
        EIrMethodExecMode CurrentMode = GetMethodExecModeLocked(Method);
        if (CurrentMode == EIrMethodExecMode::Interpreter)
        {
            Decision.ExecMode = EIrMethodExecMode::Hybrid;
            Decision.Confidence = 0.75f;
            Decision.Reason = FString::Printf(
                TEXT("运行时分析：热点方法（调用%d次，平均%.1fus），建议混合执行"),
                static_cast<int32>(Stats->CallCount), Stats->AvgTimeUs);
        }
        else
        {
            /* 已经是 AOT 或混合模式，保持当前模式 */
            Decision.ExecMode = CurrentMode;
            Decision.Confidence = 0.6f;
            Decision.Reason = TEXT("运行时分析：热点方法但已在优化路径");
        }
    }
    else
    {
        /* 非热点方法，保持当前模式 */
        /* 修复 C-1：改用 GetMethodExecModeLocked，避免递归加锁死锁 */
        Decision.ExecMode = GetMethodExecModeLocked(Method);
        Decision.Confidence = 0.3f;
        Decision.Reason = TEXT("运行时分析：非热点方法，保持当前模式");
    }

    return Decision;
}

FIrExecDecision FIrDheEngine::DecideByComplexity(FIrMethodDef* Method)
{
    FIrExecDecision Decision;
    Decision.Confidence = 0.0f;

    if (!Method)
    {
        Decision.ExecMode = EIrMethodExecMode::Aot;
        Decision.Reason = TEXT("方法定义为空");
        return Decision;
    }

    /* 评估代码复杂度：
     * - 指令数量（IrCodeSize / 平均指令大小 估算）
     * - 是否有异常处理
     * - 参数和局部变量数量
     * 复杂度高的方法更适合解释器执行（灵活性好），
     * 复杂度低的方法更适合 AOT 执行（性能好） */

    int32_t EstimatedInstructions = 0;
    if (Method->IrCodeSize > 0)
    {
        /* 粗略估算指令数量：平均每条指令约 6 字节（2字节操作码 + 4字节操作数） */
        EstimatedInstructions = Method->IrCodeSize / 6;
    }

    bool bHasExceptionHandling = (Method->ExHandlers.Num() > 0);
    int32_t TotalLocalsAndParams = Method->LocalCount + Method->ParamCount;

    /* 计算复杂度评分（0~100） */
    int32_t ComplexityScore = 0;

    /* 指令数量贡献 */
    if (EstimatedInstructions > COMPLEXITY_INSTRUCTION_THRESHOLD)
    {
        ComplexityScore += 40;
    }
    else if (EstimatedInstructions > COMPLEXITY_INSTRUCTION_THRESHOLD / 2)
    {
        ComplexityScore += 20;
    }

    /* 异常处理贡献 */
    if (bHasExceptionHandling)
    {
        ComplexityScore += 30;
    }

    /* 局部变量和参数数量贡献 */
    if (TotalLocalsAndParams > 20)
    {
        ComplexityScore += 20;
    }
    else if (TotalLocalsAndParams > 10)
    {
        ComplexityScore += 10;
    }

    /* 虚方法贡献 */
    if (Method->bIsVirtual)
    {
        ComplexityScore += 10;
    }

    /* 根据复杂度评分决策 */
    if (ComplexityScore >= 60)
    {
        /* 高复杂度：适合解释器执行 */
        Decision.ExecMode = EIrMethodExecMode::Interpreter;
        Decision.Confidence = 0.6f;
        Decision.Reason = FString::Printf(
            TEXT("复杂度评估：高复杂度（评分%d，指令~%d，异常处理%d）"),
            ComplexityScore, EstimatedInstructions, Method->ExHandlers.Num());
    }
    else if (ComplexityScore <= 20)
    {
        /* 低复杂度：适合 AOT 执行 */
        Decision.ExecMode = EIrMethodExecMode::Aot;
        Decision.Confidence = 0.5f;
        Decision.Reason = FString::Printf(
            TEXT("复杂度评估：低复杂度（评分%d，指令~%d）"),
            ComplexityScore, EstimatedInstructions);
    }
    else
    {
        /* 中等复杂度：混合执行 */
        Decision.ExecMode = EIrMethodExecMode::Hybrid;
        Decision.Confidence = 0.4f;
        Decision.Reason = FString::Printf(
            TEXT("复杂度评估：中等复杂度（评分%d，指令~%d）"),
            ComplexityScore, EstimatedInstructions);
    }

    return Decision;
}

void FIrDheEngine::SetInterpMode(EIrInterpMode Mode)
{
    CurrentInterpMode = Mode;

    /* 将解释模式同步到解释器实例 */
    if (Interpreter)
    {
        Interpreter->SetInterpMode(Mode);
    }

    /* Auto 模式下，热点方法自动切换到 Threaded 模式 */
    if (Mode == EIrInterpMode::Auto)
    {
        FIrScopeLock Lock(EngineLock);

        /* 遍历所有热点方法，确保解释器模式下使用 Threaded 分发 */
        for (auto& Pair : MethodCallStatsMap)
        {
            FIrMethodCallStats& Stats = Pair.Value;
            if (Stats.bIsHotspot && Stats.Method)
            {
                /* 热点方法使用 Threaded 模式以获得更好的分发性能
                 * Auto 模式下，Execute 方法会根据方法特征自动选择 */
            }
        }
    }
}

FIrExecDecision FIrDheEngine::ApplyPlatformDowngrade(const FIrExecDecision& Decision) const
{
    /* Phase 7：iOS 平台降级处理
     *  iOS 平台由于 W^X 限制不支持 JIT，Hybrid 模式（AOT 入口+解释器执行体）
     *  在 iOS 上优化价值有限，降级为纯 Interpreter 模式
     *  AOT 模式保持不变，因为 AOT 代码是编译时生成的，不依赖运行时 JIT
     *  Interpreter 模式保持不变 */

    /* 未设置平台适配器，不做降级处理 */
    if (!PlatformAdapterPtr)
    {
        return Decision;
    }

    /* 平台支持 JIT，不需要降级 */
    if (PlatformAdapterPtr->SupportsJit())
    {
        return Decision;
    }

    /* 平台不支持 JIT（如 iOS），将 Hybrid 降级为 Interpreter */
    if (Decision.ExecMode == EIrMethodExecMode::Hybrid)
    {
        FIrExecDecision Downgraded = Decision;
        Downgraded.ExecMode = EIrMethodExecMode::Interpreter;
        Downgraded.Reason = FString::Printf(
            TEXT("%s [平台降级：iOS 不支持 JIT，Hybrid 降级为 Interpreter]"),
            *Decision.Reason);
        return Downgraded;
    }

    return Decision;
}
