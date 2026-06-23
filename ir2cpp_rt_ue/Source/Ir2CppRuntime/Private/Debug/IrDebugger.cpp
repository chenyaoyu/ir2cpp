#include "Debug/IrDebugger.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/StackFrame.h"
#include "Debug/DebugInfoGenerator.h"
#include "IrStackType.h"

FIrDebugger::FIrDebugger()
    : InterpreterPtr(nullptr)
    , DebugInfoGeneratorPtr(nullptr)
    , MetadataContextPtr(nullptr)
    , NextBreakpointId(1)
    , DebugState(EIrDebugState::Running)
    , StepType(EIrStepType::StepOver)
    , StepMethodDepth(0)
    , CurrentMethodDepth(0)
    , bIsAttached(false)
{
    /* 创建继续执行事件（手动重置，初始为无信号） */
    ContinueEvent = FPlatformProcess::GetSynchEventFromPool(true);
    ContinueEvent->Reset();
}

FIrDebugger::~FIrDebugger()
{
    /* 分离调试器 */
    Detach();

    /* 释放继续执行事件 */
    if (ContinueEvent)
    {
        FPlatformProcess::ReturnSynchEventToPool(ContinueEvent);
        ContinueEvent = nullptr;
    }
}

void FIrDebugger::Attach(FIrInterpreter* InInterpreter)
{
    FScopeLock Lock(&DebuggerLock);

    if (bIsAttached || !InInterpreter)
    {
        return;
    }

    InterpreterPtr = InInterpreter;
    bIsAttached = true;
    DebugState = EIrDebugState::Running;
    CurrentMethodDepth = 0;

    /* 设置继续执行事件为有信号状态（允许执行） */
    ContinueEvent->Trigger();
}

void FIrDebugger::Detach()
{
    FScopeLock Lock(&DebuggerLock);

    if (!bIsAttached)
    {
        return;
    }

    /* 清除所有断点 */
    Breakpoints.Empty();

    /* 恢复运行状态 */
    DebugState = EIrDebugState::Running;
    ContinueEvent->Trigger();

    InterpreterPtr = nullptr;
    bIsAttached = false;
}

bool FIrDebugger::IsAttached() const
{
    FScopeLock Lock(&DebuggerLock);
    return bIsAttached;
}

int32_t FIrDebugger::AddBreakpoint(const FIrBreakpoint& Bp)
{
    FScopeLock Lock(&DebuggerLock);

    /* 分配断点ID */
    int32_t NewId = NextBreakpointId++;

    /* 创建断点副本并设置ID */
    FIrBreakpoint NewBp = Bp;
    NewBp.BreakpointId = NewId;

    /* 添加到断点表 */
    Breakpoints.Add(NewId, NewBp);

    return NewId;
}

bool FIrDebugger::RemoveBreakpoint(int32_t BpId)
{
    FScopeLock Lock(&DebuggerLock);
    return Breakpoints.Remove(BpId) > 0;
}

bool FIrDebugger::EnableBreakpoint(int32_t BpId)
{
    FScopeLock Lock(&DebuggerLock);

    FIrBreakpoint* Bp = Breakpoints.Find(BpId);
    if (!Bp)
    {
        return false;
    }

    Bp->bIsEnabled = true;
    return true;
}

bool FIrDebugger::DisableBreakpoint(int32_t BpId)
{
    FScopeLock Lock(&DebuggerLock);

    FIrBreakpoint* Bp = Breakpoints.Find(BpId);
    if (!Bp)
    {
        return false;
    }

    Bp->bIsEnabled = false;
    return true;
}

bool FIrDebugger::SetBreakpointCondition(int32_t BpId, const FString& Condition)
{
    FScopeLock Lock(&DebuggerLock);

    FIrBreakpoint* Bp = Breakpoints.Find(BpId);
    if (!Bp)
    {
        return false;
    }

    Bp->Condition = Condition;
    Bp->bIsConditional = !Condition.IsEmpty();
    return true;
}

void FIrDebugger::Continue()
{
    FScopeLock Lock(&DebuggerLock);

    DebugState = EIrDebugState::Running;
    ContinueEvent->Trigger();
}

void FIrDebugger::StepOver()
{
    FScopeLock Lock(&DebuggerLock);

    StepType = EIrStepType::StepOver;
    StepMethodDepth = CurrentMethodDepth;
    DebugState = EIrDebugState::Stepping;
    ContinueEvent->Trigger();
}

void FIrDebugger::StepInto()
{
    FScopeLock Lock(&DebuggerLock);

    StepType = EIrStepType::StepInto;
    DebugState = EIrDebugState::Stepping;
    ContinueEvent->Trigger();
}

void FIrDebugger::StepOut()
{
    FScopeLock Lock(&DebuggerLock);

    StepType = EIrStepType::StepOut;
    StepMethodDepth = CurrentMethodDepth;
    DebugState = EIrDebugState::Stepping;
    ContinueEvent->Trigger();
}

TArray<FIrDebugFrame> FIrDebugger::GetCallStack() const
{
    FScopeLock Lock(&DebuggerLock);

    TArray<FIrDebugFrame> Frames;

    /* 注意：实际调用栈需要从解释器获取
     * 此处返回当前已记录的帧信息
     * 完整实现需要解释器维护调用栈列表 */

    return Frames;
}

TArray<FIrDebugVariableInfo> FIrDebugger::GetLocalVariables(int32_t FrameIndex) const
{
    FScopeLock Lock(&DebuggerLock);

    TArray<FIrDebugVariableInfo> Vars;

    /* 局部变量信息需要从栈帧和调试信息生成器获取
     * 完整实现需要访问当前栈帧的寄存器和调试信息 */

    return Vars;
}

FString FIrDebugger::EvaluateExpression(const FString& Expression, int32_t FrameIndex) const
{
    FScopeLock Lock(&DebuggerLock);

    /* 表达式求值：支持简单的变量名查找
     * 完整实现需要表达式解析器 */
    if (Expression.IsEmpty())
    {
        return TEXT("");
    }

    /* 尝试从当前帧的局部变量中查找 */
    TArray<FIrDebugVariableInfo> Vars = GetLocalVariables(FrameIndex);
    for (const FIrDebugVariableInfo& Var : Vars)
    {
        if (Var.Name == Expression)
        {
            return Var.Value;
        }
    }

    return FString::Printf(TEXT("<未找到: %s>"), *Expression);
}

bool FIrDebugger::SetVariableValue(const FString& VarName, const FString& Value, int32_t FrameIndex)
{
    FScopeLock Lock(&DebuggerLock);

    /* 设置变量值：需要找到变量对应的寄存器并写入新值
     * 完整实现需要访问当前栈帧和类型转换 */
    return false;
}

EIrDebugState FIrDebugger::GetDebugState() const
{
    FScopeLock Lock(&DebuggerLock);
    return DebugState;
}

TArray<FIrBreakpoint> FIrDebugger::GetBreakpoints() const
{
    FScopeLock Lock(&DebuggerLock);

    TArray<FIrBreakpoint> Result;
    Breakpoints.GenerateValueArray(Result);
    return Result;
}

bool FIrDebugger::CheckBreakpoint(FIrMethodDef* MethodDef, int32_t Ip, FIrStackFrame* Frame)
{
    /* 用于在锁外触发的事件列表 */
    TArray<FIrDebugEvent> PendingEvents;

    bool bShouldPause = false;

    {
        FScopeLock Lock(&DebuggerLock);

        if (!bIsAttached || !MethodDef)
        {
            return false;
        }

        /* 检查单步执行模式 */
        if (DebugState == EIrDebugState::Stepping)
        {
            bool bShouldBreak = false;

            switch (StepType)
            {
            case EIrStepType::StepInto:
                /* StepInto: 每条指令都暂停 */
                bShouldBreak = true;
                break;

            case EIrStepType::StepOver:
                /* StepOver: 只在当前方法深度暂停 */
                if (CurrentMethodDepth <= StepMethodDepth)
                {
                    bShouldBreak = true;
                }
                break;

            case EIrStepType::StepOut:
                /* StepOut: 在方法深度小于当前深度时暂停 */
                if (CurrentMethodDepth < StepMethodDepth)
                {
                    bShouldBreak = true;
                }
                break;
            }

            if (bShouldBreak)
            {
                DebugState = EIrDebugState::Paused;

                /* 重置继续执行事件，使 WaitForContinue 阻塞 */
                if (ContinueEvent)
                {
                    ContinueEvent->Reset();
                }

                /* 收集单步完成事件，稍后在锁外触发 */
                FIrDebugEvent Event;
                Event.Type = EIrDebugEventType::StepComplete;
                Event.MethodName = MethodDef->Name;
                Event.IpOffset = Ip;
                Event.FileName = FindSourceFileByMethod(MethodDef);
                Event.LineNumber = FindSourceLineByIpOffset(MethodDef, Ip);
                PendingEvents.Add(Event);

                bShouldPause = true;
            }
        }

        if (!bShouldPause)
        {
            /* 查找源文件名和行号 */
            FString FileName = FindSourceFileByMethod(MethodDef);
            int32_t LineNumber = FindSourceLineByIpOffset(MethodDef, Ip);

            /* 检查文件行号断点 */
            FIrBreakpoint* FileLineBp = FindBreakpointByFileLine(FileName, LineNumber);
            if (FileLineBp && FileLineBp->bIsEnabled)
            {
                /* 检查条件断点 */
                if (FileLineBp->bIsConditional && !EvaluateBreakpointCondition(*FileLineBp, Frame))
                {
                    /* 条件不满足，继续执行 */
                    return false;
                }

                /* 检查命中次数断点 */
                FileLineBp->HitCount++;
                if (FileLineBp->bHitCountBreak && !CheckHitCount(*FileLineBp))
                {
                    /* 命中次数未达到目标，继续执行 */
                    return false;
                }

                /* 命中断点，暂停执行 */
                DebugState = EIrDebugState::Paused;

                /* 重置继续执行事件，使 WaitForContinue 阻塞 */
                if (ContinueEvent)
                {
                    ContinueEvent->Reset();
                }

                /* 收集断点命中事件，稍后在锁外触发 */
                FIrDebugEvent Event;
                Event.Type = EIrDebugEventType::BreakpointHit;
                Event.BreakpointId = FileLineBp->BreakpointId;
                Event.MethodName = MethodDef->Name;
                Event.FileName = FileName;
                Event.LineNumber = LineNumber;
                Event.IpOffset = Ip;
                PendingEvents.Add(Event);

                bShouldPause = true;
            }

            if (!bShouldPause)
            {
                /* 检查方法偏移断点 */
                FIrBreakpoint* MethodOffsetBp = FindBreakpointByMethodOffset(MethodDef->Name, Ip);
                if (MethodOffsetBp && MethodOffsetBp->bIsEnabled)
                {
                    /* 检查条件断点 */
                    if (MethodOffsetBp->bIsConditional && !EvaluateBreakpointCondition(*MethodOffsetBp, Frame))
                    {
                        return false;
                    }

                    /* 检查命中次数断点 */
                    MethodOffsetBp->HitCount++;
                    if (MethodOffsetBp->bHitCountBreak && !CheckHitCount(*MethodOffsetBp))
                    {
                        return false;
                    }

                    /* 命中断点，暂停执行 */
                    DebugState = EIrDebugState::Paused;

                    /* 重置继续执行事件，使 WaitForContinue 阻塞 */
                    if (ContinueEvent)
                    {
                        ContinueEvent->Reset();
                    }

                    /* 收集断点命中事件，稍后在锁外触发 */
                    FIrDebugEvent Event;
                    Event.Type = EIrDebugEventType::BreakpointHit;
                    Event.BreakpointId = MethodOffsetBp->BreakpointId;
                    Event.MethodName = MethodDef->Name;
                    Event.FileName = FileName;
                    Event.LineNumber = LineNumber;
                    Event.IpOffset = Ip;
                    PendingEvents.Add(Event);

                    bShouldPause = true;
                }
            }

            if (!bShouldPause)
            {
                /* 检查函数名断点（仅在方法入口处触发，即Ip==0） */
                if (Ip == 0)
                {
                    FIrBreakpoint* FuncBp = FindBreakpointByFunctionName(MethodDef->Name);
                    if (FuncBp && FuncBp->bIsEnabled)
                    {
                        /* 检查条件断点 */
                        if (FuncBp->bIsConditional && !EvaluateBreakpointCondition(*FuncBp, Frame))
                        {
                            return false;
                        }

                        /* 检查命中次数断点 */
                        FuncBp->HitCount++;
                        if (FuncBp->bHitCountBreak && !CheckHitCount(*FuncBp))
                        {
                            return false;
                        }

                        /* 命中断点，暂停执行 */
                        DebugState = EIrDebugState::Paused;

                        /* 重置继续执行事件，使 WaitForContinue 阻塞 */
                        if (ContinueEvent)
                        {
                            ContinueEvent->Reset();
                        }

                        /* 收集断点命中事件，稍后在锁外触发 */
                        FIrDebugEvent Event;
                        Event.Type = EIrDebugEventType::BreakpointHit;
                        Event.BreakpointId = FuncBp->BreakpointId;
                        Event.MethodName = MethodDef->Name;
                        Event.FileName = FileName;
                        Event.LineNumber = LineNumber;
                        Event.IpOffset = Ip;
                        PendingEvents.Add(Event);

                        bShouldPause = true;
                    }
                }
            }
        }
    }

    /* 在锁外触发所有待处理事件，避免回调中获取其他锁造成死锁 */
    for (const FIrDebugEvent& Event : PendingEvents)
    {
        BroadcastDebugEventUnsafe(Event);
    }

    return bShouldPause;
}

void FIrDebugger::NotifyMethodEntry(FIrMethodDef* MethodDef)
{
    /* 用于在锁外触发的事件 */
    FIrDebugEvent PendingEvent;
    bool bHasEvent = false;

    {
        FScopeLock Lock(&DebuggerLock);

        if (!bIsAttached || !MethodDef)
        {
            return;
        }

        /* 递增当前方法深度 */
        CurrentMethodDepth++;

        /* 收集方法进入事件，稍后在锁外触发 */
        PendingEvent.Type = EIrDebugEventType::MethodEntry;
        PendingEvent.MethodName = MethodDef->Name;
        PendingEvent.FileName = FindSourceFileByMethod(MethodDef);
        bHasEvent = true;
    }

    /* 在锁外触发事件，避免回调中获取其他锁造成死锁 */
    if (bHasEvent)
    {
        BroadcastDebugEventUnsafe(PendingEvent);
    }
}

void FIrDebugger::NotifyMethodExit(FIrMethodDef* MethodDef)
{
    /* 用于在锁外触发的事件列表 */
    TArray<FIrDebugEvent> PendingEvents;

    {
        FScopeLock Lock(&DebuggerLock);

        if (!bIsAttached || !MethodDef)
        {
            return;
        }

        /* 递减当前方法深度 */
        CurrentMethodDepth--;

        /* 收集方法退出事件，稍后在锁外触发 */
        FIrDebugEvent Event;
        Event.Type = EIrDebugEventType::MethodExit;
        Event.MethodName = MethodDef->Name;
        Event.FileName = FindSourceFileByMethod(MethodDef);
        PendingEvents.Add(Event);

        /* StepOut 检查：如果方法深度回到目标深度，暂停 */
        if (DebugState == EIrDebugState::Stepping && StepType == EIrStepType::StepOut)
        {
            if (CurrentMethodDepth < StepMethodDepth)
            {
                DebugState = EIrDebugState::Paused;

                /* 重置继续执行事件，使 WaitForContinue 阻塞 */
                if (ContinueEvent)
                {
                    ContinueEvent->Reset();
                }

                FIrDebugEvent StepEvent;
                StepEvent.Type = EIrDebugEventType::StepComplete;
                StepEvent.MethodName = MethodDef->Name;
                StepEvent.FileName = FindSourceFileByMethod(MethodDef);
                PendingEvents.Add(StepEvent);
            }
        }
    }

    /* 在锁外触发所有待处理事件，避免回调中获取其他锁造成死锁 */
    for (const FIrDebugEvent& Event : PendingEvents)
    {
        BroadcastDebugEventUnsafe(Event);
    }
}

void FIrDebugger::NotifyExceptionThrown(FIrMethodDef* MethodDef, int32_t Ip, const FString& ExceptionMessage)
{
    /* 用于在锁外触发的事件 */
    FIrDebugEvent PendingEvent;
    bool bHasEvent = false;

    {
        FScopeLock Lock(&DebuggerLock);

        if (!bIsAttached)
        {
            return;
        }

        /* 收集异常抛出事件，稍后在锁外触发 */
        PendingEvent.Type = EIrDebugEventType::ExceptionThrown;
        PendingEvent.MethodName = MethodDef ? MethodDef->Name : TEXT("");
        PendingEvent.FileName = MethodDef ? FindSourceFileByMethod(MethodDef) : TEXT("");
        PendingEvent.LineNumber = MethodDef ? FindSourceLineByIpOffset(MethodDef, Ip) : 0;
        PendingEvent.IpOffset = Ip;
        PendingEvent.ExceptionMessage = ExceptionMessage;
        bHasEvent = true;
    }

    /* 在锁外触发事件，避免回调中获取其他锁造成死锁 */
    if (bHasEvent)
    {
        BroadcastDebugEventUnsafe(PendingEvent);
    }
}

void FIrDebugger::SetDebugInfoGenerator(FIrDebugInfoGenerator* InGenerator)
{
    FScopeLock Lock(&DebuggerLock);
    DebugInfoGeneratorPtr = InGenerator;
}

void FIrDebugger::SetMetadataContext(FIrMetadataContext* InContext)
{
    FScopeLock Lock(&DebuggerLock);
    MetadataContextPtr = InContext;
}

void FIrDebugger::WaitForContinue()
{
    /* 等待继续执行事件被触发（由 Continue/StepOver/StepInto/StepOut 设置） */
    if (ContinueEvent)
    {
        ContinueEvent->Wait();
    }
}

FIrBreakpoint* FIrDebugger::FindBreakpointByFileLine(const FString& FileName, int32_t LineNumber)
{
    for (auto& Pair : Breakpoints)
    {
        FIrBreakpoint& Bp = Pair.Value;
        if (Bp.Type == EIrBreakpointType::FileLine
            && Bp.FileName == FileName
            && Bp.LineNumber == LineNumber)
        {
            return &Bp;
        }
    }
    return nullptr;
}

FIrBreakpoint* FIrDebugger::FindBreakpointByMethodOffset(const FString& MethodName, int32_t IpOffset)
{
    for (auto& Pair : Breakpoints)
    {
        FIrBreakpoint& Bp = Pair.Value;
        if (Bp.Type == EIrBreakpointType::MethodOffset
            && Bp.MethodName == MethodName
            && Bp.IpOffset == IpOffset)
        {
            return &Bp;
        }
    }
    return nullptr;
}

FIrBreakpoint* FIrDebugger::FindBreakpointByFunctionName(const FString& MethodName)
{
    for (auto& Pair : Breakpoints)
    {
        FIrBreakpoint& Bp = Pair.Value;
        if (Bp.Type == EIrBreakpointType::FunctionBreak
            && Bp.MethodName == MethodName)
        {
            return &Bp;
        }
    }
    return nullptr;
}

bool FIrDebugger::EvaluateBreakpointCondition(const FIrBreakpoint& Bp, FIrStackFrame* Frame)
{
    /* 条件断点求值：简化实现，支持简单的变量比较
     * 完整实现需要表达式解析器 */
    if (!Bp.bIsConditional || Bp.Condition.IsEmpty())
    {
        return true;
    }

    /* 简单条件解析：支持 "变量名==值" 格式 */
    int32_t EqPos;
    if (Bp.Condition.FindChar('=', EqPos))
    {
        FString VarName = Bp.Condition.Left(EqPos).TrimStartAndEnd();
        FString ExpectedValue = Bp.Condition.Mid(EqPos + 1).TrimStartAndEnd();

        /* 从栈帧中查找变量值 */
        if (Frame)
        {
            FString ActualValue = EvaluateExpression(VarName, 0);
            return ActualValue == ExpectedValue;
        }
    }

    return true;
}

bool FIrDebugger::CheckHitCount(FIrBreakpoint& Bp)
{
    /* 命中次数断点检查：当前命中次数 >= 目标命中次数时触发 */
    if (!Bp.bHitCountBreak)
    {
        return true;
    }

    return Bp.HitCount >= Bp.TargetHitCount;
}

void FIrDebugger::FireDebugEvent(const FIrDebugEvent& Event)
{
    /* 在锁外触发回调，避免死锁
     * 如果当前线程持有DebuggerLock，先释放锁再广播事件
     * 使用TryLock模式检测是否已持有锁（FScopeLock不支持TryLock，
     * 因此采用先释放再重新获取的方式）
     * 注意：此方法在 FScopeLock 作用域内被调用时，
     * 需要临时释放锁以避免回调中获取其他锁造成死锁 */
    DebuggerLock.Unlock();
    OnDebugEvent.Broadcast(Event);
    DebuggerLock.Lock();
}

/** 在锁外广播调试事件（从FireDebugEvent调用，确保不持有锁） */
void FIrDebugger::BroadcastDebugEventUnsafe(const FIrDebugEvent& Event)
{
    /* 直接广播，调用方需确保不持有DebuggerLock */
    OnDebugEvent.Broadcast(Event);
}

int32_t FIrDebugger::FindSourceLineByIpOffset(FIrMethodDef* MethodDef, int32_t IpOffset) const
{
    if (!MethodDef || !DebugInfoGeneratorPtr)
    {
        return 0;
    }

    /* 通过调试信息生成器查找源码行号 */
    return DebugInfoGeneratorPtr->FindSourceLine(MethodDef, IpOffset);
}

FString FIrDebugger::FindSourceFileByMethod(FIrMethodDef* MethodDef) const
{
    if (!MethodDef || !DebugInfoGeneratorPtr)
    {
        return TEXT("");
    }

    /* 通过调试信息生成器查找源文件路径 */
    return DebugInfoGeneratorPtr->FindSourceFile(MethodDef);
}
