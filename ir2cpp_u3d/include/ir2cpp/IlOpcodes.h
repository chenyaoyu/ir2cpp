#pragma once

#include "IrPlatform.h"

namespace ir2cpp
{

    /**
     * C# IL 操作码枚举
     * 参考 ECMA-335 标准和 System.Reflection.Emit.OpCodes
     * 仅列出ir2cpp需要处理的IL指令子集
     */
    enum class EIlOpcode : uint16_t
    {
        // ===== 常量载入 =====
        Nop          = 0x0000,  // 空操作
        Break        = 0x0001,  // 断点
        LdArg_0      = 0x0002,  // 载入参数0
        LdArg_1      = 0x0003,  // 载入参数1
        LdArg_2      = 0x0004,  // 载入参数2
        LdArg_3      = 0x0005,  // 载入参数3
        LdLoc_0      = 0x0006,  // 载入局部变量0
        LdLoc_1      = 0x0007,  // 载入局部变量1
        LdLoc_2      = 0x0008,  // 载入局部变量2
        LdLoc_3      = 0x0009,  // 载入局部变量3
        StLoc_0      = 0x000A,  // 存储局部变量0
        StLoc_1      = 0x000B,  // 存储局部变量1
        StLoc_2      = 0x000C,  // 存储局部变量2
        StLoc_3      = 0x000D,  // 存储局部变量3
        LdArg_S      = 0x000E,  // 载入参数（短格式，uint8操作数）
        LdArgA_S     = 0x000F,  // 载入参数地址（短格式）
        StArg_S      = 0x0010,  // 存储参数（短格式）
        LdLoc_S      = 0x0011,  // 载入局部变量（短格式）
        LdLocA_S     = 0x0012,  // 载入局部变量地址（短格式）
        StLoc_S      = 0x0013,  // 存储局部变量（短格式）
        LdNull       = 0x0014,  // 载入null
        Ldc_I4_M1    = 0x0015,  // 载入int32 -1
        Ldc_I4_0     = 0x0016,  // 载入int32 0
        Ldc_I4_1     = 0x0017,  // 载入int32 1
        Ldc_I4_2     = 0x0018,  // 载入int32 2
        Ldc_I4_3     = 0x0019,  // 载入int32 3
        Ldc_I4_4     = 0x001A,  // 载入int32 4
        Ldc_I4_5     = 0x001B,  // 载入int32 5
        Ldc_I4_6     = 0x001C,  // 载入int32 6
        Ldc_I4_7     = 0x001D,  // 载入int32 7
        Ldc_I4_8     = 0x001E,  // 载入int32 8
        Ldc_I4_S     = 0x001F,  // 载入int32（短格式，int8操作数）
        Ldc_I4       = 0x0020,  // 载入int32（int32操作数）
        Ldc_I8       = 0x0021,  // 载入int64
        Ldc_R4       = 0x0022,  // 载入float32
        Ldc_R8       = 0x0023,  // 载入float64
        LdStr        = 0x0072,  // 载入字符串字面量（token操作数）
        LdToken      = 0x00D0,  // 载入元数据token

        // ===== 算术运算 =====
        Add       = 0x0058,  // 加法
        Sub       = 0x0059,  // 减法
        Mul       = 0x005A,  // 乘法
        Div       = 0x005B,  // 除法（有符号）
        Div_Un    = 0x005C,  // 除法（无符号）
        Rem       = 0x005D,  // 取余（有符号）
        Rem_Un    = 0x005E,  // 取余（无符号）
        And       = 0x005F,  // 按位与
        Or        = 0x0060,  // 按位或
        Xor       = 0x0061,  // 按位异或
        Shl       = 0x0062,  // 左移
        Shr       = 0x0063,  // 右移（有符号）
        Shr_Un    = 0x0064,  // 右移（无符号）
        Neg       = 0x0065,  // 取负
        Not       = 0x0066,  // 按位取反
        Add_Ovf   = 0x00D6,  // 加法（溢出检查）
        Add_Ovf_Un = 0x00D7, // 加法（无符号溢出检查）
        Mul_Ovf   = 0x00D8,  // 乘法（溢出检查）
        Mul_Ovf_Un = 0x00D9, // 乘法（无符号溢出检查）
        Sub_Ovf   = 0x00DA,  // 减法（溢出检查）
        Sub_Ovf_Un = 0x00DB, // 减法（无符号溢出检查）

        // ===== 类型转换 =====
        Conv_I1   = 0x0067,  // 转换为int8
        Conv_I2   = 0x0068,  // 转换为int16
        Conv_I4   = 0x0069,  // 转换为int32
        Conv_I8   = 0x006A,  // 转换为int64
        Conv_R4   = 0x006B,  // 转换为float32
        Conv_R8   = 0x006C,  // 转换为float64
        Conv_U4   = 0x006D,  // 转换为uint32
        Conv_U8   = 0x006E,  // 转换为uint64
        Conv_I    = 0x00D3,  // 转换为native int
        Conv_Ovf_I1   = 0x00B3,  // 转换int8（溢出检查）
        Conv_Ovf_U1   = 0x00B4,  // 转换uint8（溢出检查）
        Conv_Ovf_I2   = 0x00B5,  // 转换int16（溢出检查）
        Conv_Ovf_U2   = 0x00B6,  // 转换uint16（溢出检查）
        Conv_Ovf_I4   = 0x00B7,  // 转换int32（溢出检查）
        Conv_Ovf_U4   = 0x00B8,  // 转换uint32（溢出检查）
        Conv_Ovf_I8   = 0x00B9,  // 转换int64（溢出检查）
        Conv_Ovf_U8   = 0x00BA,  // 转换uint64（溢出检查）

        // ===== 比较运算 =====
        Ceq       = 0x00FE01, // 相等比较（双字节指令）
        Cgt       = 0x00FE02, // 大于
        Cgt_Un    = 0x00FE03, // 大于（无符号/NaN）
        Clt       = 0x00FE04, // 小于
        Clt_Un    = 0x00FE05, // 小于（无符号/NaN）

        // ===== 分支 =====
        Br        = 0x0038,  // 无条件跳转（int32偏移）
        Br_S      = 0x002B,  // 无条件跳转（int8偏移）
        Brfalse   = 0x0039,  // 零跳转
        Brfalse_S = 0x002C,  // 零跳转（短格式）
        Brtrue    = 0x003A,  // 非零跳转
        Brtrue_S  = 0x002D,  // 非零跳转（短格式）
        Beq       = 0x003B,  // 相等跳转
        Beq_S     = 0x002E,  // 相等跳转（短格式）
        Bge       = 0x003C,  // 大于等于跳转
        Bge_S     = 0x002F,  // 大于等于跳转（短格式）
        Bgt       = 0x003D,  // 大于跳转
        Bgt_S     = 0x0030,  // 大于跳转（短格式）
        Ble       = 0x003E,  // 小于等于跳转
        Ble_S     = 0x0031,  // 小于等于跳转（短格式）
        Blt       = 0x003F,  // 小于跳转
        Blt_S     = 0x0032,  // 小于跳转（短格式）
        Bne_Un    = 0x0040,  // 不等跳转（无符号）
        Bne_Un_S  = 0x0033,  // 不等跳转（短格式，无符号）
        Switch    = 0x0045,  // switch跳转

        // ===== 方法调用 =====
        Call      = 0x0028,  // 直接调用（token操作数）
        Callvirt  = 0x006F,  // 虚函数调用（token操作数）
        Newobj    = 0x0073,  // 创建对象并调用构造函数
        Calli     = 0x0029,  // 间接调用（函数指针）
        Ret       = 0x002A,  // 返回

        // ===== 对象操作 =====
        Ldfld     = 0x007B,  // 载入实例字段
        Ldflda    = 0x007C,  // 载入实例字段地址
        Stfld     = 0x007D,  // 存储实例字段
        Ldsfld    = 0x007E,  // 载入静态字段
        Ldsflda   = 0x007F,  // 载入静态字段地址
        Stsfld    = 0x0080,  // 存储静态字段
        Dup       = 0x0025,  // 复制栈顶值
        Pop       = 0x0026,  // 弹出栈顶值

        // ===== 数组操作 =====
        Newarr    = 0x008D,  // 创建一维零基数数组
        Ldelem    = 0x0090,  // 载入数组元素（不常用，用具体类型版本）
        Stelem    = 0x0091,  // 存储数组元素（不常用，用具体类型版本）
        Ldlen     = 0x008E,  // 获取数组长度
        Ldelem_I4 = 0x0094,  // 载入int32数组元素
        Ldelem_I8 = 0x0095,  // 载入int64数组元素
        Ldelem_R4 = 0x0098,  // 载入float32数组元素
        Ldelem_R8 = 0x0099,  // 载入float64数组元素
        Ldelem_Ref = 0x008A, // 载入引用数组元素
        Stelem_I4 = 0x009C,  // 存储int32数组元素
        Stelem_I8 = 0x009D,  // 存储int64数组元素
        Stelem_R4 = 0x00A0,  // 存储float32数组元素
        Stelem_R8 = 0x00A1,  // 存储float64数组元素
        Stelem_Ref = 0x00A2, // 存储引用数组元素
        Ldelema   = 0x008F,  // 载入数组元素地址

        // ===== 类型操作 =====
        Isinst    = 0x0075,  // 类型检查
        Castclass = 0x0074,  // 类型转换
        Box       = 0x008C,  // 装箱
        Unbox     = 0x0079,  // 拆箱
        Unbox_Any = 0x00A5,  // 拆箱（泛型版本）
        Sizeof    = 0x00FE1C, // 获取类型大小

        // ===== 间接访问 =====
        Ldind_I1  = 0x0046,  // 间接载入int8
        Ldind_I4  = 0x0048,  // 间接载入int32
        Ldind_I8  = 0x0049,  // 间接载入int64
        Ldind_R4  = 0x004B,  // 间接载入float32
        Ldind_R8  = 0x004C,  // 间接载入float64
        Ldind_Ref = 0x0050,  // 间接载入引用
        Stind_I4  = 0x0052,  // 间接存储int32
        Stind_I8  = 0x0053,  // 间接存储int64
        Stind_R4  = 0x0056,  // 间接存储float32
        Stind_R8  = 0x0057,  // 间接存储float64
        Stind_Ref = 0x0051,  // 间接存储引用
        Ldobj     = 0x0071,  // 载入值类型
        Stobj     = 0x0081,  // 存储值类型
        Cpobj     = 0x0070,  // 复制值类型
        Initobj   = 0x00FE15, // 初始化对象

        // ===== 异常处理 =====
        Throw     = 0x007A,  // 抛出异常
        Leave     = 0x00DD,  // 离开受保护区域
        Leave_S   = 0x00DE,  // 离开受保护区域（短格式）
        Endfinally = 0x00DC, // 结束finally
        Rethrow   = 0x00FE1A, // 重新抛出异常

        // ===== 其他 =====
        Conv_U    = 0x00E0,  // 转换为native uint
        Ldftn     = 0x00FE06, // 载入函数指针
        Ldvirtftn = 0x00FE07, // 载入虚函数指针
        Arglist   = 0x00FE00, // 参数列表
        Localloc  = 0x00FE0F, // 局部堆分配
        Endfilter = 0x00FE11, // 结束filter
        Readonly  = 0x00FE1E, // 只读前缀
        Constrained = 0x00FE16, // 约束调用前缀
        Tail      = 0x00FE14, // 尾调用前缀
        Volatile  = 0x00FE13, // 易失前缀
        Unaligned = 0x00FE12, // 非对齐前缀

        // ===== 长格式变量/参数指令（0xFE前缀双字节指令） =====
        LdArg     = 0x00FE09, // 载入参数（长格式，uint16操作数）
        StArg     = 0x00FE0B, // 存储参数（长格式，uint16操作数）
        LdLoc     = 0x00FE0C, // 载入局部变量（长格式，uint16操作数）
        StLoc     = 0x00FE0D, // 存储局部变量（长格式，uint16操作数）
    };

    /**
     * IL指令结构，表示一条C# IL指令
     * 从DLL的MethodBody中解析得到
     */
    struct FIlInstruction
    {
        EIlOpcode Opcode;            // IL操作码
        int32_t Offset;              // IL字节偏移
        int32_t Size;                // 指令字节大小（含操作数）
        int32_t IntOperand;          // 整数操作数
        int64_t LongOperand;         // 64位整数操作数
        float FloatOperand;          // 浮点操作数
        double DoubleOperand;        // 双精度操作数
        uint32_t TokenOperand;       // 元数据token操作数
        int32_t BranchTarget;        // 分支目标偏移（-1表示非分支）
        TArray<int32_t> SwitchTargets; // switch跳转目标列表
    };

    /**
     * IL异常处理子句
     * 对应C# MethodBody.ExceptionHandlers中的信息
     */
    struct FIlExceptionHandler
    {
        uint8_t HandlerKind;         // 处理器类型（0=catch, 1=filter, 2=finally, 3=fault）
        int32_t TryOffset;           // try块起始偏移
        int32_t TryLength;           // try块长度
        int32_t HandlerOffset;       // handler起始偏移
        int32_t HandlerLength;       // handler长度
        int32_t FilterOffset;        // filter起始偏移（-1表示无filter）
        uint32_t CatchTypeToken;     // catch类型token（0表示catch all）
    };

    /**
     * IL方法体结构
     * 从DLL的MethodDef表中解析得到
     */
    struct FIlMethodBody
    {
        TArray<FIlInstruction> Instructions;     // IL指令列表
        TArray<FIlExceptionHandler> ExHandlers;  // 异常处理子句列表
        int32_t MaxStack;                        // 最大评估栈深度
        int32_t LocalVarSigToken;                // 局部变量签名token
        int32_t LocalCount;                      // 局部变量数量
        uint16_t Flags;                          // 方法体标志
    };

    /**
     * 判断IL操作码是否为双字节指令（0xFE前缀）
     * @param Code IL操作码
     * @return true 表示为双字节指令
     */
    inline bool IsTwoByteIlOpcode(uint8_t FirstByte)
    {
        return FirstByte == 0xFE;
    }

} // namespace ir2cpp
