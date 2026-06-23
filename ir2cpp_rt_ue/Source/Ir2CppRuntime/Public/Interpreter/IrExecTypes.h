#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"

/**
 * IR 解释器执行结果
 */
enum class EIrExecResult : uint8_t
{
    Success = 0,        // 正常返回
    Exception = 1,      // 抛出异常
    NotImplemented = 2, // 未实现指令
    StackOverflow = 3,  // 栈溢出
    InvalidOpcode = 4,  // 无效操作码
};

/**
 * 异常状态，跟踪当前执行中的异常信息
 * 用于跨方法异常传播和 finally 块保证执行
 */
struct FIrExceptionState
{
    /** 当前待处理异常对象 */
    void* ExceptionObject = nullptr;
    /** 异常类型索引（-1 表示未知） */
    int32_t ExceptionTypeIndex = -1;
    /** 抛出异常时的指令偏移 */
    int32_t ThrowIp = -1;
    /** 是否正在栈展开模式 */
    bool bIsUnwinding = false;
    /** 是否正在执行 finally 块 */
    bool bInFinally = false;
    /** finally 执行完毕后的目标 IP（用于 leave 场景） */
    int32_t FinallyTargetIp = -1;
    /** 是否因异常而进入 finally（true=异常触发，false=正常 leave 触发） */
    bool bFinallyFromException = false;
    /** 是否正在执行 fault 块 */
    bool bInFault = false;
    /** 异常调用栈追踪（跨方法传播时记录方法名和 IP） */
    TArray<FString> CallStack;

    /** 重置异常状态 */
    void Reset()
    {
        ExceptionObject = nullptr;
        ExceptionTypeIndex = -1;
        ThrowIp = -1;
        bIsUnwinding = false;
        bInFinally = false;
        FinallyTargetIp = -1;
        bFinallyFromException = false;
        bInFault = false;
        CallStack.Empty();
    }
};
