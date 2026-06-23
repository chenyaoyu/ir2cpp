#include "Interpreter/Interpreter.h"
#include "Interpreter/StackFrame.h"
#include "Interpreter/InstHandlers.h"
#include "Interpreter/CallDispatcher.h"
#include "Interpreter/InlineCacheManager.h"
#include "Metadata/MetadataTypes.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrMethod.h"
#include "Profiler/IrProfiler.h"
#include "Debug/IrDebugger.h"
#include "ThreadSafety/IrSafepoint.h"

/**
 * 获取线程本地的 SafepointThreadInfo 指针
 * 用于在 Execute 方法入口注册线程后，将线程信息传递给 ExecuteInner
 * 避免修改 ExecuteInner 的签名（保留原有函数逻辑）
 * @return 当前线程的 SafepointThreadInfo 指针引用（thread_local）
 */
static FIrSafepointThreadInfo*& GetThreadLocalSafepointInfo()
{
    static thread_local FIrSafepointThreadInfo* Info = nullptr;
    return Info;
}

/** Safepoint 检查间隔：每执行 N 条指令检查一次 safepoint 状态 */
static constexpr int32_t SAFEOPOINT_CHECK_INTERVAL = 1024;

FIrInterpreter::FIrInterpreter()
    : MetadataContext(nullptr)
    , CallDepth(0)
    , InterpMode(EIrInterpMode::Switch)
    , ThreadedInterp(nullptr)
    , ProfilerPtr(nullptr)
    , DebuggerPtr(nullptr)
    , InlineCacheManagerPtr(nullptr)
    , StwRwLock(nullptr)
    , SafepointManagerPtr(nullptr)
{
    /* 创建 Threaded 解释器实例 */
    ThreadedInterp = new FIrThreadedInterpreter();
    ThreadedInterp->SetOuterInterpreter(this);
}

FIrInterpreter::~FIrInterpreter()
{
    /* 释放 Threaded 解释器实例 */
    if (ThreadedInterp)
    {
        delete ThreadedInterp;
        ThreadedInterp = nullptr;
    }

    /* 释放栈帧池中所有缓存的栈帧 */
    for (FIrStackFrame* Frame : FramePool)
    {
        delete Frame;
    }
    FramePool.Empty();
}

EIrExecResult FIrInterpreter::Execute(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue)
{
    /* 修复 P0-3：STW 机制 - 持有读锁执行方法
     *  PatchLoader 在替换 IR 代码时持有写锁，会等待所有读锁释放
     *  确保 IR 代码替换期间没有线程在执行旧代码
     *  使用 FIrReentrantReadScopeLock RAII 自动管理读锁生命周期
     *  当 StwRwLock 为 nullptr 时跳过加锁（向后兼容未初始化场景）
     *
     *  架构师审查修复：FRWLock 读锁不可重入，但 Execute 会被递归调用
     *    - CallDispatcher::CallHotUpdateMethod → Interpreter::Execute
     *    - AotBridge::ReverseCall 回调 → Interpreter::Execute
     *  改用 FIrReentrantReadScopeLock，通过 thread_local 计数实现可重入语义，
     *  仅在最外层 Execute（计数为 0 时）获取/释放读锁，避免同线程死锁
     *
     *  Phase 6：Safepoint 机制优化
     *  当 SafepointManagerPtr 有效时，跳过粗粒度读写锁，改用 Safepoint 机制
     *  解释器在 Execute 入口注册线程，在循环回边/方法调用时检查 safepoint 状态
     *  PatchLoader 替换 IR 代码前调用 RequestSafepoint，等待所有线程进入 safepoint
     *  此方案减少了长时间方法对补丁加载的阻塞，提升 STW 响应速度 */
    FIrReentrantReadScopeLock StwReadLock(SafepointManagerPtr ? nullptr : StwRwLock);

    /* Phase 6：Safepoint 机制 - 注册当前线程
     *  当 SafepointManagerPtr 有效时，注册线程到 SafepointManager
     *  线程信息在 ExecuteInner 的循环回边/方法调用时用于 CheckSafepoint
     *  使用 thread_local 变量传递线程信息，避免修改 ExecuteInner 签名 */
    FIrSafepointThreadInfo* SafepointThreadInfo = nullptr;
    if (SafepointManagerPtr)
    {
        SafepointThreadInfo = SafepointManagerPtr->RegisterThread();
        /* 设置 thread_local 变量，供 ExecuteInner 访问 */
        GetThreadLocalSafepointInfo() = SafepointThreadInfo;
    }

    /* RAII 守卫：确保方法退出时注销线程并清理 thread_local 变量 */
    struct FSafepointThreadGuard
    {
        FIrSafepointManager* Manager;
        FIrSafepointThreadInfo* Info;
        ~FSafepointThreadGuard()
        {
            if (Manager && Info)
            {
                Manager->UnregisterThread(Info);
            }
            /* 清理 thread_local 变量 */
            GetThreadLocalSafepointInfo() = nullptr;
        }
    } SafepointGuard{ SafepointManagerPtr, SafepointThreadInfo };

    /* 参数校验 */
    if (!Method)
    {
        return EIrExecResult::InvalidOpcode;
    }

    if (!Method->IrCode || Method->IrCodeSize == 0)
    {
        return EIrExecResult::InvalidOpcode;
    }

    /* 调用深度检查，防止栈溢出 */
    if (CallDepth >= MAX_CALL_DEPTH)
    {
        return EIrExecResult::StackOverflow;
    }

    /* 分配栈帧 */
    int32_t RegCount = Method->RegCount > 0 ? Method->RegCount : (Method->LocalCount + Method->ParamCount + 1);
    int32_t ParamCount = Method->ParamCount;
    FIrStackFrame* Frame = AllocateFrame(RegCount, ParamCount);
    if (!Frame)
    {
        return EIrExecResult::StackOverflow;
    }

    /* 将参数写入栈帧寄存器 */
    for (int32_t i = 0; i < ArgCount && i < ParamCount && Args; ++i)
    {
        if (i < static_cast<int32_t>(Method->ParamTypes.Num()))
        {
            EIrpStackType ParamType = Method->ParamTypes[i];
            switch (ParamType)
            {
            case EIrpStackType::I4:
            case EIrpStackType::I8:
            case EIrpStackType::Ptr:
                Frame->SetIntReg(i, Args[i] ? *static_cast<int64_t*>(Args[i]) : 0);
                Frame->SetRegType(i, ParamType);
                break;
            case EIrpStackType::R4:
            case EIrpStackType::R8:
                Frame->SetFloatReg(i, Args[i] ? *static_cast<double*>(Args[i]) : 0.0);
                Frame->SetRegType(i, ParamType);
                break;
            case EIrpStackType::Ref:
            case EIrpStackType::Obj:
                Frame->SetRefReg(i, Args[i] ? *static_cast<void**>(Args[i]) : nullptr);
                Frame->SetRegType(i, ParamType);
                break;
            default:
                /* 值类型等按引用传递 */
                Frame->SetRefReg(i, Args[i]);
                Frame->SetRegType(i, ParamType);
                break;
            }
        }
        else
        {
            /* 缺少类型信息时默认按引用传递 */
            Frame->SetRefReg(i, Args[i]);
            Frame->SetRegType(i, EIrpStackType::Ref);
        }
    }

    /* 递增调用深度 */
    ++CallDepth;

    /* Profiler 采集：方法调用开始（仅在 Profiler 启用时采集，避免性能开销） */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        ProfilerPtr->BeginMethodCall(Method->Name);
    }

    /* 保存当前异常状态到栈中（跨方法传播安全） */
    PushExceptionState();

    /* 调试器通知：方法进入 */
    if (DebuggerPtr && DebuggerPtr->IsAttached())
    {
        DebuggerPtr->NotifyMethodEntry(Method);
    }

    /* 根据执行模式选择执行路径 */
    EIrExecResult Result = EIrExecResult::Success;
    EIrInterpMode EffectiveMode = InterpMode;

    /* Auto 模式：根据方法特征自动选择
     * 热点方法（IrCodeSize 较大或调用频率高）使用 Threaded 模式
     * 非热点方法使用 Switch 模式（减少内存占用） */
    if (EffectiveMode == EIrInterpMode::Auto)
    {
        EffectiveMode = (Method->IrCodeSize > 256) ? EIrInterpMode::Threaded : EIrInterpMode::Switch;
    }

    if (EffectiveMode == EIrInterpMode::Threaded && ThreadedInterp)
    {
        /* Threaded 模式：通过 dispatch table 分发指令 */
        ThreadedInterp->SetMetadataContext(MetadataContext);
        Result = ThreadedInterp->ExecuteThreaded(Method, *Frame, Method->IrCode, Method->IrCodeSize);

        /* 同步异常状态 */
        if (ThreadedInterp->GetExceptionState().bIsUnwinding)
        {
            ExceptionState = ThreadedInterp->GetExceptionState();
            Result = EIrExecResult::Exception;
        }
    }
    else
    {
        /* Switch 模式：传统 switch 分发 */
        Result = ExecuteInner(Method, *Frame, Method->IrCode, Method->IrCodeSize);
    }

    /* 如果执行成功，清除异常状态；如果异常，保留异常状态供上层处理 */
    if (Result == EIrExecResult::Success)
    {
        ExceptionState.Reset();
    }
    else if (Result == EIrExecResult::Exception)
    {
        /* 记录异常调用栈 */
        ExceptionState.CallStack.Add(FString::Printf(TEXT("%s@IP%d"), *Method->Name, ExceptionState.ThrowIp));
    }

    /* 弹出保存的异常状态（如果当前方法没有异常则恢复上层状态） */
    if (Result != EIrExecResult::Exception)
    {
        FIrExceptionState SavedState = PopExceptionState();
        if (SavedState.bIsUnwinding)
        {
            /* 上层有未处理的异常，恢复并传播 */
            ExceptionState = MoveTemp(SavedState);
            Result = EIrExecResult::Exception;
        }
    }
    else
    {
        /* 当前方法有异常，丢弃保存的上层状态（已被当前异常替换） */
        PopExceptionState();
    }

    /* 递减调用深度 */
    --CallDepth;

    /* 调试器通知：方法退出 */
    if (DebuggerPtr && DebuggerPtr->IsAttached())
    {
        DebuggerPtr->NotifyMethodExit(Method);
    }

    /* Profiler 采集：方法调用结束（仅在 Profiler 启用时采集，避免性能开销） */
    if (ProfilerPtr && ProfilerPtr->IsEnabled())
    {
        ProfilerPtr->EndMethodCall(Method->Name);
    }

    /* 提取返回值 */
    if (RetValue && Result == EIrExecResult::Success && Method->ReturnType != EIrTypeKind::Void)
    {
        EIrpStackType RetStackType = EIrpStackType::I4;
        switch (Method->ReturnType)
        {
        case EIrTypeKind::I4:
        case EIrTypeKind::I8:
        case EIrTypeKind::Ptr:
        case EIrTypeKind::FnPtr:
            RetStackType = (Method->ReturnType == EIrTypeKind::I8) ? EIrpStackType::I8 : EIrpStackType::I4;
            if (Method->ReturnType == EIrTypeKind::Ptr || Method->ReturnType == EIrTypeKind::FnPtr)
            {
                RetStackType = EIrpStackType::Ptr;
            }
            *RetValue = reinterpret_cast<void*>(Frame->GetIntReg(0));
            break;
        case EIrTypeKind::R4:
        case EIrTypeKind::R8:
            RetStackType = (Method->ReturnType == EIrTypeKind::R4) ? EIrpStackType::R4 : EIrpStackType::R8;
            {
                double FloatVal = Frame->GetFloatReg(0);
                *RetValue = reinterpret_cast<void*>(*reinterpret_cast<int64_t*>(&FloatVal));
            }
            break;
        case EIrTypeKind::Ref:
        case EIrTypeKind::Class:
        case EIrTypeKind::Array:
        case EIrTypeKind::SzArray:
        case EIrTypeKind::GenericInst:
        case EIrTypeKind::ByRef:
            *RetValue = Frame->GetRefReg(0);
            break;
        case EIrTypeKind::ValueType:
            *RetValue = Frame->GetRefReg(0);
            break;
        default:
            break;
        }
    }

    /* 释放栈帧 */
    FreeFrame(Frame);

    return Result;
}

EIrExecResult FIrInterpreter::ExecuteInner(FIrMethodDef* MethodDef, FIrStackFrame& Frame, const uint8* IrCode, uint32_t IrCodeSize)
{
    if (!IrCode || IrCodeSize == 0)
    {
        return EIrExecResult::InvalidOpcode;
    }

    /* 创建指令处理器和调用分派器 */
    FIrCallDispatcher Dispatcher;
    Dispatcher.SetInterpreter(this);
    Dispatcher.SetMetadataContext(MetadataContext);
    /* 设置内联缓存管理器，使 CallDispatcher 能够使用多态内联缓存 */
    Dispatcher.SetInlineCacheManager(InlineCacheManagerPtr);

    FIrInstHandlers InstHandlers;
    InstHandlers.SetMetadataContext(MetadataContext);
    InstHandlers.SetCallDispatcher(&Dispatcher);
    InstHandlers.SetInterpreter(this);
    InstHandlers.SetCurrentMethodDef(MethodDef);

    /* 指令指针 */
    uint32_t Ip = 0;

    /* 当前执行的方法定义（用于异常处理查找） */
    FIrMethodDef* CurrentMethodDef = MethodDef;

    /* Phase 6：Safepoint 检查计数器
     *  每执行 SAFEOPOINT_CHECK_INTERVAL 条指令检查一次 safepoint 状态
     *  避免每条指令都检查造成性能开销 */
    int32_t SafepointCheckCounter = 0;

    /* 获取当前线程的 SafepointThreadInfo（thread_local） */
    FIrSafepointThreadInfo* LocalSafepointInfo = GetThreadLocalSafepointInfo();

    while (Ip < IrCodeSize)
    {
        /* Phase 6：Safepoint 检查点
         *  每执行 SAFEOPOINT_CHECK_INTERVAL 条指令检查一次
         *  当全局状态为 RequestSafepoint 时，当前线程进入 safepoint 并阻塞
         *  这允许 PatchLoader 在不阻塞整个方法执行的情况下替换 IR 代码 */
        if (LocalSafepointInfo && SafepointManagerPtr)
        {
            if (++SafepointCheckCounter >= SAFEOPOINT_CHECK_INTERVAL)
            {
                SafepointCheckCounter = 0;
                /* 轻量级检查：仅当全局状态为 RequestSafepoint 时才进入阻塞流程 */
                if (SafepointManagerPtr->ShouldEnterSafepoint())
                {
                    SafepointManagerPtr->CheckSafepoint(LocalSafepointInfo);
                }
            }
        }

        /* 记录当前指令起始 IP（用于异常处理和 leave 检查） */
        uint32_t InstStartIp = Ip;

        /* 解码操作码 */
        EIrpOpcode Opcode = DecodeOpcode(IrCode, Ip);

        /* 解码完整指令 */
        FIrpInstruction Inst = DecodeInstruction(IrCode, Ip, Opcode);

        /* 更新指令处理器的当前 IP（用于 HandleLeave 检查 finally 边界） */
        InstHandlers.SetCurrentIp(InstStartIp);

        /* 调试器断点检查：每条指令执行前检查是否有断点命中 */
        if (DebuggerPtr && DebuggerPtr->IsAttached())
        {
            if (DebuggerPtr->CheckBreakpoint(CurrentMethodDef, static_cast<int32_t>(InstStartIp), &Frame))
            {
                /* 命中断点或单步完成，暂停执行等待调试器继续 */
                DebuggerPtr->WaitForContinue();
            }
        }

        /* 分发指令到处理器 */
        int32_t BranchTarget = -1;
        EIrInstResult Result = InstHandlers.HandleInstruction(Opcode, Inst, Frame, BranchTarget);

        switch (Result)
        {
        case EIrInstResult::Continue:
            /* 继续下一条指令，Ip 已在 DecodeInstruction 中推进 */
            break;

        case EIrInstResult::Branch:
            /* 跳转到目标偏移 */
            Ip = static_cast<uint32_t>(BranchTarget);
            continue;

        case EIrInstResult::Return:
            /* 方法正常返回 */
            return EIrExecResult::Success;

        case EIrInstResult::Leave:
        {
            /* IrpLeave 指令：需要检查是否跨越了 try/finally 边界
             * 如果 leave 目标在当前 try/finally 块之外，必须先执行 finally */
            int32_t LeaveIp = static_cast<int32_t>(InstStartIp);
            int32_t LeaveTarget = BranchTarget;
            int32_t FinallyIp = -1, FinallyEndIp = -1, TryEndIp = -1;

            if (FindLeaveFinallyHandler(CurrentMethodDef, LeaveIp, LeaveTarget,
                                         FinallyIp, FinallyEndIp, TryEndIp))
            {
                /* 需要先执行 finally 块：设置 finally 状态并跳转到 finally */
                Frame.bInFinallyBlock = true;
                Frame.bFinallyFromException = false;
                Frame.LeaveTargetIp = LeaveTarget;
                Frame.PendingException = nullptr;
                Frame.PendingExceptionTypeIndex = -1;
                Ip = static_cast<uint32_t>(FinallyIp);
                continue;
            }

            /* 没有需要执行的 finally，直接跳转 */
            Ip = static_cast<uint32_t>(LeaveTarget);
            continue;
        }

        case EIrInstResult::Exception:
        {
            /* 抛出异常，将异常对象保存到异常状态 */
            void* PendingException = Frame.GetRefReg(0);
            int32_t ExceptionIp = static_cast<int32_t>(InstStartIp);

            /* 调试器通知：异常抛出 */
            if (DebuggerPtr && DebuggerPtr->IsAttached())
            {
                DebuggerPtr->NotifyExceptionThrown(CurrentMethodDef, ExceptionIp, TEXT(""));
            }

            /* 保存异常到异常状态，用于跨方法传播 */
            ExceptionState.ExceptionObject = PendingException;
            ExceptionState.ThrowIp = ExceptionIp;
            ExceptionState.bIsUnwinding = true;

            /* 尝试从异常对象获取类型索引 */
            UIrObject* ExObj = reinterpret_cast<UIrObject*>(PendingException);
            ExceptionState.ExceptionTypeIndex = (ExObj && ExObj->TypeId >= 0) ? ExObj->TypeId : -1;

            /* 栈展开循环：在当前方法中查找匹配的异常处理器 */
            int32_t SearchIp = ExceptionIp;
            bool bHandled = false;

            while (!bHandled)
            {
                /* 1. 首先查找当前 IP 所在的 finally/fault 处理器（保证 finally 先执行） */
                int32_t BestFinallyIp = -1;
                int32_t BestFinallyEndIp = -1;
                int32_t BestFinallyTryStart = -1;
                int32_t BestFinallyTryEnd = -1;
                bool bHasFinally = false;

                for (const FIrpSerializedExHandler& Handler : CurrentMethodDef->ExHandlers)
                {
                    if (SearchIp >= Handler.TryStart && SearchIp < Handler.TryEnd)
                    {
                        if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally)
                            || Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Fault))
                        {
                            /* finally/fault: 选择最内层（TryStart 最大）的 */
                            if (BestFinallyTryStart < 0 || Handler.TryStart > BestFinallyTryStart)
                            {
                                BestFinallyIp = Handler.HandlerStart;
                                BestFinallyEndIp = Handler.HandlerEnd;
                                BestFinallyTryStart = Handler.TryStart;
                                BestFinallyTryEnd = Handler.TryEnd;
                                bHasFinally = true;
                            }
                        }
                    }
                }

                if (bHasFinally)
                {
                    /* 执行 finally/fault 块：设置 finally 状态，跳转到 finally 起始 IP
                     * 使用主循环执行 finally 块（支持嵌套 try/catch/finally） */
                    Frame.bInFinallyBlock = true;
                    Frame.bFinallyFromException = true;
                    Frame.PendingException = PendingException;
                    Frame.PendingExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                    Frame.LeaveTargetIp = -1; /* 异常触发的 finally，无 leave 目标 */

                    /* 从 finally 起始 IP 开始执行，主循环会处理所有指令包括嵌套异常 */
                    Ip = static_cast<uint32_t>(BestFinallyIp);
                    bHandled = true;
                    break;
                }

                /* 2. 没有 finally/fault，查找 catch/filter 处理器 */
                int32_t HandlerIp = -1;
                int32_t HandlerKind = -1;
                int32_t HandlerEndIp = -1;

                if (FindBestExceptionHandler(CurrentMethodDef, SearchIp,
                    ExceptionState.ExceptionTypeIndex, HandlerIp, HandlerKind, HandlerEndIp))
                {
                    if (HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Catch))
                    {
                        /* catch 处理器：保存异常快照（用于 rethrow），将异常对象存入寄存器 0 */
                        Frame.SavedExceptionObject = PendingException;
                        Frame.SavedExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                        Frame.SavedThrowIp = ExceptionState.ThrowIp;

                        Frame.SetRefReg(0, PendingException);
                        Frame.SetRegType(0, EIrpStackType::Obj);
                        ExceptionState.bIsUnwinding = false;
                        ExceptionState.ExceptionObject = nullptr;
                        Ip = static_cast<uint32_t>(HandlerIp);
                        bHandled = true;
                        break;
                    }
                    else if (HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Filter))
                    {
                        /* filter 处理器：执行 filter 代码判断是否匹配 */
                        bool bFilterMatch = ExecuteFilter(CurrentMethodDef, Frame,
                            IrCode, IrCodeSize, HandlerIp, PendingException);
                        if (bFilterMatch)
                        {
                            /* filter 匹配：保存异常快照，进入 catch 处理器 */
                            Frame.SavedExceptionObject = PendingException;
                            Frame.SavedExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                            Frame.SavedThrowIp = ExceptionState.ThrowIp;

                            Frame.SetRefReg(0, PendingException);
                            Frame.SetRegType(0, EIrpStackType::Obj);
                            ExceptionState.bIsUnwinding = false;
                            ExceptionState.ExceptionObject = nullptr;
                            /* filter 匹配后跳转到 handler 之后的 catch 块
                             * FilterStart 是 filter 代码起始，handler 是 catch 块起始
                             * 对于 filter，HandlerIp 指向 FilterStart，真正的 catch 块在 HandlerEndIp 之后
                             * 但在简化实现中，HandlerIp 就是 catch 处理器入口 */
                            Ip = static_cast<uint32_t>(HandlerIp);
                            bHandled = true;
                            break;
                        }
                        /* filter 不匹配，继续查找 */
                    }
                }

                /* 3. 当前方法没有匹配的处理器，异常传播到调用方 */
                ExceptionState.ExceptionObject = PendingException;
                ExceptionState.bIsUnwinding = true;
                return EIrExecResult::Exception;
            }
            continue;
        }

        case EIrInstResult::LeaveFinally:
        {
            /* EndFinally 指令返回的特殊结果，由 ExecuteInner 处理 */
            if (Frame.bFinallyFromException)
            {
                /* 因异常进入 finally：继续栈展开
                 * 重新触发异常处理，从 try 块外层继续查找处理器 */
                void* PendingException = Frame.PendingException;
                Frame.bInFinallyBlock = false;
                Frame.bFinallyFromException = false;

                /* 重新抛出异常，从当前 IP 之后继续查找处理器
                 * 需要找到当前 finally 对应的 try 块的结束位置 */
                int32_t SearchIp = static_cast<int32_t>(Ip);
                /* 查找包含当前 IP 的 finally 处理器对应的 try 块结束位置 */
                for (const FIrpSerializedExHandler& Handler : CurrentMethodDef->ExHandlers)
                {
                    if (Ip >= static_cast<uint32_t>(Handler.HandlerStart)
                        && Ip < static_cast<uint32_t>(Handler.HandlerEnd)
                        && (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally)
                            || Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Fault)))
                    {
                        SearchIp = Handler.TryEnd;
                        break;
                    }
                }

                /* 恢复异常状态 */
                ExceptionState.ExceptionObject = PendingException;
                ExceptionState.ExceptionTypeIndex = Frame.PendingExceptionTypeIndex;
                ExceptionState.bIsUnwinding = true;
                Frame.SetRefReg(0, PendingException);
                Frame.SetRegType(0, EIrpStackType::Obj);

                /* 继续栈展开循环：查找更外层的 finally 或 catch */
                bool bOuterHandled = false;
                while (!bOuterHandled)
                {
                    /* 查找外层 finally/fault */
                    int32_t OuterFinallyIp = -1, OuterFinallyEndIp = -1;
                    int32_t OuterTryStart = -1, OuterTryEnd = -1;
                    bool bHasOuterFinally = false;

                    for (const FIrpSerializedExHandler& Handler : CurrentMethodDef->ExHandlers)
                    {
                        if (SearchIp >= Handler.TryStart && SearchIp < Handler.TryEnd)
                        {
                            if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally)
                                || Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Fault))
                            {
                                if (OuterTryStart < 0 || Handler.TryStart > OuterTryStart)
                                {
                                    OuterFinallyIp = Handler.HandlerStart;
                                    OuterFinallyEndIp = Handler.HandlerEnd;
                                    OuterTryStart = Handler.TryStart;
                                    OuterTryEnd = Handler.TryEnd;
                                    bHasOuterFinally = true;
                                }
                            }
                        }
                    }

                    if (bHasOuterFinally)
                    {
                        /* 执行外层 finally */
                        Frame.bInFinallyBlock = true;
                        Frame.bFinallyFromException = true;
                        Frame.PendingException = PendingException;
                        Frame.PendingExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                        Frame.LeaveTargetIp = -1;
                        Ip = static_cast<uint32_t>(OuterFinallyIp);
                        bOuterHandled = true;
                        break;
                    }

                    /* 查找外层 catch/filter */
                    int32_t HandlerIp = -1, HandlerKind = -1, HandlerEndIp = -1;
                    if (FindBestExceptionHandler(CurrentMethodDef, SearchIp,
                        ExceptionState.ExceptionTypeIndex, HandlerIp, HandlerKind, HandlerEndIp))
                    {
                        if (HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Catch))
                        {
                            Frame.SavedExceptionObject = PendingException;
                            Frame.SavedExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                            Frame.SavedThrowIp = ExceptionState.ThrowIp;

                            Frame.SetRefReg(0, PendingException);
                            Frame.SetRegType(0, EIrpStackType::Obj);
                            ExceptionState.bIsUnwinding = false;
                            ExceptionState.ExceptionObject = nullptr;
                            Ip = static_cast<uint32_t>(HandlerIp);
                            bOuterHandled = true;
                            break;
                        }
                        else if (HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Filter))
                        {
                            bool bFilterMatch = ExecuteFilter(CurrentMethodDef, Frame,
                                IrCode, IrCodeSize, HandlerIp, PendingException);
                            if (bFilterMatch)
                            {
                                Frame.SavedExceptionObject = PendingException;
                                Frame.SavedExceptionTypeIndex = ExceptionState.ExceptionTypeIndex;
                                Frame.SavedThrowIp = ExceptionState.ThrowIp;

                                Frame.SetRefReg(0, PendingException);
                                Frame.SetRegType(0, EIrpStackType::Obj);
                                ExceptionState.bIsUnwinding = false;
                                ExceptionState.ExceptionObject = nullptr;
                                Ip = static_cast<uint32_t>(HandlerIp);
                                bOuterHandled = true;
                                break;
                            }
                        }
                    }

                    /* 无匹配处理器，传播到调用方 */
                    ExceptionState.ExceptionObject = PendingException;
                    ExceptionState.bIsUnwinding = true;
                    return EIrExecResult::Exception;
                }
                continue;
            }
            else if (Frame.LeaveTargetIp >= 0)
            {
                /* 因 leave 进入 finally：跳转到 leave 目标 */
                int32_t Target = Frame.LeaveTargetIp;
                Frame.bInFinallyBlock = false;
                Frame.bFinallyFromException = false;
                Frame.LeaveTargetIp = -1;
                Ip = static_cast<uint32_t>(Target);
                continue;
            }
            /* 正常流程中的 EndFinally，继续下一条指令 */
            Frame.bInFinallyBlock = false;
            Frame.bFinallyFromException = false;
            break;
        }

        case EIrInstResult::NotImplemented:
            return EIrExecResult::NotImplemented;

        case EIrInstResult::InvalidOpcode:
            return EIrExecResult::InvalidOpcode;

        default:
            return EIrExecResult::InvalidOpcode;
        }
    }

    return EIrExecResult::Success;
}

FIrStackFrame* FIrInterpreter::AllocateFrame(int32_t RegCount, int32_t ParamCount)
{
    /* 尝试从栈帧池中复用 */
    for (int32_t i = 0; i < FramePool.Num(); ++i)
    {
        FIrStackFrame* PooledFrame = FramePool[i];
        if (PooledFrame && PooledFrame->GetRegCount() >= RegCount)
        {
            /* 找到可复用的栈帧，从池中移除 */
            FramePool.RemoveAtSwap(i);
            return PooledFrame;
        }
    }

    /* 池中没有可用的，创建新栈帧 */
    FIrStackFrame* NewFrame = new FIrStackFrame(RegCount, ParamCount);
    return NewFrame;
}

void FIrInterpreter::FreeFrame(FIrStackFrame* Frame)
{
    if (!Frame)
    {
        return;
    }

    /* 释放栈帧持有的动态分配内存块 */
    for (void* Block : Frame->OwnedMemoryBlocks)
    {
        if (Block)
        {
            FMemory::Free(Block);
        }
    }
    Frame->OwnedMemoryBlocks.Empty();

    /* 清空持有的字符串 */
    Frame->OwnedStrings.Empty();

    /* 重置栈帧寄存器值 */
    for (int32_t i = 0; i < Frame->GetRegCount(); ++i)
    {
        Frame->SetIntReg(i, 0);
        Frame->SetFloatReg(i, 0.0);
        Frame->SetRefReg(i, nullptr);
        Frame->SetRegType(i, EIrpStackType::I4);
    }

    /* 重置栈帧异常状态 */
    Frame->PendingException = nullptr;
    Frame->PendingExceptionTypeIndex = -1;
    Frame->bInFinallyBlock = false;
    Frame->LeaveTargetIp = -1;
    Frame->bFinallyFromException = false;
    Frame->SavedExceptionObject = nullptr;
    Frame->SavedExceptionTypeIndex = -1;
    Frame->SavedThrowIp = -1;

    /* 检查栈帧池容量，超过上限则直接删除 */
    if (FramePool.Num() >= MAX_FRAME_POOL_SIZE)
    {
        delete Frame;
        return;
    }

    /* 放回栈帧池 */
    FramePool.Add(Frame);
}

bool FIrInterpreter::FindExceptionHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                                            int32_t CatchTypeIndex, int32_t& OutHandlerIp,
                                            int32_t& OutHandlerEndIp)
{
    if (!MethodDef)
    {
        return false;
    }

    /* 遍历方法的所有异常处理器 */
    for (const FIrpSerializedExHandler& Handler : MethodDef->ExHandlers)
    {
        /* 检查当前指令偏移是否在 try 块范围内 */
        if (CurrentIp >= Handler.TryStart && CurrentIp < Handler.TryEnd)
        {
            if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Catch))
            {
                /* catch 处理器：检查异常类型是否匹配（-1 表示 catch all） */
                if (Handler.CatchTypeIndex < 0 || Handler.CatchTypeIndex == CatchTypeIndex)
                {
                    OutHandlerIp = Handler.HandlerStart;
                    OutHandlerEndIp = Handler.HandlerEnd;
                    return true;
                }
            }
            else if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally)
                     || Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Fault))
            {
                /* finally/fault 处理器：始终匹配 */
                OutHandlerIp = Handler.HandlerStart;
                OutHandlerEndIp = Handler.HandlerEnd;
                return true;
            }
        }
    }

    return false;
}

bool FIrInterpreter::FindFinallyHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                                         int32_t& OutHandlerIp, int32_t& OutHandlerEndIp)
{
    if (!MethodDef)
    {
        return false;
    }

    /* 查找包含当前 IP 的最内层 finally/fault 处理器 */
    int32_t BestTryStart = -1;
    for (const FIrpSerializedExHandler& Handler : MethodDef->ExHandlers)
    {
        if (CurrentIp >= Handler.TryStart && CurrentIp < Handler.TryEnd)
        {
            if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally)
                || Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Fault))
            {
                /* 选择最内层（TryStart 最大）的 finally/fault */
                if (BestTryStart < 0 || Handler.TryStart > BestTryStart)
                {
                    OutHandlerIp = Handler.HandlerStart;
                    OutHandlerEndIp = Handler.HandlerEnd;
                    BestTryStart = Handler.TryStart;
                }
            }
        }
    }

    return BestTryStart >= 0;
}

bool FIrInterpreter::IsExceptionTypeMatch(int32_t ExceptionTypeIndex, int32_t CatchTypeIndex) const
{
    /* -1 表示 catch all，始终匹配 */
    if (CatchTypeIndex < 0)
    {
        return true;
    }

    /* 异常类型未知，只匹配 catch all */
    if (ExceptionTypeIndex < 0)
    {
        return false;
    }

    /* 类型索引完全匹配 */
    if (ExceptionTypeIndex == CatchTypeIndex)
    {
        return true;
    }

    /* 继承检查：查看异常类型是否为 catch 类型的子类 */
    if (MetadataContext && ExceptionTypeIndex >= 0 && ExceptionTypeIndex < MetadataContext->TypeDefs.Num()
        && CatchTypeIndex >= 0 && CatchTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* ExceptionType = MetadataContext->TypeDefs[ExceptionTypeIndex];
        FIrTypeDef* CatchType = MetadataContext->TypeDefs[CatchTypeIndex];
        if (ExceptionType && CatchType && ExceptionType->IsSubclassOf(CatchType))
        {
            return true;
        }
    }

    return false;
}

bool FIrInterpreter::FindBestExceptionHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                                               int32_t ExceptionTypeIndex, int32_t& OutHandlerIp,
                                               int32_t& OutHandlerKind, int32_t& OutHandlerEndIp)
{
    if (!MethodDef)
    {
        return false;
    }

    /* 查找包含当前 IP 的最内层匹配的 catch/filter 处理器
     * 优先级：最内层（TryStart 最大）的处理器 */
    int32_t BestTryStart = -1;

    for (const FIrpSerializedExHandler& Handler : MethodDef->ExHandlers)
    {
        /* 检查当前指令偏移是否在 try 块范围内 */
        if (CurrentIp >= Handler.TryStart && CurrentIp < Handler.TryEnd)
        {
            if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Catch))
            {
                /* catch 处理器：检查异常类型是否匹配（支持继承） */
                if (IsExceptionTypeMatch(ExceptionTypeIndex, Handler.CatchTypeIndex))
                {
                    /* 选择最内层的匹配处理器 */
                    if (BestTryStart < 0 || Handler.TryStart > BestTryStart)
                    {
                        OutHandlerIp = Handler.HandlerStart;
                        OutHandlerKind = static_cast<int32_t>(EIrExHandlerKind::Catch);
                        OutHandlerEndIp = Handler.HandlerEnd;
                        BestTryStart = Handler.TryStart;
                    }
                }
            }
            else if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Filter))
            {
                /* filter 处理器：需要执行 filter 代码判断
                 * 注意：filter 的实际执行在 ExecuteInner 中进行
                 * 此处仅标记为候选，由调用方执行 filter 代码 */
                if (BestTryStart < 0 || Handler.TryStart > BestTryStart)
                {
                    OutHandlerIp = Handler.HandlerStart;
                    OutHandlerKind = static_cast<int32_t>(EIrExHandlerKind::Filter);
                    OutHandlerEndIp = Handler.HandlerEnd;
                    BestTryStart = Handler.TryStart;
                }
            }
        }
    }

    return BestTryStart >= 0;
}

bool FIrInterpreter::FindLeaveFinallyHandler(const FIrMethodDef* MethodDef, int32_t LeaveIp,
                                              int32_t LeaveTarget, int32_t& OutFinallyIp,
                                              int32_t& OutFinallyEndIp, int32_t& OutTryEndIp) const
{
    if (!MethodDef)
    {
        return false;
    }

    /* 查找 leave 指令是否跨越了 try/finally 边界
     * 条件：leave 指令在 try 块内，且 leave 目标不在该 try 块内，
     * 且该 try 块关联了 finally 处理器 */
    int32_t BestTryStart = -1;

    for (const FIrpSerializedExHandler& Handler : MethodDef->ExHandlers)
    {
        /* leave 指令在 try 块内 */
        if (LeaveIp >= Handler.TryStart && LeaveIp < Handler.TryEnd)
        {
            /* leave 目标不在 try 块内（跨越了 try 边界） */
            if (LeaveTarget < Handler.TryStart || LeaveTarget >= Handler.TryEnd)
            {
                /* 该 try 块关联了 finally 处理器 */
                if (Handler.HandlerKind == static_cast<int32_t>(EIrExHandlerKind::Finally))
                {
                    /* 选择最内层（TryStart 最大）的 finally */
                    if (BestTryStart < 0 || Handler.TryStart > BestTryStart)
                    {
                        OutFinallyIp = Handler.HandlerStart;
                        OutFinallyEndIp = Handler.HandlerEnd;
                        OutTryEndIp = Handler.TryEnd;
                        BestTryStart = Handler.TryStart;
                    }
                }
            }
        }
    }

    return BestTryStart >= 0;
}

bool FIrInterpreter::ExecuteFilter(const FIrMethodDef* MethodDef, FIrStackFrame& Frame,
                                    const uint8* IrCode, uint32_t IrCodeSize,
                                    int32_t FilterStartIp, void* ExceptionObject)
{
    /* 执行 filter 代码块，判断异常是否匹配
     * filter 代码从 FilterStartIp 开始执行，返回非零值表示匹配
     * 实现方式：设置异常对象到寄存器 0，执行 filter 代码，检查返回值 */
    if (!IrCode || FilterStartIp < 0 || static_cast<uint32_t>(FilterStartIp) >= IrCodeSize)
    {
        return false;
    }

    /* 保存当前 IP */
    uint32_t SavedIp = static_cast<uint32_t>(FilterStartIp);

    /* 将异常对象设置到寄存器 0（filter 代码可以访问异常对象） */
    Frame.SetRefReg(0, ExceptionObject);
    Frame.SetRegType(0, EIrpStackType::Obj);

    /* 创建 filter 专用的指令处理器 */
    FIrCallDispatcher FilterDispatcher;
    FilterDispatcher.SetInterpreter(this);
    FilterDispatcher.SetMetadataContext(MetadataContext);
    /* 设置内联缓存管理器，使 filter 中的虚方法调用也能使用多态内联缓存 */
    FilterDispatcher.SetInlineCacheManager(InlineCacheManagerPtr);

    FIrInstHandlers FilterHandlers;
    FilterHandlers.SetMetadataContext(MetadataContext);
    FilterHandlers.SetCallDispatcher(&FilterDispatcher);
    FilterHandlers.SetInterpreter(this);
    FilterHandlers.SetCurrentMethodDef(MethodDef);

    /* 执行 filter 代码直到返回（IrpEndFilter 或 IrpRet） */
    uint32_t FilterIp = SavedIp;
    while (FilterIp < IrCodeSize)
    {
        EIrpOpcode FilterOpcode = DecodeOpcode(IrCode, FilterIp);
        FIrpInstruction FilterInst = DecodeInstruction(IrCode, FilterIp, FilterOpcode);

        int32_t BranchTarget = -1;
        EIrInstResult FilterResult = FilterHandlers.HandleInstruction(FilterOpcode, FilterInst, Frame, BranchTarget);

        switch (FilterResult)
        {
        case EIrInstResult::Continue:
            break;
        case EIrInstResult::Branch:
            FilterIp = static_cast<uint32_t>(BranchTarget);
            continue;
        case EIrInstResult::Return:
        {
            /* filter 返回：检查寄存器 0 的值（非零=匹配，零=不匹配） */
            int64_t FilterResultValue = Frame.GetIntReg(0);
            return FilterResultValue != 0;
        }
        default:
            /* filter 执行出错，视为不匹配 */
            return false;
        }
    }

    /* filter 代码未正常返回，视为不匹配 */
    return false;
}

void FIrInterpreter::PushExceptionState()
{
    /* 将当前异常状态压入栈中保存 */
    ExceptionStack.Add(ExceptionState);
}

FIrExceptionState FIrInterpreter::PopExceptionState()
{
    /* 从栈中弹出保存的异常状态 */
    if (ExceptionStack.Num() > 0)
    {
        FIrExceptionState SavedState = ExceptionStack.Last();
        ExceptionStack.Pop(false);
        return SavedState;
    }
    /* 栈为空，返回默认状态 */
    return FIrExceptionState();
}

EIrpOpcode FIrInterpreter::DecodeOpcode(const uint8* IrCode, uint32_t& Ip)
{
    /* 操作码为 uint16，小端序读取 */
    uint16_t Code = static_cast<uint16_t>(IrCode[Ip]);
    ++Ip;
    if (Ip < static_cast<uint32_t>(-1))
    {
        Code |= static_cast<uint16_t>(IrCode[Ip]) << 8;
        ++Ip;
    }
    return static_cast<EIrpOpcode>(Code);
}

FIrpInstruction FIrInterpreter::DecodeInstruction(const uint8* IrCode, uint32_t& Ip, EIrpOpcode Opcode)
{
    FIrpInstruction Inst;
    Inst.Opcode = Opcode;
    Inst.ResultType = EIrpStackType::I4;
    Inst.OperandCount = 0;
    Inst.IntConstant = 0;
    Inst.FloatConstant = 0.0;
    FMemory::Memzero(Inst.Operands, sizeof(Inst.Operands));

    /* 根据操作码类别解码操作数 */
    const uint16_t Code = static_cast<uint16_t>(Opcode);

    switch (Opcode)
    {
    /* ===== 常量载入指令 ===== */
    case EIrpOpcode::IrpLdcI4:
    {
        /* 格式: [Opcode:2] [DstReg:4] [IntConstant:8] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.IntConstant = ReadInt64(IrCode, Ip);
        Inst.ResultType = EIrpStackType::I4;
        break;
    }
    case EIrpOpcode::IrpLdcI8:
    {
        /* 格式: [Opcode:2] [DstReg:4] [IntConstant:8] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.IntConstant = ReadInt64(IrCode, Ip);
        Inst.ResultType = EIrpStackType::I8;
        break;
    }
    case EIrpOpcode::IrpLdcR4:
    {
        /* 格式: [Opcode:2] [DstReg:4] [FloatConstant:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        float FVal = ReadFloat(IrCode, Ip);
        Inst.FloatConstant = static_cast<double>(FVal);
        Inst.ResultType = EIrpStackType::R4;
        break;
    }
    case EIrpOpcode::IrpLdcR8:
    {
        /* 格式: [Opcode:2] [DstReg:4] [FloatConstant:8] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.FloatConstant = ReadDouble(IrCode, Ip);
        Inst.ResultType = EIrpStackType::R8;
        break;
    }
    case EIrpOpcode::IrpLdNull:
    {
        /* 格式: [Opcode:2] [DstReg:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Ref;
        break;
    }
    case EIrpOpcode::IrpLdStr:
    {
        /* 格式: [Opcode:2] [DstReg:4] [StringRef:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Ref;
        break;
    }

    /* ===== 二元算术/位运算/比较指令 ===== */
    case EIrpOpcode::IrpAdd:
    case EIrpOpcode::IrpSub:
    case EIrpOpcode::IrpMul:
    case EIrpOpcode::IrpDiv:
    case EIrpOpcode::IrpDivUn:
    case EIrpOpcode::IrpRem:
    case EIrpOpcode::IrpRemUn:
    case EIrpOpcode::IrpAnd:
    case EIrpOpcode::IrpOr:
    case EIrpOpcode::IrpXor:
    case EIrpOpcode::IrpEq:
    case EIrpOpcode::IrpNe:
    case EIrpOpcode::IrpGt:
    case EIrpOpcode::IrpGtUn:
    case EIrpOpcode::IrpGe:
    case EIrpOpcode::IrpGeUn:
    case EIrpOpcode::IrpLt:
    case EIrpOpcode::IrpLtUn:
    case EIrpOpcode::IrpLe:
    case EIrpOpcode::IrpLeUn:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg1:4] [SrcReg2:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 一元运算指令 ===== */
    case EIrpOpcode::IrpNeg:
    case EIrpOpcode::IrpNot:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 移位指令 ===== */
    case EIrpOpcode::IrpShl:
    case EIrpOpcode::IrpShr:
    case EIrpOpcode::IrpShrUn:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg1:4] [SrcReg2:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 类型转换指令 ===== */
    case EIrpOpcode::IrpConvI4:
    case EIrpOpcode::IrpConvI8:
    case EIrpOpcode::IrpConvR4:
    case EIrpOpcode::IrpConvR8:
    case EIrpOpcode::IrpConvPtr:
    case EIrpOpcode::IrpConvOvfI4:
    case EIrpOpcode::IrpConvOvfI8:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 变量读写指令 ===== */
    case EIrpOpcode::IrpLdLoc:
    case EIrpOpcode::IrpLdArg:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpStLoc:
    case EIrpOpcode::IrpStArg:
    {
        /* 格式: [Opcode:2] [DstIndex:4] [SrcReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpLdStaticField:
    case EIrpOpcode::IrpStStaticField:
    {
        /* 格式: [Opcode:2] [Reg:4] [FieldIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 对象操作指令 ===== */
    case EIrpOpcode::IrpNewObj:
    {
        /* 格式: [Opcode:2] [DstReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Obj;
        break;
    }
    case EIrpOpcode::IrpLdFld:
    case EIrpOpcode::IrpLdSFld:
    case EIrpOpcode::IrpLdFlda:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ObjReg:4] [FieldIndex:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpStFld:
    case EIrpOpcode::IrpStSFld:
    {
        /* 格式: [Opcode:2] [ObjReg:4] [FieldIndex:4] [SrcReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpInitObj:
    {
        /* 格式: [Opcode:2] [DstReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 方法调用指令 ===== */
    case EIrpOpcode::IrpCall:
    case EIrpOpcode::IrpCallVirt:
    case EIrpOpcode::IrpNewObjCtor:
    {
        /* 格式: [Opcode:2] [DstReg:4] [MethodDefIndex:4] [ArgCount:4] [ArgRegs...] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpLdFtn:
    {
        /* 格式: [Opcode:2] [DstReg:4] [MethodDefIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Ptr;
        break;
    }
    case EIrpOpcode::IrpLdVirtFtn:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ObjReg:4] [SlotIndex:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Ptr;
        break;
    }
    case EIrpOpcode::IrpUeCall:
    {
        /* 格式: [Opcode:2] [DstReg:4] [UFunctionRef:4] [ArgCount:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeSpawn:
    {
        /* 格式: [Opcode:2] [DstReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Obj;
        break;
    }

    /* ===== 控制流指令 ===== */
    case EIrpOpcode::IrpBr:
    {
        /* 格式: [Opcode:2] [TargetOffset:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpBrTrue:
    case EIrpOpcode::IrpBrFalse:
    {
        /* 格式: [Opcode:2] [CondReg:4] [TargetOffset:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpSwitch:
    {
        /* 格式: [Opcode:2] [IndexReg:4] [CaseCount:4] [Targets...] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpRet:
    {
        /* 格式: [Opcode:2] [SrcReg:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpNop:
    {
        /* 格式: [Opcode:2] */
        Inst.OperandCount = 0;
        break;
    }

    /* ===== 类型操作指令 ===== */
    case EIrpOpcode::IrpIsInst:
    case EIrpOpcode::IrpCastClass:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ObjReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Obj;
        break;
    }
    case EIrpOpcode::IrpBox:
    case EIrpOpcode::IrpUnbox:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpSizeof:
    {
        /* 格式: [Opcode:2] [DstReg:4] [TypeDefIndex:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::I4;
        break;
    }

    /* ===== 数组操作指令 ===== */
    case EIrpOpcode::IrpNewArr:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ElemTypeDefIndex:4] [LengthReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Obj;
        break;
    }
    case EIrpOpcode::IrpLdElem:
    case EIrpOpcode::IrpLdElemAddr:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ArrReg:4] [IndexReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpStElem:
    {
        /* 格式: [Opcode:2] [ArrReg:4] [IndexReg:4] [SrcReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpLdLen:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ArrReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::I4;
        break;
    }

    /* ===== 间接访问指令 ===== */
    case EIrpOpcode::IrpLdInd:
    case EIrpOpcode::IrpLdObj:
    {
        /* 格式: [Opcode:2] [DstReg:4] [AddrReg:4] [Size:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpStInd:
    case EIrpOpcode::IrpStObj:
    {
        /* 格式: [Opcode:2] [AddrReg:4] [SrcReg:4] [Size:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpCopyObj:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SrcReg:4] [Size:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== 异常处理指令 ===== */
    case EIrpOpcode::IrpThrow:
    {
        /* 格式: [Opcode:2] [ExceptionReg:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpLeave:
    {
        /* 格式: [Opcode:2] [TargetOffset:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpEndFinally:
    case EIrpOpcode::IrpBeginCatch:
    case EIrpOpcode::IrpEndCatch:
    {
        /* 格式: [Opcode:2] [Reg:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpRethrow:
    {
        /* 格式: [Opcode:2] [ExceptionReg:4] */
        Inst.OperandCount = 1;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        break;
    }

    /* ===== Unreal 特有指令 ===== */
    case EIrpOpcode::IrpUeGetReflected:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ObjReg:4] [PropertyRef:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeSetReflected:
    {
        /* 格式: [Opcode:2] [ObjReg:4] [PropertyRef:4] [SrcReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeBindDelegate:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ObjReg:4] [MethodDefIndex:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeTArrayAdd:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ArrReg:4] [ValueReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeTArrayRemove:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ArrReg:4] [IndexReg:4] */
        Inst.OperandCount = 3;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.Operands[2] = ReadInt32(IrCode, Ip);
        break;
    }
    case EIrpOpcode::IrpUeTArrayNum:
    {
        /* 格式: [Opcode:2] [DstReg:4] [ArrReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::I4;
        break;
    }
    case EIrpOpcode::IrpUeSharedPtrGet:
    {
        /* 格式: [Opcode:2] [DstReg:4] [SharedPtrReg:4] */
        Inst.OperandCount = 2;
        Inst.Operands[0] = ReadInt32(IrCode, Ip);
        Inst.Operands[1] = ReadInt32(IrCode, Ip);
        Inst.ResultType = EIrpStackType::Ptr;
        break;
    }

    default:
        /* 未知操作码，不做额外读取 */
        break;
    }

    return Inst;
}

int32_t FIrInterpreter::ReadInt32(const uint8* Data, uint32_t& Offset)
{
    /* 小端序读取 4 字节整数 */
    int32_t Value = static_cast<int32_t>(Data[Offset])
                  | (static_cast<int32_t>(Data[Offset + 1]) << 8)
                  | (static_cast<int32_t>(Data[Offset + 2]) << 16)
                  | (static_cast<int32_t>(Data[Offset + 3]) << 24);
    Offset += 4;
    return Value;
}

int64_t FIrInterpreter::ReadInt64(const uint8* Data, uint32_t& Offset)
{
    /* 小端序读取 8 字节整数 */
    int64_t Value = static_cast<int64_t>(Data[Offset])
                  | (static_cast<int64_t>(Data[Offset + 1]) << 8)
                  | (static_cast<int64_t>(Data[Offset + 2]) << 16)
                  | (static_cast<int64_t>(Data[Offset + 3]) << 24)
                  | (static_cast<int64_t>(Data[Offset + 4]) << 32)
                  | (static_cast<int64_t>(Data[Offset + 5]) << 40)
                  | (static_cast<int64_t>(Data[Offset + 6]) << 48)
                  | (static_cast<int64_t>(Data[Offset + 7]) << 56);
    Offset += 8;
    return Value;
}

float FIrInterpreter::ReadFloat(const uint8* Data, uint32_t& Offset)
{
    /* 读取 4 字节浮点数 */
    int32_t IntVal = ReadInt32(Data, Offset);
    float Result;
    FMemory::Memcpy(&Result, &IntVal, sizeof(float));
    return Result;
}

double FIrInterpreter::ReadDouble(const uint8* Data, uint32_t& Offset)
{
    /* 读取 8 字节浮点数 */
    int64_t IntVal = ReadInt64(Data, Offset);
    double Result;
    FMemory::Memcpy(&Result, &IntVal, sizeof(double));
    return Result;
}

void FIrInterpreter::CheckSafepoint(FIrSafepointThreadInfo* ThreadInfo)
{
    /* Phase 6：Safepoint 检查点实现
     *  委托给 SafepointManager 执行实际的 safepoint 检查
     *  当全局状态为 RequestSafepoint 时，当前线程进入 safepoint 并阻塞
     *  直到 PatchLoader 完成 IR 代码替换并调用 LeaveSafepoint 后唤醒 */
    if (SafepointManagerPtr && ThreadInfo)
    {
        SafepointManagerPtr->CheckSafepoint(ThreadInfo);
    }
}
