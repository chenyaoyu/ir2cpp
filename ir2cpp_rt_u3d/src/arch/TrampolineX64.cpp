#include "ir2cpp_runtime/IrPlatform.h"

#if defined(IR2CPP_ARCH_X64)

#include "ir2cpp_runtime/VTablePatcher.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/IrRuntimeTypes.h"
#include <cstring>

/**
 * macOS平台C符号前缀为下划线，Linux/Windows无前缀
 * 用于汇编call指令中引用C函数符号
 */
#if defined(__APPLE__)
    #define ASM_CALL(name) "call _" #name "\n"
#else
    #define ASM_CALL(name) "call " #name "\n"
#endif

/**
 * 宏参数字符串化辅助宏，用于将跳板索引嵌入汇编立即数
 */
#define X64_STRINGIFY(x) #x
#define X64_TOSTRING(x) X64_STRINGIFY(x)

namespace ir2cpp_runtime
{

    /**
     * x64寄存器上下文
     * 保存跳板触发时的参数寄存器状态，用于提取方法参数
     * 字段顺序与汇编跳板中push寄存器的顺序一致（从低地址到高地址）
     * Windows x64: RCX/RDX/R8/R9 传递前4个整数参数，XMM0-XMM3 传递前4个浮点参数
     * System V x64: RDI/RSI/RDX/RCX/R8/R9 传递前6个整数参数，XMM0-XMM7 传递前8个浮点参数
     *
     * 整数寄存器和浮点寄存器分开保存，dispatch 函数根据参数类型从对应寄存器提取
     * 浮点寄存器使用 uint64_t 数组保存原始 64 位位模式（double 或 float 提升为 double）
     */
    struct FX64RegisterContext
    {
#if defined(IR2CPP_CC_X64_WIN)
        uint64_t RCX;   // 第1个整数参数（实例方法的this指针）
        uint64_t RDX;   // 第2个整数参数
        uint64_t R8;    // 第3个整数参数
        uint64_t R9;    // 第4个整数参数
        uint64_t XMM0;  // 第1个浮点参数的原始64位位模式
        uint64_t XMM1;  // 第2个浮点参数的原始64位位模式
        uint64_t XMM2;  // 第3个浮点参数的原始64位位模式
        uint64_t XMM3;  // 第4个浮点参数的原始64位位模式
#elif defined(IR2CPP_CC_X64_SYSV)
        uint64_t RDI;   // 第1个整数参数（实例方法的this指针）
        uint64_t RSI;   // 第2个整数参数
        uint64_t RDX;   // 第3个整数参数
        uint64_t RCX;   // 第4个整数参数
        uint64_t R8;    // 第5个整数参数
        uint64_t R9;    // 第6个整数参数
        uint64_t XMM0;  // 第1个浮点参数的原始64位位模式
        uint64_t XMM1;  // 第2个浮点参数的原始64位位模式
        uint64_t XMM2;  // 第3个浮点参数的原始64位位模式
        uint64_t XMM3;  // 第4个浮点参数的原始64位位模式
        uint64_t XMM4;  // 第5个浮点参数的原始64位位模式
        uint64_t XMM5;  // 第6个浮点参数的原始64位位模式
        uint64_t XMM6;  // 第7个浮点参数的原始64位位模式
        uint64_t XMM7;  // 第8个浮点参数的原始64位位模式
#endif
        uint64_t RAX;   // 返回值寄存器（用于 struct 返回时保存返回缓冲区指针，由调用方通过 X8/RAX 传入）
    };

    /**
     * 判断栈类型是否为浮点类型
     * 浮点类型参数应从 XMM 寄存器提取，整数/指针类型从通用寄存器提取
     * @param Type 栈类型枚举值
     * @return true 表示为浮点类型
     */
    inline bool IsFloatStackType(EIrpStackType Type)
    {
        return Type == EIrpStackType::R4 || Type == EIrpStackType::R8;
    }

    /**
     * x64跳板分派函数
     * 从寄存器上下文中提取参数，调用IR解释器执行方法，返回结果
     * 此函数由汇编跳板stub调用，使用C调用约定
     *
     * 参数提取规则（按参数类型分发）：
     * - 浮点参数（R4/R8）：从 XMM0-XMM3/XMM7 寄存器按浮点参数序号提取
     * - 整数/指针/对象参数：从整数寄存器按整数参数序号提取
     * - 超过寄存器数量的参数：从栈上提取
     *
     * @param TrampolineIndex 跳板索引（0 ~ MAX_TRAMPOLINES-1）
     * @param RegCtx 寄存器上下文指针，包含参数寄存器的值
     * @param StackArgs 栈上额外参数的指针（Windows为第5个整数/浮点参数起，System V为第7个整数/第9个浮点参数起）
     * @return 返回值的原始64位表示（由汇编跳板写入RAX和XMM0）
     */
    extern "C" uint64_t X64TrampolineDispatch(int32_t TrampolineIndex, FX64RegisterContext* RegCtx, void* StackArgs)
    {
        /* 获取跳板上下文 */
        FIrVTablePatcher::FTrampolineContext* TrampCtx = FIrVTablePatcher::GetTrampolineContext(TrampolineIndex);
        if (TrampCtx == nullptr || TrampCtx->Interpreter == nullptr || TrampCtx->IrMethodIndex == INDEX_NONE)
        {
            return 0;
        }

        /* 查找方法条目以获取参数数量和参数类型 */
        FIrMethodEntry* MethodEntry = TrampCtx->Interpreter->FindMethodEntry(TrampCtx->IrMethodIndex);
        if (MethodEntry == nullptr)
        {
            return 0;
        }

        int32_t ParamCount = MethodEntry->ParamCount;
        if (ParamCount < 0)
        {
            ParamCount = 0;
        }

        /* 参数缓冲区（栈上分配，避免动态内存分配） */
        constexpr int32_t MAX_TRAMPOLINE_ARGS = 16;
        FIrRuntimeValue Args[MAX_TRAMPOLINE_ARGS];

        /* 初始化参数缓冲区 */
        for (int32_t i = 0; i < MAX_TRAMPOLINE_ARGS; ++i)
        {
            Args[i].I8 = 0;
        }

        /*
         * 确定寄存器传递的参数数量
         * Windows x64: 整数寄存器4个（RCX/RDX/R8/R9），浮点寄存器4个（XMM0-XMM3）
         * System V x64: 整数寄存器6个（RDI/RSI/RDX/RCX/R8/R9），浮点寄存器8个（XMM0-XMM7）
         */
#if defined(IR2CPP_CC_X64_WIN)
        constexpr int32_t INT_REG_ARG_COUNT = 4;
        constexpr int32_t FP_REG_ARG_COUNT = 4;
#elif defined(IR2CPP_CC_X64_SYSV)
        constexpr int32_t INT_REG_ARG_COUNT = 6;
        constexpr int32_t FP_REG_ARG_COUNT = 8;
#else
        constexpr int32_t INT_REG_ARG_COUNT = 0;
        constexpr int32_t FP_REG_ARG_COUNT = 0;
#endif

        /*
         * 提取参数：根据参数类型从整数寄存器、浮点寄存器或栈上提取
         * 整数参数和浮点参数分别计数，分别从对应的寄存器序列中提取
         * 超过寄存器数量的参数从栈上提取（栈上整数和浮点参数混排，按参数顺序布局）
         *
         * 注意：AAPCS/x64 调用约定中，整数和浮点寄存器是独立计数的，
         * 但栈上参数是按参数声明顺序混排的（不区分类型）
         */
        int32_t ArgsToExtract = (ParamCount < MAX_TRAMPOLINE_ARGS) ? ParamCount : MAX_TRAMPOLINE_ARGS;
        int32_t IntRegIdx = 0;      // 已使用的整数寄存器数量
        int32_t FpRegIdx = 0;       // 已使用的浮点寄存器数量
        int32_t StackArgIdx = 0;    // 已从栈上提取的参数数量
        uint64_t* StackArgPtr = reinterpret_cast<uint64_t*>(StackArgs);

        /* 浮点寄存器值数组，便于按索引访问 */
        const uint64_t* FpRegs = nullptr;
#if defined(IR2CPP_CC_X64_WIN)
        const uint64_t FpRegArray[4] = { RegCtx->XMM0, RegCtx->XMM1, RegCtx->XMM2, RegCtx->XMM3 };
        FpRegs = FpRegArray;
#elif defined(IR2CPP_CC_X64_SYSV)
        const uint64_t FpRegArray[8] = { RegCtx->XMM0, RegCtx->XMM1, RegCtx->XMM2, RegCtx->XMM3,
                                         RegCtx->XMM4, RegCtx->XMM5, RegCtx->XMM6, RegCtx->XMM7 };
        FpRegs = FpRegArray;
#endif

        for (int32_t i = 0; i < ArgsToExtract; ++i)
        {
            /* 获取参数类型，无类型信息时默认按整数处理 */
            EIrpStackType ParamType = EIrpStackType::I4;
            if (static_cast<int32_t>(MethodEntry->ParamTypes.size()) > i)
            {
                /* 版本 3 升级：ParamTypes 为 FIrpStackTypeInfo 数组，取 .Type 字段 */
                ParamType = MethodEntry->ParamTypes[i].Type;
            }

            uint64_t ArgValue = 0;
            bool bFromReg = false;

            if (IsFloatStackType(ParamType))
            {
                /* 浮点参数：从 XMM 寄存器提取 */
                if (FpRegIdx < FP_REG_ARG_COUNT && FpRegs != nullptr)
                {
                    ArgValue = FpRegs[FpRegIdx];
                    ++FpRegIdx;
                    bFromReg = true;
                }
            }
            else
            {
                /* 整数/指针/对象参数：从整数寄存器提取 */
                if (IntRegIdx < INT_REG_ARG_COUNT)
                {
                    switch (IntRegIdx)
                    {
#if defined(IR2CPP_CC_X64_WIN)
                    case 0: ArgValue = RegCtx->RCX; break;
                    case 1: ArgValue = RegCtx->RDX; break;
                    case 2: ArgValue = RegCtx->R8;  break;
                    case 3: ArgValue = RegCtx->R9;  break;
#elif defined(IR2CPP_CC_X64_SYSV)
                    case 0: ArgValue = RegCtx->RDI; break;
                    case 1: ArgValue = RegCtx->RSI; break;
                    case 2: ArgValue = RegCtx->RDX; break;
                    case 3: ArgValue = RegCtx->RCX; break;
                    case 4: ArgValue = RegCtx->R8;  break;
                    case 5: ArgValue = RegCtx->R9;  break;
#endif
                    default: break;
                    }
                    ++IntRegIdx;
                    bFromReg = true;
                }
            }

            if (!bFromReg)
            {
                /* 寄存器已用尽，从栈上提取（栈上参数按8字节对齐，按参数顺序布局） */
                if (StackArgPtr != nullptr)
                {
                    ArgValue = StackArgPtr[StackArgIdx];
                }
                ++StackArgIdx;
            }

            /* 将原始64位值写入参数缓冲区，联合体确保所有类型共享同一存储 */
            Args[i].I8 = static_cast<int64_t>(ArgValue);
        }

        /*
         * 调用IR解释器执行方法
         * 注意：传递截断后的 ArgsToExtract 而非原始 ParamCount，
         * 避免 ExecuteMethod 内部访问 Args[16] 及之后导致越界读取（C3 修复）
         */
        FIrRuntimeValue OutResult;
        OutResult.I8 = 0;

        try
        {
            int32_t Result = TrampCtx->Interpreter->ExecuteMethod(
                TrampCtx->IrMethodIndex, Args, ArgsToExtract, OutResult);
            (void)Result;
        }
        catch (...)
        {
            /* 异常情况下返回0，避免异常穿越汇编跳板导致未定义行为 */
            return 0;
        }

        /*
         * 返回结果的原始64位表示，由汇编跳板写入RAX和XMM0
         * 整数/指针返回值在 RAX，浮点返回值在 XMM0
         * struct 返回值通过 RAX 中保存的缓冲区指针间接返回（调用方传入 X8/RAX）
         */
        return static_cast<uint64_t>(OutResult.I8);
    }

    /* ========== 平台相关汇编跳板 ========== */

#if defined(IR2CPP_ASM_GNU)

    /*
     * GCC/Clang x64 汇编跳板实现
     *
     * 跳板流程：
     * 1. 保存参数寄存器到栈上，构建FX64RegisterContext
     * 2. 设置X64TrampolineDispatch的参数（索引、寄存器上下文指针、栈参数指针）
     * 3. 对齐栈到16字节并调用X64TrampolineDispatch
     * 4. 将返回值同时写入RAX和XMM0（支持整数和浮点返回值）
     * 5. 恢复栈并返回
     *
     * 注意：裸函数中只能使用基本汇编（basic asm），不能使用扩展汇编
     */

#if defined(IR2CPP_CC_X64_SYSV)

    /**
     * 定义System V x64裸函数跳板
     * System V调用约定：RDI/RSI/RDX/RCX/R8/R9传递前6个整数参数，XMM0-XMM7传递前8个浮点参数
     *
     * 栈布局（保存所有寄存器后）：
     *   [RSP+0]   = RDI（第1个整数参数）
     *   [RSP+8]   = RSI（第2个整数参数）
     *   [RSP+16]  = RDX（第3个整数参数）
     *   [RSP+24]  = RCX（第4个整数参数）
     *   [RSP+32]  = R8（第5个整数参数）
     *   [RSP+40]  = R9（第6个整数参数）
     *   [RSP+48]  = XMM0（第1个浮点参数，64位位模式）
     *   [RSP+56]  = XMM1（第2个浮点参数）
     *   [RSP+64]  = XMM2（第3个浮点参数）
     *   [RSP+72]  = XMM3（第4个浮点参数）
     *   [RSP+80]  = XMM4（第5个浮点参数）
     *   [RSP+88]  = XMM5（第6个浮点参数）
     *   [RSP+96]  = XMM6（第7个浮点参数）
     *   [RSP+104] = XMM7（第8个浮点参数）
     *   [RSP+112] = RAX（保存返回值寄存器初始值，用于 struct 返回缓冲区指针）
     *   [RSP+120] = 返回地址
     *   [RSP+128] = 第7个整数/第9个浮点参数起（栈参数）
     *
     * 栈对齐说明：
     * - 跳板入口 SP=16n-8（call 压入返回地址后）
     * - push 15 个寄存器（6 整数 + 8 浮点 + 1 RAX）= 120 字节
     * - SP = 16n-8-120 = 16n-128 = 16(n-8)，已 16 字节对齐
     * - 无需额外对齐填充，直接调用 X64TrampolineDispatch
     *
     * 注意：使用 R10（调用者保存寄存器）作为中转保存 XMM 寄存器，
     * 避免覆盖 RAX 的原始值（RAX 用于 struct 返回缓冲区指针）
     */
    #define DEFINE_X64_TRAMPOLINE(INDEX) \
        extern "C" __attribute__((naked)) void X64Trampoline##INDEX() \
        { \
            __asm__ ( \
                /* 保存整数参数寄存器（逆序push，使结构体字段顺序正确） */ \
                "pushq %r9\n" \
                "pushq %r8\n" \
                "pushq %rcx\n" \
                "pushq %rdx\n" \
                "pushq %rsi\n" \
                "pushq %rdi\n" \
                /* 保存浮点参数寄存器（通过 R10 中转，避免覆盖 RAX） */ \
                "movq %xmm7, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm6, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm5, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm4, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm3, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm2, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm1, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm0, %r10\n" \
                "pushq %r10\n" \
                /* 保存 RAX（此时 RAX 仍为原始值，用于 struct 返回缓冲区指针） */ \
                "pushq %rax\n" \
                /* RSP现在指向FX64RegisterContext（RDI在最低地址），已16字节对齐 */ \
                /* 设置X64TrampolineDispatch参数（System V调用约定：RDI/RSI/RDX） */ \
                "movl $" X64_TOSTRING(INDEX) ", %edi\n" \
                "movq %rsp, %rsi\n" \
                "leaq 128(%rsp), %rdx\n" \
                /* 直接调用分派函数（SP已16字节对齐，无需额外对齐） */ \
                ASM_CALL(X64TrampolineDispatch) \
                /* 恢复栈（移除保存的15个寄存器，共120字节） */ \
                "addq $120, %rsp\n" \
                /* 将返回值同时写入XMM0（支持浮点返回值） */ \
                "movq %rax, %xmm0\n" \
                "ret\n" \
            ); \
        }

#elif defined(IR2CPP_CC_X64_WIN)

    /**
     * 定义Windows x64裸函数跳板
     * Windows x64调用约定：RCX/RDX/R8/R9传递前4个整数参数，XMM0-XMM3传递前4个浮点参数
     * 需32字节影子空间，栈上参数从第5个起（不区分整数/浮点）
     *
     * 栈布局（保存所有寄存器后）：
     *   [RSP+0]   = RCX（第1个整数参数）
     *   [RSP+8]   = RDX（第2个整数参数）
     *   [RSP+16]  = R8（第3个整数参数）
     *   [RSP+24]  = R9（第4个整数参数）
     *   [RSP+32]  = XMM0（第1个浮点参数，64位位模式）
     *   [RSP+40]  = XMM1（第2个浮点参数）
     *   [RSP+48]  = XMM2（第3个浮点参数）
     *   [RSP+56]  = XMM3（第4个浮点参数）
     *   [RSP+64]  = RAX（保存返回值寄存器初始值，用于 struct 返回缓冲区指针）
     *   [RSP+72]  = 返回地址
     *   [RSP+80]  = 影子空间（32字节）
     *   [RSP+112] = 第5个参数起（栈参数）
     *
     * 栈对齐说明：
     * - 跳板入口 SP=16n-8（call 压入返回地址后）
     * - push 9 个寄存器（4 整数 + 4 浮点 + 1 RAX）= 72 字节
     * - SP = 16n-8-72 = 16n-80 = 16(n-5)，已 16 字节对齐
     * - 分配 32 字节影子空间后 SP = 16(n-5)-32 = 16(n-7)，仍 16 字节对齐
     *
     * 注意：使用 R10（调用者保存寄存器）作为中转保存 XMM 寄存器，
     * 避免覆盖 RAX 的原始值（RAX 用于 struct 返回缓冲区指针）
     */
    #define DEFINE_X64_TRAMPOLINE(INDEX) \
        extern "C" __attribute__((naked)) void X64Trampoline##INDEX() \
        { \
            __asm__ ( \
                /* 保存整数参数寄存器（逆序push） */ \
                "pushq %r9\n" \
                "pushq %r8\n" \
                "pushq %rdx\n" \
                "pushq %rcx\n" \
                /* 保存浮点参数寄存器（通过 R10 中转，避免覆盖 RAX） */ \
                "movq %xmm3, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm2, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm1, %r10\n" \
                "pushq %r10\n" \
                "movq %xmm0, %r10\n" \
                "pushq %r10\n" \
                /* 保存 RAX（此时 RAX 仍为原始值，用于 struct 返回缓冲区指针） */ \
                "pushq %rax\n" \
                /* RSP现在指向FX64RegisterContext（RCX在最低地址），已16字节对齐 */ \
                /* 设置X64TrampolineDispatch参数（Windows x64调用约定：RCX/RDX/R8） */ \
                "movl $" X64_TOSTRING(INDEX) ", %ecx\n" \
                "movq %rsp, %rdx\n" \
                "leaq 112(%rsp), %r8\n" \
                /* 分配32字节影子空间（SP保持16字节对齐） */ \
                "subq $32, %rsp\n" \
                /* 调用分派函数 */ \
                ASM_CALL(X64TrampolineDispatch) \
                /* 恢复栈（移除影子空间和保存的9个寄存器） */ \
                "addq $32, %rsp\n" \
                "addq $72, %rsp\n" \
                /* 将返回值同时写入XMM0（支持浮点返回值） */ \
                "movq %rax, %xmm0\n" \
                "ret\n" \
            ); \
        }

#endif // IR2CPP_CC_X64_*

    /*
     * 生成256个x64跳板入口函数（索引0~255）
     * 每个入口对应一个跳板槽位，由VTablePatcher按索引分配使用
     * 使用宏自动生成，避免手动编写256个函数定义
     */
    DEFINE_X64_TRAMPOLINE(0)
    DEFINE_X64_TRAMPOLINE(1)
    DEFINE_X64_TRAMPOLINE(2)
    DEFINE_X64_TRAMPOLINE(3)
    DEFINE_X64_TRAMPOLINE(4)
    DEFINE_X64_TRAMPOLINE(5)
    DEFINE_X64_TRAMPOLINE(6)
    DEFINE_X64_TRAMPOLINE(7)
    DEFINE_X64_TRAMPOLINE(8)
    DEFINE_X64_TRAMPOLINE(9)
    DEFINE_X64_TRAMPOLINE(10)
    DEFINE_X64_TRAMPOLINE(11)
    DEFINE_X64_TRAMPOLINE(12)
    DEFINE_X64_TRAMPOLINE(13)
    DEFINE_X64_TRAMPOLINE(14)
    DEFINE_X64_TRAMPOLINE(15)
    DEFINE_X64_TRAMPOLINE(16)
    DEFINE_X64_TRAMPOLINE(17)
    DEFINE_X64_TRAMPOLINE(18)
    DEFINE_X64_TRAMPOLINE(19)
    DEFINE_X64_TRAMPOLINE(20)
    DEFINE_X64_TRAMPOLINE(21)
    DEFINE_X64_TRAMPOLINE(22)
    DEFINE_X64_TRAMPOLINE(23)
    DEFINE_X64_TRAMPOLINE(24)
    DEFINE_X64_TRAMPOLINE(25)
    DEFINE_X64_TRAMPOLINE(26)
    DEFINE_X64_TRAMPOLINE(27)
    DEFINE_X64_TRAMPOLINE(28)
    DEFINE_X64_TRAMPOLINE(29)
    DEFINE_X64_TRAMPOLINE(30)
    DEFINE_X64_TRAMPOLINE(31)
    DEFINE_X64_TRAMPOLINE(32)
    DEFINE_X64_TRAMPOLINE(33)
    DEFINE_X64_TRAMPOLINE(34)
    DEFINE_X64_TRAMPOLINE(35)
    DEFINE_X64_TRAMPOLINE(36)
    DEFINE_X64_TRAMPOLINE(37)
    DEFINE_X64_TRAMPOLINE(38)
    DEFINE_X64_TRAMPOLINE(39)
    DEFINE_X64_TRAMPOLINE(40)
    DEFINE_X64_TRAMPOLINE(41)
    DEFINE_X64_TRAMPOLINE(42)
    DEFINE_X64_TRAMPOLINE(43)
    DEFINE_X64_TRAMPOLINE(44)
    DEFINE_X64_TRAMPOLINE(45)
    DEFINE_X64_TRAMPOLINE(46)
    DEFINE_X64_TRAMPOLINE(47)
    DEFINE_X64_TRAMPOLINE(48)
    DEFINE_X64_TRAMPOLINE(49)
    DEFINE_X64_TRAMPOLINE(50)
    DEFINE_X64_TRAMPOLINE(51)
    DEFINE_X64_TRAMPOLINE(52)
    DEFINE_X64_TRAMPOLINE(53)
    DEFINE_X64_TRAMPOLINE(54)
    DEFINE_X64_TRAMPOLINE(55)
    DEFINE_X64_TRAMPOLINE(56)
    DEFINE_X64_TRAMPOLINE(57)
    DEFINE_X64_TRAMPOLINE(58)
    DEFINE_X64_TRAMPOLINE(59)
    DEFINE_X64_TRAMPOLINE(60)
    DEFINE_X64_TRAMPOLINE(61)
    DEFINE_X64_TRAMPOLINE(62)
    DEFINE_X64_TRAMPOLINE(63)
    DEFINE_X64_TRAMPOLINE(64)
    DEFINE_X64_TRAMPOLINE(65)
    DEFINE_X64_TRAMPOLINE(66)
    DEFINE_X64_TRAMPOLINE(67)
    DEFINE_X64_TRAMPOLINE(68)
    DEFINE_X64_TRAMPOLINE(69)
    DEFINE_X64_TRAMPOLINE(70)
    DEFINE_X64_TRAMPOLINE(71)
    DEFINE_X64_TRAMPOLINE(72)
    DEFINE_X64_TRAMPOLINE(73)
    DEFINE_X64_TRAMPOLINE(74)
    DEFINE_X64_TRAMPOLINE(75)
    DEFINE_X64_TRAMPOLINE(76)
    DEFINE_X64_TRAMPOLINE(77)
    DEFINE_X64_TRAMPOLINE(78)
    DEFINE_X64_TRAMPOLINE(79)
    DEFINE_X64_TRAMPOLINE(80)
    DEFINE_X64_TRAMPOLINE(81)
    DEFINE_X64_TRAMPOLINE(82)
    DEFINE_X64_TRAMPOLINE(83)
    DEFINE_X64_TRAMPOLINE(84)
    DEFINE_X64_TRAMPOLINE(85)
    DEFINE_X64_TRAMPOLINE(86)
    DEFINE_X64_TRAMPOLINE(87)
    DEFINE_X64_TRAMPOLINE(88)
    DEFINE_X64_TRAMPOLINE(89)
    DEFINE_X64_TRAMPOLINE(90)
    DEFINE_X64_TRAMPOLINE(91)
    DEFINE_X64_TRAMPOLINE(92)
    DEFINE_X64_TRAMPOLINE(93)
    DEFINE_X64_TRAMPOLINE(94)
    DEFINE_X64_TRAMPOLINE(95)
    DEFINE_X64_TRAMPOLINE(96)
    DEFINE_X64_TRAMPOLINE(97)
    DEFINE_X64_TRAMPOLINE(98)
    DEFINE_X64_TRAMPOLINE(99)
    DEFINE_X64_TRAMPOLINE(100)
    DEFINE_X64_TRAMPOLINE(101)
    DEFINE_X64_TRAMPOLINE(102)
    DEFINE_X64_TRAMPOLINE(103)
    DEFINE_X64_TRAMPOLINE(104)
    DEFINE_X64_TRAMPOLINE(105)
    DEFINE_X64_TRAMPOLINE(106)
    DEFINE_X64_TRAMPOLINE(107)
    DEFINE_X64_TRAMPOLINE(108)
    DEFINE_X64_TRAMPOLINE(109)
    DEFINE_X64_TRAMPOLINE(110)
    DEFINE_X64_TRAMPOLINE(111)
    DEFINE_X64_TRAMPOLINE(112)
    DEFINE_X64_TRAMPOLINE(113)
    DEFINE_X64_TRAMPOLINE(114)
    DEFINE_X64_TRAMPOLINE(115)
    DEFINE_X64_TRAMPOLINE(116)
    DEFINE_X64_TRAMPOLINE(117)
    DEFINE_X64_TRAMPOLINE(118)
    DEFINE_X64_TRAMPOLINE(119)
    DEFINE_X64_TRAMPOLINE(120)
    DEFINE_X64_TRAMPOLINE(121)
    DEFINE_X64_TRAMPOLINE(122)
    DEFINE_X64_TRAMPOLINE(123)
    DEFINE_X64_TRAMPOLINE(124)
    DEFINE_X64_TRAMPOLINE(125)
    DEFINE_X64_TRAMPOLINE(126)
    DEFINE_X64_TRAMPOLINE(127)
    DEFINE_X64_TRAMPOLINE(128)
    DEFINE_X64_TRAMPOLINE(129)
    DEFINE_X64_TRAMPOLINE(130)
    DEFINE_X64_TRAMPOLINE(131)
    DEFINE_X64_TRAMPOLINE(132)
    DEFINE_X64_TRAMPOLINE(133)
    DEFINE_X64_TRAMPOLINE(134)
    DEFINE_X64_TRAMPOLINE(135)
    DEFINE_X64_TRAMPOLINE(136)
    DEFINE_X64_TRAMPOLINE(137)
    DEFINE_X64_TRAMPOLINE(138)
    DEFINE_X64_TRAMPOLINE(139)
    DEFINE_X64_TRAMPOLINE(140)
    DEFINE_X64_TRAMPOLINE(141)
    DEFINE_X64_TRAMPOLINE(142)
    DEFINE_X64_TRAMPOLINE(143)
    DEFINE_X64_TRAMPOLINE(144)
    DEFINE_X64_TRAMPOLINE(145)
    DEFINE_X64_TRAMPOLINE(146)
    DEFINE_X64_TRAMPOLINE(147)
    DEFINE_X64_TRAMPOLINE(148)
    DEFINE_X64_TRAMPOLINE(149)
    DEFINE_X64_TRAMPOLINE(150)
    DEFINE_X64_TRAMPOLINE(151)
    DEFINE_X64_TRAMPOLINE(152)
    DEFINE_X64_TRAMPOLINE(153)
    DEFINE_X64_TRAMPOLINE(154)
    DEFINE_X64_TRAMPOLINE(155)
    DEFINE_X64_TRAMPOLINE(156)
    DEFINE_X64_TRAMPOLINE(157)
    DEFINE_X64_TRAMPOLINE(158)
    DEFINE_X64_TRAMPOLINE(159)
    DEFINE_X64_TRAMPOLINE(160)
    DEFINE_X64_TRAMPOLINE(161)
    DEFINE_X64_TRAMPOLINE(162)
    DEFINE_X64_TRAMPOLINE(163)
    DEFINE_X64_TRAMPOLINE(164)
    DEFINE_X64_TRAMPOLINE(165)
    DEFINE_X64_TRAMPOLINE(166)
    DEFINE_X64_TRAMPOLINE(167)
    DEFINE_X64_TRAMPOLINE(168)
    DEFINE_X64_TRAMPOLINE(169)
    DEFINE_X64_TRAMPOLINE(170)
    DEFINE_X64_TRAMPOLINE(171)
    DEFINE_X64_TRAMPOLINE(172)
    DEFINE_X64_TRAMPOLINE(173)
    DEFINE_X64_TRAMPOLINE(174)
    DEFINE_X64_TRAMPOLINE(175)
    DEFINE_X64_TRAMPOLINE(176)
    DEFINE_X64_TRAMPOLINE(177)
    DEFINE_X64_TRAMPOLINE(178)
    DEFINE_X64_TRAMPOLINE(179)
    DEFINE_X64_TRAMPOLINE(180)
    DEFINE_X64_TRAMPOLINE(181)
    DEFINE_X64_TRAMPOLINE(182)
    DEFINE_X64_TRAMPOLINE(183)
    DEFINE_X64_TRAMPOLINE(184)
    DEFINE_X64_TRAMPOLINE(185)
    DEFINE_X64_TRAMPOLINE(186)
    DEFINE_X64_TRAMPOLINE(187)
    DEFINE_X64_TRAMPOLINE(188)
    DEFINE_X64_TRAMPOLINE(189)
    DEFINE_X64_TRAMPOLINE(190)
    DEFINE_X64_TRAMPOLINE(191)
    DEFINE_X64_TRAMPOLINE(192)
    DEFINE_X64_TRAMPOLINE(193)
    DEFINE_X64_TRAMPOLINE(194)
    DEFINE_X64_TRAMPOLINE(195)
    DEFINE_X64_TRAMPOLINE(196)
    DEFINE_X64_TRAMPOLINE(197)
    DEFINE_X64_TRAMPOLINE(198)
    DEFINE_X64_TRAMPOLINE(199)
    DEFINE_X64_TRAMPOLINE(200)
    DEFINE_X64_TRAMPOLINE(201)
    DEFINE_X64_TRAMPOLINE(202)
    DEFINE_X64_TRAMPOLINE(203)
    DEFINE_X64_TRAMPOLINE(204)
    DEFINE_X64_TRAMPOLINE(205)
    DEFINE_X64_TRAMPOLINE(206)
    DEFINE_X64_TRAMPOLINE(207)
    DEFINE_X64_TRAMPOLINE(208)
    DEFINE_X64_TRAMPOLINE(209)
    DEFINE_X64_TRAMPOLINE(210)
    DEFINE_X64_TRAMPOLINE(211)
    DEFINE_X64_TRAMPOLINE(212)
    DEFINE_X64_TRAMPOLINE(213)
    DEFINE_X64_TRAMPOLINE(214)
    DEFINE_X64_TRAMPOLINE(215)
    DEFINE_X64_TRAMPOLINE(216)
    DEFINE_X64_TRAMPOLINE(217)
    DEFINE_X64_TRAMPOLINE(218)
    DEFINE_X64_TRAMPOLINE(219)
    DEFINE_X64_TRAMPOLINE(220)
    DEFINE_X64_TRAMPOLINE(221)
    DEFINE_X64_TRAMPOLINE(222)
    DEFINE_X64_TRAMPOLINE(223)
    DEFINE_X64_TRAMPOLINE(224)
    DEFINE_X64_TRAMPOLINE(225)
    DEFINE_X64_TRAMPOLINE(226)
    DEFINE_X64_TRAMPOLINE(227)
    DEFINE_X64_TRAMPOLINE(228)
    DEFINE_X64_TRAMPOLINE(229)
    DEFINE_X64_TRAMPOLINE(230)
    DEFINE_X64_TRAMPOLINE(231)
    DEFINE_X64_TRAMPOLINE(232)
    DEFINE_X64_TRAMPOLINE(233)
    DEFINE_X64_TRAMPOLINE(234)
    DEFINE_X64_TRAMPOLINE(235)
    DEFINE_X64_TRAMPOLINE(236)
    DEFINE_X64_TRAMPOLINE(237)
    DEFINE_X64_TRAMPOLINE(238)
    DEFINE_X64_TRAMPOLINE(239)
    DEFINE_X64_TRAMPOLINE(240)
    DEFINE_X64_TRAMPOLINE(241)
    DEFINE_X64_TRAMPOLINE(242)
    DEFINE_X64_TRAMPOLINE(243)
    DEFINE_X64_TRAMPOLINE(244)
    DEFINE_X64_TRAMPOLINE(245)
    DEFINE_X64_TRAMPOLINE(246)
    DEFINE_X64_TRAMPOLINE(247)
    DEFINE_X64_TRAMPOLINE(248)
    DEFINE_X64_TRAMPOLINE(249)
    DEFINE_X64_TRAMPOLINE(250)
    DEFINE_X64_TRAMPOLINE(251)
    DEFINE_X64_TRAMPOLINE(252)
    DEFINE_X64_TRAMPOLINE(253)
    DEFINE_X64_TRAMPOLINE(254)
    DEFINE_X64_TRAMPOLINE(255)

    #undef DEFINE_X64_TRAMPOLINE

#else
    /*
     * MSVC x64 不支持内联汇编和裸函数（__declspec(naked)在x64上不可用）
     * 因此无法在此文件中实现汇编跳板
     *
     * 替代方案：
     * 1. 使用外部.asm文件（需在CMake中配置MASM支持）
     * 2. 回退到C++模板跳板机制（FIrVTablePatcher::CTrampolineTable_ + DispatchTrampoline）
     *
     * 当前采用方案2，GetX64Trampoline返回nullptr，调用方应回退到C++模板跳板机制
     */
#endif // IR2CPP_ASM_GNU

    /**
     * 获取指定索引的x64跳板函数指针
     * @param Index 跳板索引（0 ~ MAX_TRAMPOLINES-1）
     * @return 跳板函数指针，索引无效或平台不支持返回nullptr
     */
    FIrTrampolineFunc GetX64Trampoline(int32_t Index)
    {
        if (Index < 0 || Index >= FIrVTablePatcher::MAX_TRAMPOLINES)
        {
            return nullptr;
        }

#if defined(IR2CPP_ASM_GNU) && defined(IR2CPP_ARCH_X64)
        /* GCC/Clang x64: 使用汇编裸函数跳板 */
        static FIrTrampolineFunc TrampolineTable[FIrVTablePatcher::MAX_TRAMPOLINES] =
        {
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline0),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline1),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline2),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline3),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline4),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline5),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline6),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline7),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline8),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline9),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline10),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline11),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline12),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline13),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline14),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline15),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline16),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline17),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline18),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline19),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline20),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline21),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline22),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline23),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline24),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline25),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline26),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline27),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline28),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline29),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline30),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline31),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline32),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline33),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline34),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline35),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline36),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline37),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline38),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline39),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline40),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline41),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline42),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline43),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline44),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline45),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline46),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline47),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline48),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline49),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline50),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline51),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline52),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline53),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline54),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline55),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline56),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline57),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline58),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline59),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline60),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline61),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline62),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline63),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline64),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline65),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline66),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline67),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline68),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline69),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline70),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline71),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline72),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline73),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline74),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline75),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline76),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline77),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline78),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline79),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline80),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline81),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline82),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline83),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline84),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline85),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline86),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline87),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline88),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline89),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline90),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline91),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline92),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline93),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline94),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline95),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline96),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline97),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline98),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline99),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline100),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline101),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline102),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline103),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline104),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline105),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline106),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline107),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline108),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline109),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline110),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline111),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline112),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline113),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline114),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline115),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline116),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline117),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline118),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline119),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline120),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline121),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline122),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline123),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline124),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline125),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline126),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline127),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline128),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline129),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline130),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline131),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline132),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline133),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline134),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline135),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline136),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline137),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline138),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline139),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline140),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline141),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline142),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline143),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline144),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline145),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline146),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline147),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline148),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline149),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline150),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline151),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline152),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline153),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline154),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline155),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline156),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline157),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline158),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline159),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline160),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline161),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline162),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline163),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline164),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline165),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline166),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline167),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline168),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline169),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline170),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline171),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline172),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline173),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline174),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline175),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline176),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline177),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline178),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline179),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline180),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline181),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline182),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline183),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline184),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline185),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline186),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline187),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline188),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline189),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline190),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline191),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline192),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline193),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline194),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline195),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline196),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline197),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline198),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline199),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline200),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline201),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline202),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline203),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline204),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline205),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline206),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline207),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline208),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline209),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline210),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline211),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline212),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline213),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline214),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline215),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline216),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline217),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline218),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline219),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline220),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline221),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline222),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline223),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline224),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline225),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline226),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline227),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline228),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline229),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline230),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline231),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline232),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline233),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline234),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline235),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline236),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline237),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline238),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline239),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline240),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline241),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline242),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline243),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline244),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline245),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline246),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline247),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline248),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline249),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline250),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline251),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline252),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline253),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline254),
            reinterpret_cast<FIrTrampolineFunc>(&X64Trampoline255)
        };
        return TrampolineTable[Index];
#else
        /*
         * MSVC x64不支持内联汇编和裸函数，无法实现汇编跳板
         * 返回nullptr，调用方应回退到C++模板跳板机制
         * （即使用FIrVTablePatcher::CTrampolineTable_和DispatchTrampoline）
         */
        return nullptr;
#endif
    }

} // namespace ir2cpp_runtime

#endif // IR2CPP_ARCH_X64
