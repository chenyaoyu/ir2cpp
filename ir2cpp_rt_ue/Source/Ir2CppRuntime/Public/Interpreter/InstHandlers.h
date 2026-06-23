#pragma once

#include "CoreMinimal.h"
#include "IrOpcodes.h"
#include "IrStackType.h"

class FIrStackFrame;
class FIrMetadataContext;
class FIrCallDispatcher;

/**
 * 指令处理器执行结果
 */
enum class EIrInstResult : uint8_t
{
    Continue = 0,       // 继续执行下一条指令
    Branch = 1,         // 跳转到目标偏移
    Return = 2,         // 方法返回
    Exception = 3,      // 抛出异常
    NotImplemented = 4, // 指令未实现
    InvalidOpcode = 5,  // 无效操作码
    LeaveFinally = 6,   // EndFinally 指令完成，需要返回到调用方处理
    Leave = 7,          // IrpLeave 指令，需要 ExecuteInner 检查 finally 边界
};

/**
 * 指令处理器集合
 * 处理各类 IR 指令：常量载入、算术运算、比较、转换、对象操作、方法调用、控制流、类型操作、数组操作、异常处理 
 */
class FIrInstHandlers
{
public:
    /** 构造指令处理器集合 */
    FIrInstHandlers();
    /** 析构指令处理器集合 */
    ~FIrInstHandlers();

    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext);
    /** 设置调用分派器 */
    void SetCallDispatcher(FIrCallDispatcher* InDispatcher);
    /** 设置解释器实例（用于异常状态访问） */
    void SetInterpreter(class FIrInterpreter* InInterpreter);
    /** 设置当前指令 IP（用于 HandleLeave 检查 finally 边界） */
    void SetCurrentIp(uint32_t InIp) { CurrentIp = InIp; }
    /** 设置当前方法定义（用于 HandleLeave 检查 finally 边界） */
    void SetCurrentMethodDef(const struct FIrMethodDef* InMethodDef) { CurrentMethodDef = InMethodDef; }

    /** 处理一条指令 */
    EIrInstResult HandleInstruction(EIrpOpcode Opcode, const FIrpInstruction& Inst,
                                     FIrStackFrame& Frame, int32_t& OutBranchTarget);

    // ===== 常量载入指令处理器 =====
    /** 载入 32 位整数常量 */
    EIrInstResult HandleLdcI4(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入 64 位整数常量 */
    EIrInstResult HandleLdcI8(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入 32 位浮点常量 */
    EIrInstResult HandleLdcR4(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入 64 位浮点常量 */
    EIrInstResult HandleLdcR8(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入 null 引用 */
    EIrInstResult HandleLdNull(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入字符串常量 */
    EIrInstResult HandleLdStr(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 算术运算指令处理器 =====
    /** 加法 */
    EIrInstResult HandleAdd(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 减法 */
    EIrInstResult HandleSub(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 乘法 */
    EIrInstResult HandleMul(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 除法（有符号） */
    EIrInstResult HandleDiv(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 除法（无符号） */
    EIrInstResult HandleDivUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 取余（有符号） */
    EIrInstResult HandleRem(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 取余（无符号） */
    EIrInstResult HandleRemUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 取负 */
    EIrInstResult HandleNeg(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 加法（溢出检查） */
    EIrInstResult HandleAddOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 减法（溢出检查） */
    EIrInstResult HandleSubOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 乘法（溢出检查） */
    EIrInstResult HandleMulOvf(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 位运算指令处理器 =====
    /** 按位与 */
    EIrInstResult HandleAnd(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 按位或 */
    EIrInstResult HandleOr(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 按位异或 */
    EIrInstResult HandleXor(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 按位取反 */
    EIrInstResult HandleNot(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 左移 */
    EIrInstResult HandleShl(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 右移（有符号） */
    EIrInstResult HandleShr(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 右移（无符号） */
    EIrInstResult HandleShrUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 比较运算指令处理器 =====
    /** 相等比较 */
    EIrInstResult HandleEq(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 不等比较 */
    EIrInstResult HandleNe(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 大于（有符号） */
    EIrInstResult HandleGt(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 大于（无符号） */
    EIrInstResult HandleGtUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 大于等于（有符号） */
    EIrInstResult HandleGe(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 大于等于（无符号） */
    EIrInstResult HandleGeUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 小于（有符号） */
    EIrInstResult HandleLt(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 小于（无符号） */
    EIrInstResult HandleLtUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 小于等于（有符号） */
    EIrInstResult HandleLe(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 小于等于（无符号） */
    EIrInstResult HandleLeUn(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 类型转换指令处理器 =====
    /** 转换为 I4 */
    EIrInstResult HandleConvI4(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换为 I8 */
    EIrInstResult HandleConvI8(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换为 R4 */
    EIrInstResult HandleConvR4(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换为 R8 */
    EIrInstResult HandleConvR8(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换为 Ptr */
    EIrInstResult HandleConvPtr(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换 I4（溢出检查） */
    EIrInstResult HandleConvOvfI4(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 转换 I8（溢出检查） */
    EIrInstResult HandleConvOvfI8(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 变量读写指令处理器 =====
    /** 载入局部变量 */
    EIrInstResult HandleLdLoc(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储局部变量 */
    EIrInstResult HandleStLoc(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入参数 */
    EIrInstResult HandleLdArg(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储参数 */
    EIrInstResult HandleStArg(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入静态字段 */
    EIrInstResult HandleLdStaticField(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储静态字段 */
    EIrInstResult HandleStStaticField(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 对象操作指令处理器 =====
    /** 创建对象 */
    EIrInstResult HandleNewObj(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入实例字段 */
    EIrInstResult HandleLdFld(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储实例字段 */
    EIrInstResult HandleStFld(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入静态字段（兼容） */
    EIrInstResult HandleLdSFld(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储静态字段（兼容） */
    EIrInstResult HandleStSFld(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入字段地址 */
    EIrInstResult HandleLdFlda(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 初始化对象 */
    EIrInstResult HandleInitObj(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 方法调用指令处理器 =====
    /** 直接调用 */
    EIrInstResult HandleCall(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 虚函数调用 */
    EIrInstResult HandleCallVirt(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 调用构造函数（创建对象并调用 ctor） */
    EIrInstResult HandleNewObjCtor(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入函数指针 */
    EIrInstResult HandleLdFtn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入虚函数指针 */
    EIrInstResult HandleLdVirtFtn(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 调用 Unreal 反射函数（UFunction::Invoke） */
    EIrInstResult HandleUeCall(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** Spawn Unreal 对象 */
    EIrInstResult HandleUeSpawn(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 控制流指令处理器 =====
    /** 无条件跳转 */
    EIrInstResult HandleBr(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget);
    /** 非零跳转 */
    EIrInstResult HandleBrTrue(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget);
    /** 零跳转 */
    EIrInstResult HandleBrFalse(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget);
    /** switch 跳转 */
    EIrInstResult HandleSwitch(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget);
    /** 返回 */
    EIrInstResult HandleRet(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 空操作 */
    EIrInstResult HandleNop(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 类型操作指令处理器 =====
    /** 类型检查（isinst） */
    EIrInstResult HandleIsInst(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 类型转换（castclass） */
    EIrInstResult HandleCastClass(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 装箱 */
    EIrInstResult HandleBox(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 拆箱 */
    EIrInstResult HandleUnbox(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 获取类型大小 */
    EIrInstResult HandleSizeof(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 数组操作指令处理器 =====
    /** 创建数组 */
    EIrInstResult HandleNewArr(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入数组元素 */
    EIrInstResult HandleLdElem(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储数组元素 */
    EIrInstResult HandleStElem(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 获取数组长度 */
    EIrInstResult HandleLdLen(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入数组元素地址 */
    EIrInstResult HandleLdElemAddr(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 间接访问指令处理器 =====
    /** 间接载入 */
    EIrInstResult HandleLdInd(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 间接存储 */
    EIrInstResult HandleStInd(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 载入值类型 */
    EIrInstResult HandleLdObj(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 存储值类型 */
    EIrInstResult HandleStObj(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 复制值类型 */
    EIrInstResult HandleCopyObj(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== 异常处理指令处理器 =====
    /** 抛出异常 */
    EIrInstResult HandleThrow(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 离开受保护区域 */
    EIrInstResult HandleLeave(const FIrpInstruction& Inst, FIrStackFrame& Frame, int32_t& OutBranchTarget);
    /** 结束 finally */
    EIrInstResult HandleEndFinally(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 开始 catch 块 */
    EIrInstResult HandleBeginCatch(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 结束 catch 块 */
    EIrInstResult HandleEndCatch(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 重新抛出当前异常（保留原始调用栈） */
    EIrInstResult HandleRethrow(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    // ===== Unreal 特有指令处理器 =====
    /** 获取反射属性值 */
    EIrInstResult HandleUeGetReflected(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 设置反射属性值 */
    EIrInstResult HandleUeSetReflected(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 绑定委托 */
    EIrInstResult HandleUeBindDelegate(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** TArray::Add */
    EIrInstResult HandleUeTArrayAdd(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** TArray::Remove */
    EIrInstResult HandleUeTArrayRemove(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** TArray::Num */
    EIrInstResult HandleUeTArrayNum(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** TSharedPtr::Get */
    EIrInstResult HandleUeSharedPtrGet(const FIrpInstruction& Inst, FIrStackFrame& Frame);

private:
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 调用分派器 */
    FIrCallDispatcher* CallDispatcher;
    /** 解释器实例（用于异常状态访问） */
    class FIrInterpreter* Interpreter;
    /** 当前指令 IP（由 ExecuteInner 每次分发前更新） */
    uint32_t CurrentIp;
    /** 当前方法定义（由 ExecuteInner 设置，用于 HandleLeave 检查 finally 边界） */
    const struct FIrMethodDef* CurrentMethodDef;
};
