#pragma once

#include "CoreMinimal.h"
#include "IrRuntimeTypes.h"

/**
 * IR 解释执行引擎
 * 解释执行寄存器 IR 指令序列
 * 参考 HybridCLR 的 Interpreter 和 il2cpp 的 vm::Interpreter
 */
class IR2CPPRUNTIME_API FIrInterpreter
{
public:
    /** 构造函数 */
    FIrInterpreter();
    /** 析构函数 */
    ~FIrInterpreter();

    /** 设置类型注册表引用 */
    void SetTypeRegistry(class FIrTypeRegistry* InRegistry);

    /** 设置 IR 代码段数据 */
    void SetIrCodeSection(const TArray<uint8>* InIrCodeSection);

    /** 设置反序列化器引用（用于按需解码方法体） */
    void SetDeserializer(class FIrDeserializer* InDeserializer);

    /** 设置 AOT 桥接层引用 */
    void SetCallBridge(class FIrCallBridge* InCallBridge);

    /** 设置内存管理器引用 */
    void SetMemoryManager(class FIrMemoryManager* InMemoryManager);

    /** 执行指定方法 */
    bool Execute(int32_t MethodDefIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 获取解释执行错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 解码并执行方法体 */
    bool ExecuteMethod(const struct FIrRuntimeMethodInfo& MethodInfo, FIrStackFrame& Frame);

    /** 执行单条指令 */
    bool ExecuteInstruction(const uint8* CodePtr, int32_t CodeSize, FIrStackFrame& Frame, int32_t& OutConsumedBytes);

    /** 解码 IR 指令（从字节流中解码一条指令） */
    bool DecodeInstruction(const uint8* Data, int32_t DataSize, struct FIrpInstruction& OutInst, int32_t& OutConsumedBytes) const;

    /** 执行常量载入指令 */
    void ExecuteLdc(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行算术指令 */
    void ExecuteArithmetic(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行比较指令 */
    void ExecuteComparison(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行转换指令 */
    void ExecuteConversion(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行变量读写指令 */
    void ExecuteVarAccess(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行对象操作指令 */
    void ExecuteObjectOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行方法调用指令 */
    bool ExecuteCall(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行控制流指令 */
    bool ExecuteControlFlow(const FIrpInstruction& Inst, FIrStackFrame& Frame, bool& bOutJumped);
    /** 执行类型操作指令 */
    void ExecuteTypeOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行数组操作指令 */
    void ExecuteArrayOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行间接访问指令 */
    void ExecuteIndirectOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行异常处理指令 */
    bool ExecuteExceptionOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);
    /** 执行 Unreal 特有指令 */
    void ExecuteUnrealOp(const FIrpInstruction& Inst, FIrStackFrame& Frame);

    /** 调用 AOT 原生方法 */
    bool CallAotMethod(const FIrRuntimeMethodInfo& MethodInfo, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 创建新对象 */
    FIrRuntimeValue CreateObject(int32_t TypeDefIndex);

    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** IR 代码段数据引用 */
    const TArray<uint8>* IrCodeSection;
    /** 反序列化器引用 */
    FIrDeserializer* Deserializer;
    /** AOT 桥接层引用 */
    FIrCallBridge* CallBridge;
    /** 内存管理器引用 */
    FIrMemoryManager* MemoryManager;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 最大调用深度限制 */
    static constexpr int32_t MAX_CALL_DEPTH = 256;
    /** 当前调用深度 */
    int32_t CurrentCallDepth;
};
