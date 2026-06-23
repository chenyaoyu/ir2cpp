#pragma once

#include "CoreMinimal.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "Interpreter/IrExecTypes.h"
#include "Interpreter/ThreadedInterpreter.h"

class FIrStackFrame;
class FIrMethodDef;
class FIrTypeDef;
class FIrMetadataContext;
class FIrProfiler;
class FIrDebugger;
class FIrInlineCacheManager;
class FIrSafepointManager;
class FIrSafepointThreadInfo;

/**
 * IR 解释器，解释执行寄存器 IR 指令
 * 参考 HybridCLR Interpreter::Execute，采用大 switch 语句分发指令
 * 支持两种执行模式：Switch（传统 switch 分发）和 Threaded（threaded code 分发）
 */
class FIrInterpreter
{
public:
    /** 构造解释器 */
    FIrInterpreter();
    /** 析构解释器 */
    ~FIrInterpreter();

    /** 执行方法（入口） */
    EIrExecResult Execute(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue);

    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext) { MetadataContext = InContext; }
    /** 获取元数据上下文 */
    FIrMetadataContext* GetMetadataContext() const { return MetadataContext; }

    /** 设置解释执行模式 */
    void SetInterpMode(EIrInterpMode Mode) { InterpMode = Mode; }
    /** 获取当前解释执行模式 */
    EIrInterpMode GetInterpMode() const { return InterpMode; }

    /** 获取 Threaded 解释器实例 */
    FIrThreadedInterpreter* GetThreadedInterpreter() const { return ThreadedInterp; }

    /** 设置 Profiler 实例 */
    void SetProfiler(FIrProfiler* InProfiler) { ProfilerPtr = InProfiler; }
    /** 获取 Profiler 实例 */
    FIrProfiler* GetProfiler() const { return ProfilerPtr; }

    /** 设置调试器实例 */
    void SetDebugger(FIrDebugger* InDebugger) { DebuggerPtr = InDebugger; }
    /** 获取调试器实例 */
    FIrDebugger* GetDebugger() const { return DebuggerPtr; }

    /** 设置内联缓存管理器实例 */
    void SetInlineCacheManager(FIrInlineCacheManager* InManager) { InlineCacheManagerPtr = InManager; }
    /** 获取内联缓存管理器实例 */
    FIrInlineCacheManager* GetInlineCacheManager() const { return InlineCacheManagerPtr; }

    /** 设置 STW 读写锁（用于 IR 代码替换时的 Stop-The-World 机制）
     *  修复 P0-3：解释器在 Execute 方法中持有读锁，PatchLoader 在替换 IR 代码时持有写锁
     *  确保 IR 代码替换期间没有线程在执行旧代码
     * @param InStwRwLock STW 读写锁指针（由 HotUpdateManager 拥有） */
    void SetStwRwLock(FRWLock* InStwRwLock) { StwRwLock = InStwRwLock; }
    /** 获取 STW 读写锁指针 */
    FRWLock* GetStwRwLock() const { return StwRwLock; }

    /** 设置 Safepoint 管理器（Phase 6：细粒度 STW 机制）
     *  当 SafepointManager 有效时，解释器使用 Safepoint 机制替代粗粒度读写锁
     *  解释器在 Execute 入口注册线程，在循环回边/方法调用时检查 safepoint 状态
     *  PatchLoader 替换 IR 代码前调用 RequestSafepoint，等待所有线程进入 safepoint
     * @param InManager Safepoint 管理器指针（由 HotUpdateManager 拥有，可为 nullptr） */
    void SetSafepointManager(FIrSafepointManager* InManager) { SafepointManagerPtr = InManager; }
    /** 获取 Safepoint 管理器指针 */
    FIrSafepointManager* GetSafepointManager() const { return SafepointManagerPtr; }

    /**
     * Safepoint 检查点（供 ExecuteInner 在循环回边/方法调用时调用）
     * 如果全局状态为 RequestSafepoint，当前线程进入 safepoint 并阻塞
     * @param ThreadInfo 当前线程信息（由 Execute 入口注册获得）
     */
    void CheckSafepoint(FIrSafepointThreadInfo* ThreadInfo);

private:
    /** 解释执行主循环（大 switch 分发） */
    EIrExecResult ExecuteInner(FIrMethodDef* MethodDef, FIrStackFrame& Frame, const uint8* IrCode, uint32_t IrCodeSize);

    /** 分配栈帧 */
    FIrStackFrame* AllocateFrame(int32_t RegCount, int32_t ParamCount);
    /** 释放栈帧 */
    void FreeFrame(FIrStackFrame* Frame);

    /** 从字节流解码操作码 */
    static EIrpOpcode DecodeOpcode(const uint8* IrCode, uint32_t& Ip);
    /** 从字节流解码完整指令 */
    static FIrpInstruction DecodeInstruction(const uint8* IrCode, uint32_t& Ip, EIrpOpcode Opcode);
    /** 从字节流读取 int32 */
    static int32_t ReadInt32(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 int64 */
    static int64_t ReadInt64(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 float */
    static float ReadFloat(const uint8* Data, uint32_t& Offset);
    /** 从字节流读取 double */
    static double ReadDouble(const uint8* Data, uint32_t& Offset);

    /** 查找异常处理器（根据当前指令偏移和异常类型） */
    bool FindExceptionHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                               int32_t CatchTypeIndex, int32_t& OutHandlerIp,
                               int32_t& OutHandlerEndIp);

    /** 查找 finally/fault 处理器（用于栈展开时保证 finally 执行） */
    bool FindFinallyHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                             int32_t& OutHandlerIp, int32_t& OutHandlerEndIp);

    /** 检查异常类型是否匹配（支持继承检查） */
    bool IsExceptionTypeMatch(int32_t ExceptionTypeIndex, int32_t CatchTypeIndex) const;

    /** 查找最内层的匹配处理器（优先 finally，再 catch，支持 filter） */
    bool FindBestExceptionHandler(const FIrMethodDef* MethodDef, int32_t CurrentIp,
                                   int32_t ExceptionTypeIndex, int32_t& OutHandlerIp,
                                   int32_t& OutHandlerKind, int32_t& OutHandlerEndIp);

    /** 检查 IrpLeave 是否跨越了 try/finally 边界，返回需要先执行的 finally 处理器 IP */
    bool FindLeaveFinallyHandler(const FIrMethodDef* MethodDef, int32_t LeaveIp,
                                  int32_t LeaveTarget, int32_t& OutFinallyIp,
                                  int32_t& OutFinallyEndIp, int32_t& OutTryEndIp) const;

    /** 执行 filter 代码块，返回 filter 判断结果（true=匹配，false=不匹配） */
    bool ExecuteFilter(const FIrMethodDef* MethodDef, FIrStackFrame& Frame,
                        const uint8* IrCode, uint32_t IrCodeSize,
                        int32_t FilterStartIp, void* ExceptionObject);

    /** 获取当前异常状态（供 InstHandlers 使用） */
    FIrExceptionState& GetExceptionState() { return ExceptionState; }
    /** 获取当前异常状态（只读） */
    const FIrExceptionState& GetExceptionState() const { return ExceptionState; }

    /** 压入异常状态栈（进入方法调用时） */
    void PushExceptionState();
    /** 弹出异常状态栈（退出方法调用时），返回弹出的状态 */
    FIrExceptionState PopExceptionState();

    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 栈帧池（复用） */
    TArray<FIrStackFrame*> FramePool;
    /** 调用深度 */
    int32_t CallDepth;
    /** 全局异常状态（当前方法的异常状态） */
    FIrExceptionState ExceptionState;
    /** 异常状态栈（跨方法传播时保存每层方法的异常状态） */
    TArray<FIrExceptionState> ExceptionStack;
    /** 解释执行模式（Switch/Threaded/Auto） */
    EIrInterpMode InterpMode;
    /** Threaded 解释器实例 */
    FIrThreadedInterpreter* ThreadedInterp;
    /** Profiler 实例指针（非拥有） */
    FIrProfiler* ProfilerPtr;
    /** 调试器实例指针（非拥有） */
    FIrDebugger* DebuggerPtr;
    /** 内联缓存管理器实例指针（非拥有，由 HotUpdateManager 拥有） */
    FIrInlineCacheManager* InlineCacheManagerPtr;
    /** STW 读写锁指针（非拥有，由 HotUpdateManager 拥有）
     *  修复 P0-3：用于 IR 代码替换时的 Stop-The-World 机制
     *  解释器在 Execute 方法中持有读锁，PatchLoader 在替换 IR 代码时持有写锁 */
    FRWLock* StwRwLock;
    /** Safepoint 管理器指针（非拥有，由 HotUpdateManager 拥有）
     *  Phase 6：细粒度 STW 机制，替代粗粒度读写锁
     *  当此指针有效时，解释器使用 Safepoint 机制；为 nullptr 时回退到读写锁机制 */
    FIrSafepointManager* SafepointManagerPtr;
    /** 栈帧池最大容量（超过时直接 delete） */
    static constexpr int32_t MAX_FRAME_POOL_SIZE = 64;
    /** 最大调用深度 */
    static constexpr int32_t MAX_CALL_DEPTH = 256;
};
