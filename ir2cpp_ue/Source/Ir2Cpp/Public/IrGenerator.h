#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "IrStackType.h"
#include "IrOpcodes.h"

/**
 * 循环上下文，用于跟踪 break/continue 的目标标签
 * 修复 P0-5：Break/Continue 需要循环上下文栈来支持嵌套循环
 */
struct FIrLoopContext
{
    /** 循环条件标签（continue 目标，已确定的指令索引）
     *  对于 for 循环，这是 update 语句的起始位置
     *  对于 while/do-while 循环，这是条件判断的位置
     *  如果为 -1，表示待回填（for 循环中 update 在循环体之后） */
    int32_t CondLabel = -1;
    /** 循环结束标签（break 目标，循环结束后才确定） */
    int32_t EndLabel = -1;
    /** 待回填的 Break 指令索引列表（EndLabel 确定后回填） */
    TArray<int32_t> BreakInstIndices;
    /** 待回填的 Continue 指令索引列表（CondLabel 确定后回填，用于 for 循环） */
    TArray<int32_t> ContinueInstIndices;
};

/**
 * IR 生成上下文，持有生成过程中的状态 
 */
struct FIrGenerationContext
{
    /** 当前方法的栈深度 */
    int32_t StackDepth = 0;
    /** 最大栈深度 */
    int32_t MaxStackDepth = 0;
    /** 栈类型追踪数组（模拟 IL 评估栈） */
    TArray<EIrpStackType> StackTypes;
    /** 当前局部变量数 */
    int32_t LocalCount = 0;
    /** 当前参数数 */
    int32_t ParamCount = 0;
    /** 当前虚拟寄存器数 */
    int32_t RegCount = 0;
    /** 字符串常量表（编译期） */
    TArray<FString> StringConstants;
    /** 类型引用表 */
    TArray<int32_t> TypeReferences;
    /** 方法引用表 */
    TArray<int32_t> MethodReferences;
    /** 字段引用表 */
    TArray<int32_t> FieldReferences;
    /** 循环上下文栈（用于 break/continue 目标回填） */
    TArray<FIrLoopContext> LoopContextStack;
};

/**
 * 栈式 IR 生成器
 * 将 AST 语义翻译为栈式 IR
 * 参考 il2cpp MethodGenerator，含栈类型追踪 
 */
class IR2CPP_API FIrGenerator
{
public:
    FIrGenerator();
    ~FIrGenerator();

    /** 设置全局类型定义表（含字符串表引用，用于解析 NameStringRef） */
    void SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs, const TArray<FString>& InStringTable);
    /** 设置全局方法定义表（含字符串表引用，用于解析 NameStringRef） */
    void SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs, const TArray<FString>& InStringTable);
    /** 设置全局字段定义表（含字符串表引用，用于解析 NameStringRef） */
    void SetFieldDefs(const TArray<FIrpFieldDefinition>& InFieldDefs, const TArray<FString>& InStringTable);

    /** 为指定方法生成栈式 IR */
    bool GenerateMethod(const struct FAstMethodInfo& MethodInfo,
                        const FString& ClassName,
                        FIrpMethod& OutMethod);

    /** 为指定类型生成所有方法的栈式 IR */
    bool GenerateTypeMethods(const struct FAstClassInfo& ClassInfo,
                             TArray<FIrpMethod>& OutMethods);

    /** 获取生成错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 生成表达式 IR（递归下降） */
    void GenerateExpression(const struct FAstStatementInfo& Expr, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成语句 IR */
    void GenerateStatement(const struct FAstStatementInfo& Stmt, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成控制流 IR（if/for/while/switch） */
    void GenerateControlFlow(const struct FAstStatementInfo& Stmt, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成方法调用 IR */
    void GenerateCall(const struct FAstStatementInfo& CallExpr, bool bIsVirtual, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成对象创建 IR */
    void GenerateNewObject(const struct FAstStatementInfo& NewExpr, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成字段访问 IR */
    void GenerateFieldAccess(const struct FAstStatementInfo& FieldExpr, bool bIsStore, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成算术运算 IR */
    void GenerateArithmetic(const FString& Op, EIrpStackType LeftType, EIrpStackType RightType, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成比较运算 IR */
    void GenerateComparison(const FString& Op, EIrpStackType LeftType, EIrpStackType RightType, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成类型转换 IR */
    void GenerateConversion(EIrpStackType FromType, EIrpStackType ToType, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 生成异常处理 IR */
    void GenerateExceptionHandling(const struct FAstStatementInfo& TryStmt, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);

    /** 发射一条 IR 指令 */
    void Emit(EIrpOpcode Opcode, FIrGenerationContext& Ctx, FIrpMethod& OutMethod,
              int32_t Operand0 = 0, int32_t Operand1 = 0, int32_t Operand2 = 0, int32_t Operand3 = 0);
    /** 发射整数常量载入指令 */
    void EmitLdcI4(int32_t Value, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 发射浮点常量载入指令 */
    void EmitLdcR4(float Value, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);
    /** 发射双精度浮点常量载入指令 */
    void EmitLdcR8(double Value, FIrGenerationContext& Ctx, FIrpMethod& OutMethod);

    /** 推入栈类型 */
    void PushStackType(EIrpStackType Type, FIrGenerationContext& Ctx);
    /** 弹出栈类型 */
    EIrpStackType PopStackType(FIrGenerationContext& Ctx);
    /** 查看栈顶类型 */
    EIrpStackType PeekStackType(FIrGenerationContext& Ctx) const;

    /** 解析 C++ 类型名为栈类型 */
    EIrpStackType ResolveStackType(const FString& CppType) const;
    /** 解析方法引用索引 */
    int32_t ResolveMethodRef(const FString& MethodName);
    /** 解析类型引用索引 */
    int32_t ResolveTypeRef(const FString& TypeName);
    /** 解析字段引用索引 */
    int32_t ResolveFieldRef(const FString& FieldName);

    /** 类型定义表 */
    const TArray<FIrpTypeDefinition>* TypeDefs = nullptr;
    /** 方法定义表 */
    const TArray<FIrpMethodDefinition>* MethodDefs = nullptr;
    /** 字段定义表 */
    const TArray<FIrpFieldDefinition>* FieldDefs = nullptr;
    /** 全局字符串表引用（用于解析 NameStringRef 为实际名称） */
    const TArray<FString>* StringTable = nullptr;
    /** 错误信息列表 */
    TArray<FString> Errors;

    /** 方法名到定义索引的缓存映射 */
    TMap<FString, int32_t> MethodNameCache;
    /** 类型名到定义索引的缓存映射 */
    TMap<FString, int32_t> TypeNameCache;
    /** 字段名到定义索引的缓存映射 */
    TMap<FString, int32_t> FieldNameCache;

    /** 构建方法名缓存（在 SetMethodDefs 时调用） */
    void BuildMethodNameCache();
    /** 构建类型名缓存（在 SetTypeDefs 时调用） */
    void BuildTypeNameCache();
    /** 构建字段名缓存（在 SetFieldDefs 时调用） */
    void BuildFieldNameCache();

    /** 通过字符串表索引解析实际字符串（NameStringRef 为 -1 时返回空串） */
    FString ResolveStringRef(int32_t NameStringRef) const;
};
