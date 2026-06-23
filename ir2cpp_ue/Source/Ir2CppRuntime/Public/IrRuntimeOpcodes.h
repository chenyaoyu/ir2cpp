#pragma once

#include "CoreMinimal.h"

/**
 * 寄存器 IR 操作码枚举（运行时副本，与编辑器端 IrOpcodes.h 保持一致）
 */
enum class EIrpOpcode : uint16_t
{
    // ===== 常量载入（0x01xx） =====
    IrpLdcI4  = 0x0100,  // 载入 32 位整数常量
    IrpLdcI8  = 0x0101,  // 载入 64 位整数常量
    IrpLdcR4  = 0x0102,  // 载入 32 位浮点常量
    IrpLdcR8  = 0x0103,  // 载入 64 位浮点常量
    IrpLdNull = 0x0104,  // 载入 null 引用
    IrpLdStr  = 0x0105,  // 载入字符串常量（索引到字符串表）

    // ===== 算术运算（0x02xx） =====
    IrpAdd   = 0x0200,  // 加法
    IrpSub   = 0x0201,  // 减法
    IrpMul   = 0x0202,  // 乘法
    IrpDiv   = 0x0203,  // 除法（有符号）
    IrpDivUn = 0x0204,  // 除法（无符号）
    IrpRem   = 0x0205,  // 取余（有符号）
    IrpRemUn = 0x0206,  // 取余（无符号）
    IrpNeg    = 0x0207,  // 取负
    IrpAddOvf = 0x0208,  // 加法（溢出检查）
    IrpSubOvf = 0x0209,  // 减法（溢出检查）
    IrpMulOvf = 0x020A,  // 乘法（溢出检查）

    // ===== 位运算（0x03xx） =====
    IrpAnd   = 0x0300,  // 按位与
    IrpOr    = 0x0301,  // 按位或
    IrpXor   = 0x0302,  // 按位异或
    IrpNot   = 0x0303,  // 按位取反
    IrpShl   = 0x0304,  // 左移
    IrpShr   = 0x0305,  // 右移（有符号）
    IrpShrUn = 0x0306,  // 右移（无符号）

    // ===== 比较运算（0x04xx） =====
    IrpEq    = 0x0400,  // 相等比较
    IrpNe    = 0x0401,  // 不等比较
    IrpGt    = 0x0402,  // 大于（有符号）
    IrpGtUn  = 0x0403,  // 大于（无符号）
    IrpGe    = 0x0404,  // 大于等于（有符号）
    IrpGeUn  = 0x0405,  // 大于等于（无符号）
    IrpLt    = 0x0406,  // 小于（有符号）
    IrpLtUn  = 0x0407,  // 小于（无符号）
    IrpLe    = 0x0408,  // 小于等于（有符号）
    IrpLeUn  = 0x0409,  // 小于等于（无符号）

    // ===== 类型转换（0x05xx） =====
    IrpConvI4    = 0x0500,  // 转换为 I4
    IrpConvI8    = 0x0501,  // 转换为 I8
    IrpConvR4    = 0x0502,  // 转换为 R4
    IrpConvR8    = 0x0503,  // 转换为 R8
    IrpConvPtr   = 0x0504,  // 转换为 Ptr
    IrpConvOvfI4 = 0x0505,  // 转换 I4（溢出检查）
    IrpConvOvfI8 = 0x0506,  // 转换 I8（溢出检查）
    IrpConvOvfU4 = 0x0507,  // 转换 U4（溢出检查）
    IrpConvOvfU8 = 0x0508,  // 转换 U8（溢出检查）

    // ===== 变量读写（0x06xx） =====
    IrpLdLoc         = 0x0600,  // 载入局部变量
    IrpStLoc         = 0x0601,  // 存储局部变量
    IrpLdArg         = 0x0602,  // 载入参数
    IrpStArg         = 0x0603,  // 存储参数
    IrpLdStaticField = 0x0604,  // 载入静态字段
    IrpStStaticField = 0x0605,  // 存储静态字段

    // ===== 对象操作（0x07xx） =====
    IrpNewObj  = 0x0700,  // 创建对象
    IrpLdFld   = 0x0701,  // 载入实例字段
    IrpStFld   = 0x0702,  // 存储实例字段
    IrpLdSFld  = 0x0703,  // 载入静态字段（同 0x0604，保留兼容）
    IrpStSFld  = 0x0704,  // 存储静态字段（同 0x0605，保留兼容）
    IrpLdFlda  = 0x0705,  // 载入字段地址
    IrpInitObj = 0x0706,  // 初始化对象

    // ===== 方法调用（0x08xx） =====
    IrpCall       = 0x0800,  // 直接调用
    IrpCallVirt   = 0x0801,  // 虚函数调用
    IrpNewObjCtor = 0x0802,  // 调用构造函数（创建对象并调用 ctor）
    IrpLdFtn      = 0x0803,  // 载入函数指针
    IrpLdVirtFtn  = 0x0804,  // 载入虚函数指针
    IrpUeCall     = 0x0805,  // 调用 Unreal 反射函数（UFunction::Invoke）
    IrpUeSpawn    = 0x0806,  // Spawn Unreal 对象

    // ===== 控制流（0x09xx） =====
    IrpBr      = 0x0900,  // 无条件跳转
    IrpBrTrue  = 0x0901,  // 非零跳转
    IrpBrFalse = 0x0902,  // 零跳转
    IrpSwitch  = 0x0903,  // switch 跳转
    IrpRet     = 0x0904,  // 返回
    IrpNop     = 0x0905,  // 空操作

    // ===== 类型操作（0x0Axx） =====
    IrpIsInst    = 0x0A00,  // 类型检查（isinst）
    IrpCastClass = 0x0A01,  // 类型转换（castclass）
    IrpBox       = 0x0A02,  // 装箱
    IrpUnbox     = 0x0A03,  // 拆箱
    IrpSizeof    = 0x0A04,  // 获取类型大小

    // ===== 数组操作（0x0Bxx） =====
    IrpNewArr     = 0x0B00,  // 创建数组
    IrpLdElem     = 0x0B01,  // 载入数组元素
    IrpStElem     = 0x0B02,  // 存储数组元素
    IrpLdLen      = 0x0B03,  // 获取数组长度
    IrpLdElemAddr = 0x0B04,  // 载入数组元素地址

    // ===== 间接访问（0x0Cxx） =====
    IrpLdInd   = 0x0C00,  // 间接载入
    IrpStInd   = 0x0C01,  // 间接存储
    IrpLdObj   = 0x0C02,  // 载入值类型
    IrpStObj   = 0x0C03,  // 存储值类型
    IrpCopyObj = 0x0C04,  // 复制值类型

    // ===== 异常处理（0x0Dxx） =====
    IrpThrow       = 0x0D00,  // 抛出异常
    IrpLeave       = 0x0D01,  // 离开受保护区域
    IrpEndFinally  = 0x0D02,  // 结束 finally
    IrpBeginCatch  = 0x0D03,  // 开始 catch 块
    IrpEndCatch    = 0x0D04,  // 结束 catch 块

    // ===== Unreal 特有（0x0Exx） =====
    IrpUeGetReflected  = 0x0E00,  // 获取反射属性值
    IrpUeSetReflected  = 0x0E01,  // 设置反射属性值
    IrpUeBindDelegate  = 0x0E02,  // 绑定委托
    IrpUeTArrayAdd     = 0x0E03,  // TArray::Add
    IrpUeTArrayRemove  = 0x0E04,  // TArray::Remove
    IrpUeTArrayNum     = 0x0E05,  // TArray::Num
    IrpUeSharedPtrGet  = 0x0E06,  // TSharedPtr::Get
};

/**
 * 栈类型枚举（运行时副本）
 */
enum class EIrpStackType : uint8_t
{
    I4        = 0,  // 32位整数
    I8        = 1,  // 64位整数
    R4        = 2,  // 32位浮点
    R8        = 3,  // 64位浮点
    Ptr       = 4,  // 原生指针
    Ref       = 5,  // 托管引用
    Obj       = 6,  // 对象引用
    ValueType = 7,  // 值类型
};

/**
 * 异常处理器类型枚举（运行时副本）
 */
enum class EIrpHandlerKind : uint8_t
{
    Catch  = 0,  // catch 处理器
    Filter = 1,  // filter 处理器
    Finally = 2,  // finally 处理器
    Fault  = 3,  // fault 处理器
};

/**
 * IR 指令结构（运行时解码用）
 */
struct FIrpInstruction
{
    EIrpOpcode Opcode;          // 操作码
    EIrpStackType ResultType;   // 结果栈类型
    uint8_t OperandCount;       // 操作数数量
    int32_t Operands[4];        // 操作数
    int64_t IntConstant;        // 整数常量值
    double FloatConstant;       // 浮点常量值
};

/**
 * 判断是否为分支指令
 */
inline bool IrIsBranchOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code == static_cast<uint16_t>(EIrpOpcode::IrpBr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrTrue)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrFalse)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpSwitch)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLeave);
}

/**
 * 判断是否为调用指令
 */
inline bool IrIsCallOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code == static_cast<uint16_t>(EIrpOpcode::IrpCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpCallVirt)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNewObjCtor)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeSpawn);
}
