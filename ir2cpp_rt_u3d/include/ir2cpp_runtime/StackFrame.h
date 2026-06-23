#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include "IrMethod.h"
#include "DllFormat.h"

namespace ir2cpp_runtime
{

    /**
     * 异常处理器链节点
     * 用于在栈帧中维护当前活跃的异常处理器链表
     */
    struct FIrExHandlerNode
    {
        FIrpExHandler Handler;       // 异常处理器信息
        FIrExHandlerNode* Next;      // 链表下一个节点
    };

    /**
     * IR 解释器栈帧
     * 每次方法调用创建一个栈帧，保存局部变量、参数、虚拟寄存器、
     * 程序计数器和异常状态等执行上下文
     */
    class FIrStackFrame
    {
    public:
        /**
         * 栈帧构造函数
         * @param InMethodIndex 方法定义索引
         * @param InMethodBody 方法体字节码指针
         * @param InMethodBodySize 方法体字节码大小
         */
        FIrStackFrame(int32_t InMethodIndex, const uint8_t* InMethodBody, int32_t InMethodBodySize);

        /**
         * 获取局部变量值
         * @param Index 局部变量索引
         * @return 局部变量值的引用
         */
        FIrRuntimeValue& GetLocal(int32_t Index);

        /**
         * 设置局部变量值
         * @param Index 局部变量索引
         * @param Value 要设置的值
         */
        void SetLocal(int32_t Index, const FIrRuntimeValue& Value);

        /**
         * 获取参数值
         * @param Index 参数索引
         * @return 参数值的引用
         */
        FIrRuntimeValue& GetArg(int32_t Index);

        /**
         * 设置参数值
         * @param Index 参数索引
         * @param Value 要设置的值
         */
        void SetArg(int32_t Index, const FIrRuntimeValue& Value);

        /**
         * 获取虚拟寄存器值
         * @param Index 寄存器索引
         * @return 寄存器值的引用
         */
        FIrRuntimeValue& GetReg(int32_t Index);

        /**
         * 设置虚拟寄存器值
         * @param Index 寄存器索引
         * @param Value 要设置的值
         */
        void SetReg(int32_t Index, const FIrRuntimeValue& Value);

        /**
         * 推进程序计数器
         * @param ConsumedBytes 消耗的字节数
         */
        void AdvancePC(int32_t ConsumedBytes);

        /**
         * 设置程序计数器到绝对字节偏移（用于分支跳转）
         * @param AbsoluteOffset 绝对字节偏移
         */
        void SetPC(int32_t AbsoluteOffset);

        /**
         * 初始化局部变量数组
         * @param Count 局部变量数量
         */
        void InitLocals(int32_t Count);

        /**
         * 初始化参数数组
         * @param Count 参数数量
         */
        void InitArgs(int32_t Count);

        /**
         * 初始化虚拟寄存器数组
         * @param Count 寄存器数量
         */
        void InitRegs(int32_t Count);

        /** 局部变量数组 */
        TArray<FIrRuntimeValue> Locals;

        /** 参数数组 */
        TArray<FIrRuntimeValue> Args;

        /** 虚拟寄存器数组 */
        TArray<FIrRuntimeValue> Regs;

        /** 程序计数器（方法体内的字节偏移） */
        int32_t PC;

        /** 方法定义索引 */
        int32_t MethodIndex;

        /** 方法体字节码指针 */
        const uint8_t* MethodBody;

        /** 方法体字节码大小 */
        int32_t MethodBodySize;

        /** 上一帧指针（用于调用栈回溯） */
        FIrStackFrame* PreviousFrame;

        /** 当前异常对象指针 */
        void* CurrentException;

        /** 异常处理器链表头节点 */
        FIrExHandlerNode* HandlerChain;

        /** 是否正在执行 finally 块 */
        bool bInFinally;

        /** finally 块执行完毕后的返回目标字节偏移（-1 表示无 pending leave） */
        int32_t FinallyReturnPC;

        /** 是否正在执行 fault 块（fault 块仅在异常时执行，结束后继续向上抛） */
        bool bInFault;

        /** 当前正在执行的 filter 对应的处理器索引（-1 表示无活跃 filter） */
        int32_t ActiveFilterHandlerIdx;

        /** filter 块匹配成功标志（true 表示 filter 返回 true，主循环应跳转到对应 catch 块） */
        bool bFilterMatched;

        /** 当前异常对象的运行时类型索引（缓存，避免重复计算，-1 表示未计算） */
        int32_t ExTypeIndex;

        /** 当前方法的异常处理表指针（指向全局表切片，可为nullptr，供 IrpLeave 查找 finally 使用） */
        const FIrpSerializedExHandler* ExHandlers;

        /** 当前方法的异常处理器数量（供 IrpLeave 查找 finally 使用） */
        int32_t ExHandlerCount;

        /** Leave 指令的最终跳转目标（-1 表示无 pending leave，用于多层 finally 级联时保存最终目标） */
        int32_t PendingLeaveTarget;
    };

} // namespace ir2cpp_runtime
