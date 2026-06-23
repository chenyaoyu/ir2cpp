#pragma once

#include "CoreMinimal.h"

/**
 * 寄存器 IR 操作码枚举，覆盖常量载入、算术、位运算、比较、转换、
 * 变量读写、对象操作、方法调用、控制流、类型操作、数组操作、
 * 间接访问、异常处理及 Unreal 特有指令 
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
    IrpMov     = 0x0C05,  // 寄存器间复制（phi 节点合并用） [DstReg, SrcReg]

    // ===== 异常处理（0x0Dxx） =====
    IrpThrow       = 0x0D00,  // 抛出异常
    IrpLeave       = 0x0D01,  // 离开受保护区域
    IrpEndFinally  = 0x0D02,  // 结束 finally
    IrpBeginCatch  = 0x0D03,  // 开始 catch 块
    IrpEndCatch    = 0x0D04,  // 结束 catch 块
    IrpRethrow     = 0x0D05,  // 重新抛出当前异常（保留原始调用栈）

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
 * 获取指令类别（操作码高 8 位） 
 * @param Op 操作码
 * @return 指令类别值（0x01~0x0E）
 */
inline uint8_t GetOpcodeCategory(EIrpOpcode Op)
{
    return static_cast<uint8_t>(static_cast<uint16_t>(Op) >> 8);
}

/**
 * 判断是否为分支指令 
 * @param Op 操作码
 * @return true 表示为分支指令
 */
inline bool IsBranchOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code == static_cast<uint16_t>(EIrpOpcode::IrpBr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrTrue)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrFalse)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpSwitch)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLeave);
}

/**
 * 判断是否为溢出检查算术指令
 * @param Op 操作码
 * @return true 表示为溢出检查指令
 */
inline bool IsOverflowOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code == static_cast<uint16_t>(EIrpOpcode::IrpAddOvf)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpSubOvf)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpMulOvf);
}

/**
 * 判断是否为调用指令
 * @param Op 操作码
 * @return true 表示为调用指令
 */
inline bool IsCallOpcode(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);
    return Code == static_cast<uint16_t>(EIrpOpcode::IrpCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpCallVirt)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNewObjCtor)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeSpawn);
}

/**
 * 获取操作码的默认操作数数量
 * 根据操作码的语义返回期望的操作数数量，避免依赖操作数值是否为 0 来推断
 * @param Op 操作码
 * @return 默认操作数数量（0-4）
 */
inline uint8_t GetDefaultOperandCount(EIrpOpcode Op)
{
    const uint16_t Code = static_cast<uint16_t>(Op);

    /* 0 个操作数的指令：算术、位运算、比较、转换、Ret、Nop、Throw 等 */
    if ((Code >= 0x0200 && Code <= 0x020A) /* 算术运算 */
        || (Code >= 0x0300 && Code <= 0x0306) /* 位运算 */
        || (Code >= 0x0400 && Code <= 0x0409) /* 比较运算 */
        || (Code >= 0x0500 && Code <= 0x0508) /* 类型转换 */
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdcI4)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdcI8)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdcR4)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdcR8)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdNull)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpRet)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNop)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpThrow)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpEndFinally)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpEndCatch)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpRethrow)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdElem)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStElem)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdLen)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeTArrayAdd)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeTArrayRemove)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeTArrayNum)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeSharedPtrGet))
    {
        return 0;
    }

    /* 2 个操作数的指令：寄存器间复制（phi 节点用） */
    if (Code == static_cast<uint16_t>(EIrpOpcode::IrpMov))
    {
        return 2;
    }

    /* 1 个操作数的指令：变量读写、字段访问、分支、类型操作等 */
    if (Code == static_cast<uint16_t>(EIrpOpcode::IrpLdStr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdLoc)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStLoc)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdArg)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStArg)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdStaticField)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStStaticField)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdFld)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStFld)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdSFld)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStSFld)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdFlda)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpInitObj)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdFtn)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdVirtFtn)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrTrue)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBrFalse)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLeave)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpIsInst)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpCastClass)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBox)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUnbox)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpSizeof)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNewArr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdElemAddr)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdInd)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStInd)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpLdObj)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpStObj)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpCopyObj)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpBeginCatch)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeGetReflected)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeSetReflected)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeBindDelegate))
    {
        return 1;
    }

    /* 2 个操作数的指令：方法调用（方法索引 + 参数数量） */
    if (Code == static_cast<uint16_t>(EIrpOpcode::IrpCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpCallVirt)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNewObjCtor)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpNewObj)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeCall)
        || Code == static_cast<uint16_t>(EIrpOpcode::IrpUeSpawn))
    {
        return 2;
    }

    /* Switch 指令的操作数数量可变，由调用方设置 */
    if (Code == static_cast<uint16_t>(EIrpOpcode::IrpSwitch))
    {
        return 1; /* 默认 1 个操作数（case 数量），实际 case 目标在外部存储 */
    }

    /* 默认返回 0 */
    return 0;
}
