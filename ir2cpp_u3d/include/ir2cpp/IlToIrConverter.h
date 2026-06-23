#pragma once

#include "IrPlatform.h"
#include "IlOpcodes.h"
#include "IrOpcodes.h"
#include "IrMethod.h"
#include "IrMetadata.h"

namespace ir2cpp
{

    /** 签名类型前向声明（定义在SignatureParser.h中） */
    struct FSignatureType;

    /**
     * IL→IR 转换器
     * 将C# IL字节码转换为ir2cpp的寄存器IR指令
     * 核心转换逻辑：
     * 1. IL的栈式求值模型 → IR的寄存器模型
     * 2. IL的相对跳转偏移 → IR的指令索引/字节偏移
     * 3. IL的元数据token → IR的类型/方法索引
     */
    class FIlToIrConverter
    {
    public:
        /** 构造函数 */
        FIlToIrConverter();

        /** 析构函数 */
        ~FIlToIrConverter();

        /**
         * 将IL方法体转换为IR方法
         * @param IlBody IL方法体
         * @param MethodDef 方法定义
         * @param Context 编译上下文（用于字符串表等）
         * @param OutIrMethod 输出IR方法
         * @return true 表示转换成功
         */
        bool Convert(const FIlMethodBody& IlBody,
            const FIrpMethodDefinition& MethodDef,
            FIrpCompileContext& Context,
            FIrpMethod& OutIrMethod);

    private:
        /**
         * 虚拟寄存器分配器
         * 管理IR指令的虚拟寄存器编号分配
         */
        struct FRegAllocator
        {
            int32_t NextReg = 0;  // 下一个可分配的寄存器编号

            /** 分配一个新寄存器 */
            int32_t Alloc()
            {
                return NextReg++;
            }
        };

        /**
         * 栈项，表示IL评估栈上的一个值
         * 在转换为寄存器IR时，每个栈项对应一个虚拟寄存器
         */
        struct FStackItem
        {
            int32_t RegIndex;          // 对应的虚拟寄存器索引
            EIrpStackType StackType;   // 栈类型
        };

        /**
         * 执行IL→IR转换的核心逻辑
         * 遍历IL指令，模拟评估栈，生成寄存器IR指令
         * @param IlBody IL方法体
         * @param MethodDef 方法定义
         * @param Context 编译上下文
         * @param OutIrMethod 输出IR方法
         * @return true 表示转换成功
         */
        bool ConvertCore(const FIlMethodBody& IlBody,
            const FIrpMethodDefinition& MethodDef,
            FIrpCompileContext& Context,
            FIrpMethod& OutIrMethod);

        /**
         * 将IL操作码映射为IR操作码
         * @param IlOp IL操作码
         * @return 对应的IR操作码
         */
        EIrpOpcode MapIlToIrOpcode(EIlOpcode IlOp);

        /**
         * 解析元数据token获取类型/方法索引
         * 增强版：返回结构化的解析结果，包含类别和附加元数据
         * @param Token 元数据token
         * @param Context 编译上下文
         * @return 解析结果结构
         */
        FTokenResolveResult ResolveTokenEx(uint32_t Token, FIrpCompileContext& Context);

        /**
         * 解析元数据token获取类型/方法索引（兼容版）
         * 内部调用ResolveTokenEx，将结果转换为int32_t索引
         * @param Token 元数据token
         * @param Context 编译上下文
         * @return 类型或方法索引
         */
        int32_t ResolveToken(uint32_t Token, FIrpCompileContext& Context);

        /**
         * 将签名类型解析为编译上下文中的类型索引
         * 处理CLASS/VALUETYPE（TypeDef/TypeRef标签）、基本类型、泛型实例化等
         * 无法解析的类型返回-1，由运行时处理
         * @param SigType 签名类型
         * @param Context 编译上下文
         * @return 类型索引，-1表示未解析
         */
        int32_t ResolveSignatureTypeToTypeIndex(const FSignatureType& SigType,
            FIrpCompileContext& Context);

        /**
         * 将IL分支偏移映射为IR指令索引
         * @param IlOffset IL偏移
         * @param IlToIrIndex IL偏移→IR索引映射表
         * @return IR指令索引
         */
        int32_t MapBranchTarget(int32_t IlOffset, const TMap<int32_t, int32_t>& IlToIrIndex);

        /**
         * 弹出评估栈顶项
         * @param Stack 评估栈
         * @return 栈顶项
         */
        FStackItem PopStack(TArray<FStackItem>& Stack);

        /**
         * 压入评估栈
         * @param Stack 评估栈
         * @param RegIndex 虚拟寄存器索引
         * @param Type 栈类型
         */
        void PushStack(TArray<FStackItem>& Stack, int32_t RegIndex, EIrpStackType Type);

        /**
         * 生成IR指令
         * @param OutInstructions 输出指令列表
         * @param Op 操作码
         * @param ResultType 结果类型
         * @param Operands 操作数列表
         * @return 生成的指令索引
         */
        int32_t EmitIr(TArray<FIrpInstruction>& OutInstructions,
            EIrpOpcode Op, EIrpStackType ResultType,
            const TArray<int32_t>& Operands = {});

        /**
         * 生成带整数常量的IR指令
         * @param OutInstructions 输出指令列表
         * @param Op 操作码
         * @param ResultType 结果类型
         * @param IntConst 整数常量值
         * @param Operands 操作数列表
         * @return 生成的指令索引
         */
        int32_t EmitIrConst(TArray<FIrpInstruction>& OutInstructions,
            EIrpOpcode Op, EIrpStackType ResultType,
            int64_t IntConst, const TArray<int32_t>& Operands = {});

        /**
         * 生成带浮点常量的IR指令
         * @param OutInstructions 输出指令列表
         * @param Op 操作码
         * @param ResultType 结果类型
         * @param FloatConst 浮点常量值
         * @param Operands 操作数列表
         * @return 生成的指令索引
         */
        int32_t EmitIrFloat(TArray<FIrpInstruction>& OutInstructions,
            EIrpOpcode Op, EIrpStackType ResultType,
            double FloatConst, const TArray<int32_t>& Operands = {});

        /**
         * 转换IL异常处理子句为IR异常处理器
         * @param IlHandlers IL异常处理子句列表
         * @param IlToIrIndex IL偏移→IR索引映射表
         * @param OutExHandlers 输出IR异常处理器列表
         */
        void ConvertExceptionHandlers(const TArray<FIlExceptionHandler>& IlHandlers,
            const TMap<int32_t, int32_t>& IlToIrIndex,
            TArray<FIrpExHandler>& OutExHandlers);
    };

} // namespace ir2cpp
