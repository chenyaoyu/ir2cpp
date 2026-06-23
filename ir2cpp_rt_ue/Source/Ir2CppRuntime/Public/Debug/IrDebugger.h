#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrStackFrame;
class FIrInterpreter;
class FIrDebugInfoGenerator;

/**
 * 调试事件类型枚举，表示调试器可能发出的事件类型
 */
enum class EIrDebugEventType : uint8_t
{
    BreakpointHit  = 0,  // 断点命中
    StepComplete   = 1,  // 单步完成
    ExceptionThrown = 2, // 异常抛出
    MethodEntry    = 3,  // 方法进入
    MethodExit     = 4,  // 方法退出
};

/**
 * 断点类型枚举，区分不同类型的断点
 */
enum class EIrBreakpointType : uint8_t
{
    FileLine      = 0,  // 文件行号断点
    MethodOffset  = 1,  // 方法偏移断点
    FunctionBreak = 2,  // 函数名断点
};

/**
 * 调试器状态枚举，表示调试器当前的运行状态
 */
enum class EIrDebugState : uint8_t
{
    Running  = 0,  // 正在运行
    Paused   = 1,  // 已暂停（断点/单步）
    Stepping = 2,  // 正在单步
};

/**
 * 断点结构，描述一个调试断点的完整信息
 */
struct FIrBreakpoint
{
    int32_t BreakpointId;           // 断点ID（全局唯一）
    EIrBreakpointType Type;         // 断点类型
    FString FileName;               // 源文件名（FileLine 类型使用）
    int32_t LineNumber;             // 行号（FileLine 类型使用）
    FString MethodName;             // 方法名（MethodOffset/FunctionBreak 类型使用）
    int32_t IpOffset;               // IR指令偏移（MethodOffset 类型使用）
    bool bIsEnabled;                // 是否启用
    bool bIsConditional;            // 是否条件断点
    FString Condition;              // 条件表达式
    int32_t HitCount;               // 命中次数
    bool bHitCountBreak;            // 是否命中次数断点
    int32_t TargetHitCount;         // 目标命中次数

    /** 默认构造 */
    FIrBreakpoint()
        : BreakpointId(-1)
        , Type(EIrBreakpointType::FileLine)
        , LineNumber(0)
        , IpOffset(-1)
        , bIsEnabled(true)
        , bIsConditional(false)
        , HitCount(0)
        , bHitCountBreak(false)
        , TargetHitCount(0)
    {}
};

/**
 * 调试变量信息，描述一个局部变量或参数的名称、类型和当前值
 */
struct FIrDebugVariableInfo
{
    FString Name;                   // 变量名
    FString TypeName;               // 类型名
    FString Value;                  // 当前值的字符串表示
    int32_t RegIndex;               // 寄存器索引
    bool bIsParameter;              // 是否为参数

    /** 默认构造 */
    FIrDebugVariableInfo()
        : RegIndex(-1)
        , bIsParameter(false)
    {}
};

/**
 * 调试帧信息，描述调用栈中一帧的方法名、源文件位置和变量信息
 */
struct FIrDebugFrame
{
    FString MethodName;             // 方法名
    FString FileName;               // 源文件名
    int32_t LineNumber;             // 行号
    int32_t IpOffset;               // 当前IR指令偏移
    TArray<FIrDebugVariableInfo> LocalVariables;  // 局部变量信息
    TArray<FIrDebugVariableInfo> Arguments;       // 参数信息

    /** 默认构造 */
    FIrDebugFrame()
        : LineNumber(0)
        , IpOffset(-1)
    {}
};

/**
 * 调试事件结构，包含调试事件的类型和相关数据
 */
struct FIrDebugEvent
{
    EIrDebugEventType Type;         // 事件类型
    int32_t BreakpointId;           // 断点ID（BreakpointHit 时有效）
    FString MethodName;             // 方法名
    FString FileName;               // 源文件名
    int32_t LineNumber;             // 行号
    int32_t IpOffset;               // IR指令偏移
    FString ExceptionMessage;       // 异常消息（ExceptionThrown 时有效）

    /** 默认构造 */
    FIrDebugEvent()
        : Type(EIrDebugEventType::BreakpointHit)
        , BreakpointId(-1)
        , LineNumber(0)
        , IpOffset(-1)
    {}
};

/**
 * 单步执行模式枚举，区分不同的单步执行方式
 */
enum class EIrStepType : uint8_t
{
    StepOver  = 0,  // 单步跳过（不进入方法调用）
    StepInto  = 1,  // 单步进入（进入方法调用）
    StepOut   = 2,  // 单步跳出（执行到当前方法返回）
};

/**
 * 调试事件回调委托声明
 * @param Event 调试事件信息
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnIrDebugEvent, const FIrDebugEvent& /* Event */);

/**
 * IR 调试器核心类，提供源码级调试支持
 * 支持断点管理、单步执行、调用栈查看、变量查看和修改等功能
 * 参考 HybridCLR 的调试器设计，与 IDE 通过调试协议通信
 */
class FIrDebugger
{
public:
    /** 构造调试器 */
    FIrDebugger();
    /** 析构调试器 */
    ~FIrDebugger();

    /** 附加调试器到解释器 */
    void Attach(FIrInterpreter* InInterpreter);
    /** 分离调试器 */
    void Detach();
    /** 检查调试器是否已附加 */
    bool IsAttached() const;

    /** 添加断点，返回断点ID（-1表示失败） */
    int32_t AddBreakpoint(const FIrBreakpoint& Bp);
    /** 删除断点 */
    bool RemoveBreakpoint(int32_t BpId);
    /** 启用断点 */
    bool EnableBreakpoint(int32_t BpId);
    /** 禁用断点 */
    bool DisableBreakpoint(int32_t BpId);
    /** 设置断点条件表达式 */
    bool SetBreakpointCondition(int32_t BpId, const FString& Condition);

    /** 继续执行（从暂停状态恢复运行） */
    void Continue();
    /** 单步跳过 */
    void StepOver();
    /** 单步进入 */
    void StepInto();
    /** 单步跳出 */
    void StepOut();

    /** 获取调用栈 */
    TArray<FIrDebugFrame> GetCallStack() const;
    /** 获取指定帧的局部变量 */
    TArray<FIrDebugVariableInfo> GetLocalVariables(int32_t FrameIndex) const;
    /** 在指定帧中计算表达式 */
    FString EvaluateExpression(const FString& Expression, int32_t FrameIndex) const;
    /** 在指定帧中设置变量值 */
    bool SetVariableValue(const FString& VarName, const FString& Value, int32_t FrameIndex);

    /** 获取当前调试状态 */
    EIrDebugState GetDebugState() const;
    /** 获取所有断点列表 */
    TArray<FIrBreakpoint> GetBreakpoints() const;

    /** 调试事件回调 */
    FOnIrDebugEvent OnDebugEvent;

    /**
     * 在指令执行前检查是否命中断点（由解释器调用）
     * @param MethodDef 当前方法定义
     * @param Ip 当前指令偏移
     * @param Frame 当前栈帧
     * @return true 表示命中断点，应暂停执行
     */
    bool CheckBreakpoint(FIrMethodDef* MethodDef, int32_t Ip, FIrStackFrame* Frame);

    /**
     * 通知方法进入（由解释器在方法调用时调用）
     * @param MethodDef 进入的方法定义
     */
    void NotifyMethodEntry(FIrMethodDef* MethodDef);

    /**
     * 通知方法退出（由解释器在方法返回时调用）
     * @param MethodDef 退出的方法定义
     */
    void NotifyMethodExit(FIrMethodDef* MethodDef);

    /**
     * 通知异常抛出（由解释器在异常抛出时调用）
     * @param MethodDef 当前方法定义
     * @param Ip 当前指令偏移
     * @param ExceptionMessage 异常消息
     */
    void NotifyExceptionThrown(FIrMethodDef* MethodDef, int32_t Ip, const FString& ExceptionMessage);

    /**
     * 设置调试信息生成器
     * @param InGenerator 调试信息生成器指针
     */
    void SetDebugInfoGenerator(FIrDebugInfoGenerator* InGenerator);

    /**
     * 设置元数据上下文
     * @param InContext 元数据上下文指针
     */
    void SetMetadataContext(FIrMetadataContext* InContext);

    /**
     * 等待调试器继续执行（阻塞调用线程直到调试器发出继续命令）
     * 用于解释器在命中断点时暂停执行
     */
    void WaitForContinue();

private:
    /**
     * 根据源文件名和行号查找匹配的断点
     * @param FileName 源文件名
     * @param LineNumber 行号
     * @return 匹配的断点指针（nullptr表示未找到）
     */
    FIrBreakpoint* FindBreakpointByFileLine(const FString& FileName, int32_t LineNumber);

    /**
     * 根据方法名和IP偏移查找匹配的断点
     * @param MethodName 方法名
     * @param IpOffset IP偏移
     * @return 匹配的断点指针（nullptr表示未找到）
     */
    FIrBreakpoint* FindBreakpointByMethodOffset(const FString& MethodName, int32_t IpOffset);

    /**
     * 根据方法名查找函数断点
     * @param MethodName 方法名
     * @return 匹配的断点指针（nullptr表示未找到）
     */
    FIrBreakpoint* FindBreakpointByFunctionName(const FString& MethodName);

    /**
     * 检查条件断点是否满足条件
     * @param Bp 断点引用
     * @param Frame 当前栈帧
     * @return true 表示条件满足
     */
    bool EvaluateBreakpointCondition(const FIrBreakpoint& Bp, FIrStackFrame* Frame);

    /**
     * 检查命中次数断点是否满足条件
     * @param Bp 断点引用
     * @return true 表示命中次数满足
     */
    bool CheckHitCount(FIrBreakpoint& Bp);

    /**
     * 发出调试事件（在锁外触发回调，避免死锁）
     * @param Event 调试事件
     */
    void FireDebugEvent(const FIrDebugEvent& Event);

    /**
     * 在锁外广播调试事件（从FireDebugEvent调用，确保不持有锁）
     * @param Event 调试事件
     */
    void BroadcastDebugEventUnsafe(const FIrDebugEvent& Event);

    /**
     * 根据IR偏移查找源码行号（使用调试信息生成器）
     * @param MethodDef 方法定义
     * @param IpOffset IR偏移
     * @return 源码行号（0表示未找到）
     */
    int32_t FindSourceLineByIpOffset(FIrMethodDef* MethodDef, int32_t IpOffset) const;

    /**
     * 根据IR偏移查找源文件名（使用调试信息生成器）
     * @param MethodDef 方法定义
     * @return 源文件路径
     */
    FString FindSourceFileByMethod(FIrMethodDef* MethodDef) const;

    /** 解释器指针（非拥有） */
    FIrInterpreter* InterpreterPtr;
    /** 调试信息生成器指针（非拥有） */
    FIrDebugInfoGenerator* DebugInfoGeneratorPtr;
    /** 元数据上下文指针（非拥有） */
    FIrMetadataContext* MetadataContextPtr;
    /** 断点映射表（断点ID→断点） */
    TMap<int32_t, FIrBreakpoint> Breakpoints;
    /** 下一个断点ID */
    int32_t NextBreakpointId;
    /** 当前调试状态 */
    EIrDebugState DebugState;
    /** 当前单步执行模式 */
    EIrStepType StepType;
    /** 单步执行时的当前方法深度（StepOver/StepOut使用） */
    int32_t StepMethodDepth;
    /** 当前调用深度（用于StepOver/StepOut判断） */
    int32_t CurrentMethodDepth;
    /** 调试器锁（保护断点表和状态） */
    mutable FCriticalSection DebuggerLock;
    /** 继续执行事件（用于等待/唤醒） */
    FEvent* ContinueEvent;
    /** 是否已附加 */
    bool bIsAttached;
};
