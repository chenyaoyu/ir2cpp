#include "ir2cpp_runtime/IrPlatform.h"

#if defined(IR2CPP_ARCH_ARM64)

#include "ir2cpp_runtime/VTablePatcher.h"
#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/IrRuntimeTypes.h"
#include <cstring>
#include <iostream>

/**
 * macOS/iOS平台C符号前缀为下划线，Linux/Android无前缀
 * 用于汇编bl指令中引用C函数符号
 */
#if defined(__APPLE__)
    #define ASM_BL(name) "bl _" #name "\n"
#else
    #define ASM_BL(name) "bl " #name "\n"
#endif

/**
 * 宏参数字符串化辅助宏，用于将跳板索引嵌入汇编立即数
 */
#define ARM64_STRINGIFY(x) #x
#define ARM64_TOSTRING(x) ARM64_STRINGIFY(x)

namespace ir2cpp_runtime
{

    /**
     * ARM64寄存器上下文结构
     * 保存跳板触发时的寄存器状态，由汇编跳板入口填充，
     * 传递给C++分发函数用于提取参数和返回值
     *
     * AAPCS64调用约定：
     * - X0-X7 传递前8个整数/指针参数（也用于返回值）
     * - V0-V7 (D0-D7) 传递前8个浮点参数（也用于返回值）
     * - 整数和浮点寄存器独立计数，混合参数按各自序号从对应寄存器提取
     * - 超过8个的参数（不论类型）按声明顺序在栈上传递
     * - struct 返回值：小于等于16字节的通过 X0/X1（或 V0/V1）返回，
     *   大于16字节的通过 X8 寄存器传入的缓冲区指针间接返回
     *
     * 字段顺序与汇编跳板中的存储顺序严格一致：
     * [SP+0]   = X0, [SP+8]   = X1, ... [SP+56]  = X7
     * [SP+64]  = V0, [SP+72]  = V1, ... [SP+120] = V7
     * [SP+128] = X8（struct 返回缓冲区指针）
     * [SP+136] = LR, [SP+144] = 原始SP（指向栈上第9个及之后的参数）
     */
    struct FARM64RegisterContext
    {
        uint64_t X0;    // 第1个整数参数/返回值（实例方法的this指针）
        uint64_t X1;    // 第2个整数参数
        uint64_t X2;    // 第3个整数参数
        uint64_t X3;    // 第4个整数参数
        uint64_t X4;    // 第5个整数参数
        uint64_t X5;    // 第6个整数参数
        uint64_t X6;    // 第7个整数参数
        uint64_t X7;    // 第8个整数参数
        uint64_t V0;    // 第1个浮点参数/返回值的原始64位位模式
        uint64_t V1;    // 第2个浮点参数
        uint64_t V2;    // 第3个浮点参数
        uint64_t V3;    // 第4个浮点参数
        uint64_t V4;    // 第5个浮点参数
        uint64_t V5;    // 第6个浮点参数
        uint64_t V6;    // 第7个浮点参数
        uint64_t V7;    // 第8个浮点参数
        uint64_t X8;    // struct 返回值缓冲区指针（大于16字节的 struct 返回时由调用方传入）
        uint64_t LR;    // 返回地址（X30，跳板被调用时的链接寄存器值）
        uint64_t SP;    // 栈指针（跳板入口时的SP，指向栈上第9个及之后的参数）
    };

    /**
     * 跳板支持的最大参数数量
     * X0-X7/V0-V7 提供8个寄存器参数，栈上最多再读取8个，合计16个
     * 足以覆盖绝大多数托管方法的参数数量
     */
    static constexpr int32_t MAX_TRAMPOLINE_ARGS = 16;

    /**
     * 判断栈类型是否为浮点类型
     * 浮点类型参数应从 V 寄存器提取，整数/指针类型从 X 寄存器提取
     * @param Type 栈类型枚举值
     * @return true 表示为浮点类型
     */
    inline bool IsFloatStackType(EIrpStackType Type)
    {
        return Type == EIrpStackType::R4 || Type == EIrpStackType::R8;
    }

    /**
     * ARM64跳板分发函数
     * 从汇编跳板入口调用，根据跳板索引获取IR方法上下文，
     * 从寄存器上下文中按参数类型提取参数，调用IR解释器执行方法，
     * 将返回值作为uint64_t返回（由汇编跳板写入X0/V0）
     *
     * 参数提取规则（按参数类型分发）：
     * - 浮点参数（R4/R8）：从 V0-V7 寄存器按浮点参数序号提取
     * - 整数/指针/对象参数：从 X0-X7 寄存器按整数参数序号提取
     * - 超过8个的参数：从栈上提取（按参数声明顺序混排）
     *
     * @param TrampolineIndex 跳板索引（0~MAX_TRAMPOLINES-1）
     * @param Ctx 寄存器上下文指针，包含X0-X7、V0-V7、X8、LR和原始SP
     * @return 方法返回值的原始8字节（整数/指针在X0，浮点数在V0）
     */
    extern "C" uint64_t ARM64TrampolineDispatch(int32_t TrampolineIndex, FARM64RegisterContext* Ctx)
    {
        /* 校验跳板索引和上下文指针 */
        if (TrampolineIndex < 0 || TrampolineIndex >= FIrVTablePatcher::MAX_TRAMPOLINES)
        {
            return 0;
        }

        if (Ctx == nullptr)
        {
            return 0;
        }

        /* 获取跳板上下文（IR方法索引、解释器实例、原始方法指针） */
        FIrVTablePatcher::FTrampolineContext* Context = FIrVTablePatcher::GetTrampolineContext(TrampolineIndex);
        if (Context == nullptr || Context->Interpreter == nullptr || Context->IrMethodIndex == INDEX_NONE)
        {
            /* 上下文无效，无法分派 */
            return 0;
        }

        FIrInterpreter* Interpreter = Context->Interpreter;
        int32_t IrMethodIndex = Context->IrMethodIndex;

        /* 查找方法条目以获取参数数量和参数类型 */
        FIrMethodEntry* MethodEntry = Interpreter->FindMethodEntry(IrMethodIndex);
        if (MethodEntry == nullptr)
        {
            /* 方法未注册，无法执行 */
            return 0;
        }

        /*
         * 确定参数数量
         * 虚方法（跳板修补的目标）均为实例方法，X0为this指针
         * FIrMethodEntry::ParamCount包含this指针，即Args[0]为this
         * 因此总参数数量 = ParamCount
         */
        int32_t ArgCount = MethodEntry->ParamCount;
        if (ArgCount < 0)
        {
            ArgCount = 0;
        }

        /* 限制参数数量不超过最大值，避免栈上数组越界 */
        int32_t ArgsToExtract = (ArgCount < MAX_TRAMPOLINE_ARGS) ? ArgCount : MAX_TRAMPOLINE_ARGS;

        /* 在栈上创建参数数组，避免动态内存分配 */
        FIrRuntimeValue Args[MAX_TRAMPOLINE_ARGS];
        for (int32_t i = 0; i < MAX_TRAMPOLINE_ARGS; ++i)
        {
            Args[i].I8 = 0;
        }

        /*
         * 按参数类型从对应寄存器提取参数
         * 整数和浮点寄存器独立计数，分别从 X0-X7 和 V0-V7 提取
         * 超过8个的参数从栈上提取（按参数声明顺序混排，不区分类型）
         */
        uint64_t IntRegValues[8] = {
            Ctx->X0, Ctx->X1, Ctx->X2, Ctx->X3,
            Ctx->X4, Ctx->X5, Ctx->X6, Ctx->X7
        };
        uint64_t FpRegValues[8] = {
            Ctx->V0, Ctx->V1, Ctx->V2, Ctx->V3,
            Ctx->V4, Ctx->V5, Ctx->V6, Ctx->V7
        };

        int32_t IntRegIdx = 0;      // 已使用的整数寄存器数量
        int32_t FpRegIdx = 0;       // 已使用的浮点寄存器数量
        int32_t StackArgIdx = 0;    // 已从栈上提取的参数数量
        const uint64_t* StackArgs = reinterpret_cast<const uint64_t*>(Ctx->SP);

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
                /* 浮点参数：从 V0-V7 寄存器提取 */
                if (FpRegIdx < 8)
                {
                    ArgValue = FpRegValues[FpRegIdx];
                    ++FpRegIdx;
                    bFromReg = true;
                }
            }
            else
            {
                /* 整数/指针/对象参数：从 X0-X7 寄存器提取 */
                if (IntRegIdx < 8)
                {
                    ArgValue = IntRegValues[IntRegIdx];
                    ++IntRegIdx;
                    bFromReg = true;
                }
            }

            if (!bFromReg)
            {
                /* 寄存器已用尽，从栈上提取（栈上参数按8字节对齐，按参数顺序布局） */
                if (StackArgs != nullptr)
                {
                    ArgValue = StackArgs[StackArgIdx];
                }
                ++StackArgIdx;
            }

            /* 将原始64位值写入参数缓冲区，联合体确保所有类型共享同一存储 */
            Args[i].I8 = static_cast<int64_t>(ArgValue);
        }

        /*
         * 调用IR解释器执行方法
         * 注意：传递截断后的 ArgsToExtract 而非原始 ArgCount，
         * 避免 ExecuteMethod 内部访问 Args[16] 及之后导致越界读取
         */
        FIrRuntimeValue OutResult;
        OutResult.I8 = 0;

        try
        {
            int32_t ExecResult = Interpreter->ExecuteMethod(IrMethodIndex, Args, ArgsToExtract, OutResult);
            (void)ExecResult;
        }
        catch (...)
        {
            /* 异常情况下返回0，避免异常穿越汇编跳板导致未定义行为 */
            return 0;
        }

        /*
         * 返回结果的原始8字节
         * 整数/指针返回值在X0中，浮点返回值通过fmov d0, x0写入V0
         * 联合体确保所有类型的返回值都通过I8字段以统一的8字节形式返回
         *
         * 注意：大于16字节的 struct 返回值需要通过 X8 寄存器传入的缓冲区指针间接返回，
         * 当前实现仅支持小于等于8字节的返回值，struct 返回需要解释器配合处理
         */
        return static_cast<uint64_t>(OutResult.I8);
    }

    /* ========== 平台相关汇编跳板 ========== */

#if defined(IR2CPP_ASM_GNU)

    /*
     * GCC/Clang ARM64 汇编跳板实现
     *
     * 跳板流程：
     * 1. 分配176字节栈空间（160字节上下文 + 16字节FP/LR保存区）
     * 2. 保存X0-X7到上下文（8个整数参数寄存器）
     * 3. 保存V0-V7到上下文（8个浮点参数寄存器，通过X9中转）
     * 4. 保存X8到上下文（struct 返回缓冲区指针）
     * 5. 保存LR和原始SP到上下文
     * 6. 保存FP和LR到恢复区
     * 7. 设置ARM64TrampolineDispatch参数（索引在X0，上下文指针在X1）
     * 8. 调用ARM64TrampolineDispatch
     * 9. 将返回值同时写入X0和V0（支持整数和浮点返回值）
     * 10. 恢复FP和LR
     * 11. 释放栈空间并返回
     *
     * 栈帧布局（分配176字节，保持16字节对齐）：
     * [SP+0]   = X0（第1个整数参数/this指针）
     * [SP+8]   = X1（第2个整数参数）
     * [SP+16]  = X2（第3个整数参数）
     * [SP+24]  = X3（第4个整数参数）
     * [SP+32]  = X4（第5个整数参数）
     * [SP+40]  = X5（第6个整数参数）
     * [SP+48]  = X6（第7个整数参数）
     * [SP+56]  = X7（第8个整数参数）
     * [SP+64]  = V0（第1个浮点参数，64位位模式）
     * [SP+72]  = V1（第2个浮点参数）
     * [SP+80]  = V2（第3个浮点参数）
     * [SP+88]  = V3（第4个浮点参数）
     * [SP+96]  = V4（第5个浮点参数）
     * [SP+104] = V5（第6个浮点参数）
     * [SP+112] = V6（第7个浮点参数）
     * [SP+120] = V7（第8个浮点参数）
     * [SP+128] = X8（struct 返回缓冲区指针）
     * [SP+136] = LR（返回地址，存入上下文）
     * [SP+144] = 原始SP（跳板入口时的SP，指向栈上第9个及之后的参数）
     * [SP+152] = FP（X29，帧指针，用于恢复）
     * [SP+160] = LR（X30，链接寄存器，用于恢复）
     * [SP+168~176] = 对齐填充（保持16字节对齐）
     *
     * AAPCS64合规性说明：
     * - SP始终保持16字节对齐（176是16的倍数）
     * - X29（FP）和X30（LR）为被调用者保存寄存器，显式保存/恢复
     * - X19-X28未被修改，无需保存
     * - X9-X18为调用者保存寄存器，AOT调用方应预期其被破坏
     * - V0-V7为参数寄存器，保存后由 dispatch 函数按参数类型提取
     * - 返回值放入X0（整数/指针）和V0（浮点），覆盖所有返回类型
     *
     * 注意：裸函数中只能使用基本汇编（basic asm），不能使用扩展汇编
     * 浮点寄存器 V0-V7 通过 X9 中转保存到栈上（str 不支持直接从 V 寄存器存储到栈）
     * 实际上 stp d0, d1, [sp, #64] 可以直接存储，但为了与上下文结构体字段类型（uint64_t）匹配，
     * 使用 fmov x9, dN + str x9, [sp, #offset] 的方式保存64位位模式
     */

    /**
     * 定义ARM64裸函数跳板入口
     * 使用GCC/Clang的__attribute__((naked))声明，函数体仅包含内联汇编
     * @param N 跳板索引（0~255），嵌入为汇编立即数
     */
#define DEFINE_ARM64_TRAMPOLINE_ENTRY(N)                                      \
    extern "C" __attribute__((naked)) void ARM64TrampolineEntry##N()          \
    {                                                                         \
        __asm__ volatile(                                                     \
            /* 分配176字节栈空间，保持16字节对齐 */                               \
            "sub sp, sp, #176\n"                                              \
            /* 保存X0-X7到上下文（8个整数参数寄存器） */                          \
            "stp x0, x1, [sp, #0]\n"                                          \
            "stp x2, x3, [sp, #16]\n"                                         \
            "stp x4, x5, [sp, #32]\n"                                         \
            "stp x6, x7, [sp, #48]\n"                                         \
            /* 保存V0-V7到上下文（8个浮点参数寄存器，通过X9中转） */                \
            "fmov x9, d0\n"                                                   \
            "str x9, [sp, #64]\n"                                             \
            "fmov x9, d1\n"                                                   \
            "str x9, [sp, #72]\n"                                             \
            "fmov x9, d2\n"                                                   \
            "str x9, [sp, #80]\n"                                             \
            "fmov x9, d3\n"                                                   \
            "str x9, [sp, #88]\n"                                             \
            "fmov x9, d4\n"                                                   \
            "str x9, [sp, #96]\n"                                             \
            "fmov x9, d5\n"                                                   \
            "str x9, [sp, #104]\n"                                            \
            "fmov x9, d6\n"                                                   \
            "str x9, [sp, #112]\n"                                            \
            "fmov x9, d7\n"                                                   \
            "str x9, [sp, #120]\n"                                            \
            /* 保存X8到上下文（struct 返回缓冲区指针） */                          \
            "str x8, [sp, #128]\n"                                            \
            /* 保存LR到上下文（返回地址） */                                     \
            "str x30, [sp, #136]\n"                                           \
            /* 计算原始SP（跳板入口时的SP = 当前SP + 176）并保存到上下文 */          \
            "add x9, sp, #176\n"                                              \
            "str x9, [sp, #144]\n"                                            \
            /* 保存FP和LR到恢复区（用于函数返回时恢复） */                          \
            "stp x29, x30, [sp, #152]\n"                                      \
            /* 设置分发函数参数：X0=跳板索引，X1=上下文指针 */                      \
            "mov x0, #" ARM64_TOSTRING(N) "\n"                                \
            "mov x1, sp\n"                                                    \
            /* 调用C++分发函数，返回值在X0中 */                                  \
            ASM_BL(ARM64TrampolineDispatch)                                   \
            /* 将返回值同时写入V0，支持浮点返回类型 */                             \
            "fmov d0, x0\n"                                                   \
            /* 恢复FP和LR */                                                   \
            "ldp x29, x30, [sp, #152]\n"                                      \
            /* 释放栈空间 */                                                   \
            "add sp, sp, #176\n"                                              \
            /* 返回到AOT调用方 */                                              \
            "ret\n"                                                           \
        );                                                                    \
    }

    /*
     * 生成256个ARM64跳板入口函数（索引0~255）
     * 每个入口对应一个跳板槽位，由VTablePatcher按索引分配使用
     * 使用宏自动生成，避免手动编写256个函数定义
     */
    DEFINE_ARM64_TRAMPOLINE_ENTRY(0)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(1)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(2)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(3)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(4)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(5)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(6)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(7)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(8)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(9)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(10)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(11)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(12)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(13)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(14)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(15)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(16)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(17)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(18)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(19)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(20)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(21)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(22)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(23)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(24)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(25)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(26)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(27)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(28)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(29)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(30)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(31)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(32)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(33)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(34)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(35)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(36)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(37)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(38)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(39)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(40)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(41)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(42)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(43)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(44)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(45)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(46)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(47)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(48)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(49)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(50)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(51)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(52)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(53)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(54)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(55)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(56)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(57)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(58)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(59)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(60)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(61)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(62)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(63)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(64)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(65)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(66)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(67)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(68)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(69)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(70)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(71)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(72)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(73)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(74)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(75)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(76)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(77)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(78)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(79)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(80)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(81)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(82)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(83)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(84)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(85)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(86)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(87)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(88)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(89)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(90)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(91)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(92)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(93)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(94)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(95)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(96)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(97)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(98)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(99)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(100)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(101)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(102)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(103)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(104)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(105)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(106)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(107)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(108)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(109)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(110)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(111)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(112)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(113)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(114)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(115)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(116)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(117)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(118)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(119)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(120)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(121)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(122)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(123)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(124)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(125)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(126)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(127)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(128)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(129)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(130)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(131)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(132)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(133)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(134)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(135)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(136)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(137)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(138)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(139)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(140)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(141)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(142)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(143)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(144)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(145)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(146)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(147)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(148)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(149)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(150)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(151)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(152)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(153)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(154)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(155)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(156)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(157)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(158)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(159)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(160)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(161)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(162)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(163)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(164)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(165)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(166)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(167)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(168)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(169)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(170)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(171)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(172)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(173)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(174)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(175)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(176)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(177)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(178)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(179)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(180)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(181)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(182)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(183)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(184)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(185)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(186)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(187)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(188)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(189)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(190)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(191)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(192)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(193)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(194)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(195)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(196)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(197)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(198)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(199)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(200)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(201)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(202)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(203)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(204)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(205)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(206)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(207)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(208)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(209)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(210)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(211)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(212)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(213)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(214)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(215)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(216)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(217)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(218)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(219)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(220)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(221)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(222)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(223)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(224)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(225)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(226)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(227)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(228)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(229)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(230)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(231)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(232)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(233)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(234)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(235)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(236)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(237)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(238)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(239)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(240)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(241)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(242)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(243)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(244)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(245)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(246)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(247)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(248)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(249)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(250)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(251)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(252)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(253)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(254)
    DEFINE_ARM64_TRAMPOLINE_ENTRY(255)

    /* 取消宏定义，避免污染后续代码 */
#undef DEFINE_ARM64_TRAMPOLINE_ENTRY

#else
    /*
     * MSVC不支持ARM64内联汇编和裸函数
     * 但MSVC不 targeting iOS/Android ARM64，此分支实际不会编译
     * 若需要支持MSVC ARM64（如Windows on ARM），需使用外部.asm文件
     */
#endif // IR2CPP_ASM_GNU

    /**
     * 获取ARM64跳板函数指针
     * 根据跳板索引返回对应的汇编跳板入口函数指针，
     * 供VTablePatcher在ARM64平台上替换虚表槽位时使用
     *
     * @param Index 跳板索引（0~MAX_TRAMPOLINES-1）
     * @return 跳板函数指针，索引无效或平台不支持返回nullptr
     */
    FIrTrampolineFunc GetARM64Trampoline(int32_t Index)
    {
        if (Index < 0 || Index >= FIrVTablePatcher::MAX_TRAMPOLINES)
        {
            return nullptr;
        }

#if defined(IR2CPP_ASM_GNU)
        /* GCC/Clang ARM64: 使用汇编裸函数跳板 */
        static FIrTrampolineFunc TrampolineTable[FIrVTablePatcher::MAX_TRAMPOLINES] =
        {
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry0),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry1),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry2),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry3),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry4),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry5),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry6),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry7),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry8),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry9),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry10),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry11),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry12),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry13),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry14),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry15),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry16),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry17),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry18),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry19),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry20),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry21),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry22),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry23),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry24),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry25),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry26),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry27),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry28),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry29),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry30),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry31),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry32),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry33),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry34),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry35),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry36),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry37),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry38),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry39),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry40),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry41),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry42),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry43),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry44),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry45),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry46),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry47),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry48),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry49),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry50),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry51),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry52),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry53),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry54),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry55),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry56),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry57),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry58),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry59),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry60),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry61),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry62),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry63),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry64),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry65),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry66),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry67),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry68),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry69),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry70),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry71),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry72),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry73),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry74),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry75),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry76),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry77),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry78),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry79),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry80),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry81),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry82),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry83),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry84),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry85),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry86),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry87),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry88),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry89),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry90),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry91),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry92),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry93),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry94),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry95),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry96),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry97),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry98),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry99),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry100),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry101),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry102),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry103),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry104),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry105),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry106),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry107),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry108),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry109),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry110),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry111),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry112),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry113),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry114),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry115),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry116),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry117),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry118),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry119),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry120),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry121),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry122),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry123),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry124),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry125),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry126),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry127),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry128),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry129),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry130),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry131),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry132),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry133),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry134),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry135),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry136),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry137),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry138),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry139),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry140),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry141),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry142),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry143),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry144),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry145),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry146),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry147),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry148),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry149),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry150),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry151),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry152),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry153),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry154),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry155),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry156),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry157),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry158),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry159),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry160),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry161),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry162),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry163),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry164),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry165),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry166),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry167),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry168),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry169),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry170),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry171),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry172),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry173),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry174),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry175),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry176),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry177),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry178),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry179),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry180),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry181),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry182),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry183),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry184),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry185),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry186),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry187),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry188),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry189),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry190),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry191),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry192),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry193),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry194),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry195),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry196),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry197),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry198),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry199),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry200),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry201),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry202),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry203),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry204),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry205),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry206),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry207),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry208),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry209),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry210),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry211),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry212),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry213),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry214),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry215),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry216),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry217),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry218),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry219),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry220),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry221),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry222),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry223),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry224),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry225),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry226),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry227),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry228),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry229),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry230),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry231),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry232),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry233),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry234),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry235),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry236),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry237),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry238),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry239),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry240),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry241),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry242),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry243),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry244),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry245),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry246),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry247),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry248),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry249),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry250),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry251),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry252),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry253),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry254),
            reinterpret_cast<FIrTrampolineFunc>(&ARM64TrampolineEntry255)
        };
        return TrampolineTable[Index];
#else
        /*
         * MSVC ARM64不支持内联汇编和裸函数，无法实现汇编跳板
         * 返回nullptr，调用方应回退到C++模板跳板机制
         * （即使用FIrVTablePatcher::CTrampolineTable_和DispatchTrampoline）
         */
        return nullptr;
#endif
    }

} // namespace ir2cpp_runtime

#endif // IR2CPP_ARCH_ARM64
