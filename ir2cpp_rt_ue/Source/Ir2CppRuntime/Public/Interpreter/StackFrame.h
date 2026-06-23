#pragma once

#include "CoreMinimal.h"
#include "IrStackType.h"

/**
 * 执行栈帧，管理虚拟寄存器和调用信息（参考 libil2cpp 的评估栈设计）
 */
class FIrStackFrame
{
public:
    /** 构造栈帧 */
    FIrStackFrame(int32_t InRegCount, int32_t InParamCount);
    /** 析构栈帧 */
    ~FIrStackFrame();

    // 禁止拷贝
    FIrStackFrame(const FIrStackFrame&) = delete;
    FIrStackFrame& operator=(const FIrStackFrame&) = delete;

    /** 读取整数寄存器值 */
    int64_t GetIntReg(int32_t Index) const;
    /** 写入整数寄存器值 */
    void SetIntReg(int32_t Index, int64_t Value);
    /** 读取浮点寄存器值 */
    double GetFloatReg(int32_t Index) const;
    /** 写入浮点寄存器值 */
    void SetFloatReg(int32_t Index, double Value);
    /** 读取引用寄存器值 */
    void* GetRefReg(int32_t Index) const;
    /** 写入引用寄存器值 */
    void SetRefReg(int32_t Index, void* Value);
    /** 读取寄存器栈类型 */
    EIrpStackType GetRegType(int32_t Index) const;
    /** 设置寄存器栈类型 */
    void SetRegType(int32_t Index, EIrpStackType Type);

    /** 获取参数数量 */
    int32_t GetParamCount() const { return ParamCount; }
    /** 获取寄存器数量 */
    int32_t GetRegCount() const { return RegCount; }

    /** 栈帧持有的字符串（栈帧销毁时自动释放） */
    TArray<FString> OwnedStrings;
    /** 栈帧持有的独立堆分配字符串指针（修复 P0-3：避免 TArray 扩容导致悬空指针）
     *  每个 FString* 通过 new 独立分配，栈帧销毁时通过 delete 释放 */
    TArray<FString*> OwnedStringPtrs;
    /** 栈帧持有的动态分配内存块（栈帧销毁时自动释放） */
    TArray<void*> OwnedMemoryBlocks;

    /** 当前待处理异常对象（用于异常处理器间传递） */
    void* PendingException = nullptr;
    /** 当前异常类型索引（-1 表示未知） */
    int32_t PendingExceptionTypeIndex = -1;
    /** 是否正在执行 finally 块（用于 EndFinally 判断返回目标） */
    bool bInFinallyBlock = false;
    /** finally 执行完毕后的目标 IP（leave 场景使用） */
    int32_t LeaveTargetIp = -1;
    /** 是否因异常而进入 finally（true=异常触发，false=正常 leave 触发） */
    bool bFinallyFromException = false;
    /** 保存的异常状态快照（进入 catch 前保存，用于 rethrow） */
    void* SavedExceptionObject = nullptr;
    /** 保存的异常类型索引（用于 rethrow） */
    int32_t SavedExceptionTypeIndex = -1;
    /** 保存的异常抛出 IP（用于 rethrow 保留原始调用栈） */
    int32_t SavedThrowIp = -1;

private:
    /** 虚拟寄存器 - 整数值 */
    int64_t* IntRegs;
    /** 虚拟寄存器 - 浮点值 */
    double* FloatRegs;
    /** 虚拟寄存器 - 引用值 */
    void** RefRegs;
    /** 寄存器栈类型数组 */
    EIrpStackType* RegTypes;
    /** 寄存器数量 */
    int32_t RegCount;
    /** 参数数量 */
    int32_t ParamCount;
};
