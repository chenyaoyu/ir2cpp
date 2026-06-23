#pragma once

#include "IrPlatform.h"
#include "IrOpcodes.h"
#include "IrMethod.h"
#include "IrStackType.h"
#include "StackFrame.h"
#include "InstHandlers.h"
#include "DllFormat.h"

namespace ir2cpp_runtime
{

    /**
     * 方法注册表条目
     * 存储方法的元数据和字节码信息
     * 版本 3 新增：
     *   - ParamTypes 升级为 TArray<FIrpStackTypeInfo>，携带 TypeDefIndex 用于 struct 参数 ABI 分类
     *   - ReturnTypeSize/ReturnTypeDefIndex 用于 struct 返回值缓冲区分配
     */
    struct FIrMethodEntry
    {
        int32_t MethodDefIndex;       // 方法定义索引
        const uint8_t* MethodBody;    // 方法体字节码指针
        int32_t MethodBodySize;       // 方法体字节码大小
        int32_t LocalCount;           // 局部变量数量
        int32_t ParamCount;           // 参数数量
        int32_t RegCount;             // 虚拟寄存器数量
        EIrpStackType ReturnType;     // 返回值类型
        bool bIsAot;                  // 是否AOT方法（无IR体）
        const FIrpSerializedExHandler* ExHandlers; // 异常处理表指针（指向全局表切片，可为nullptr）
        int32_t ExHandlerCount;       // 异常处理器数量
        // 版本 3 升级：参数类型信息数组（按参数顺序，包含this指针类型），携带 TypeDefIndex 用于 struct 参数 ABI 分类
        TArray<FIrpStackTypeInfo> ParamTypes; // 参数类型信息数组，供跳板分发函数按类型从整数/浮点寄存器或栈正确提取参数
        bool bIsVarArg;               // 是否变参方法（C# params/vararg），变参方法跳板仅传递固定参数，剩余参数需通过其他机制处理
        // 版本 3 新增：返回类型大小（字节），0 表示无返回值或非 struct 返回值，>0 表示 struct 返回值大小
        int32_t ReturnTypeSize;       // 返回类型大小
        // 版本 3 新增：返回类型的类型定义索引（-1 表示非 ValueType 返回类型）
        int32_t ReturnTypeDefIndex;   // 返回类型的类型定义索引

        /** 默认构造函数 */
        FIrMethodEntry()
            : MethodDefIndex(INDEX_NONE)
            , MethodBody(nullptr)
            , MethodBodySize(0)
            , LocalCount(0)
            , ParamCount(0)
            , RegCount(0)
            , ReturnType(EIrpStackType::I4)
            , bIsAot(false)
            , ExHandlers(nullptr)
            , ExHandlerCount(0)
            , ParamTypes()
            , bIsVarArg(false)
            , ReturnTypeSize(0)
            , ReturnTypeDefIndex(INDEX_NONE)
        {
        }
    };

    /**
     * 类型注册表条目
     * 存储类型的元数据和虚表信息
     */
    struct FIrTypeEntry
    {
        int32_t TypeDefIndex;         // 类型定义索引
        int32_t InstanceSize;         // 实例大小
        int32_t VirtualMethodCount;   // 虚方法数量
        int32_t ParentTypeIndex;      // 父类型索引（-1表示无父类型，用于异常类型继承链检查）
        void* VTablePtr;              // 虚表指针
        void* InterfaceMapPtr;        // 接口映射指针
        FIrRuntimeTypeFlags Flags;    // 类型标志
        TArray<int32_t> InterfaceIndices; // 接口类型索引列表（用于异常类型接口检查）

        /** 默认构造函数 */
        FIrTypeEntry()
            : TypeDefIndex(INDEX_NONE)
            , InstanceSize(0)
            , VirtualMethodCount(0)
            , ParentTypeIndex(INDEX_NONE)
            , VTablePtr(nullptr)
            , InterfaceMapPtr(nullptr)
        {
            std::memset(&Flags, 0, sizeof(Flags));
        }
    };

    /**
     * IR 解释器
     * 核心执行引擎，负责解码和执行寄存器 IR 指令，
     * 管理调用栈和异常处理
     */
    class FIrInterpreter
    {
    public:
        /**
         * 构造函数
         * @param InMaxCallDepth 最大调用栈深度（默认1024）
         */
        explicit FIrInterpreter(int32_t InMaxCallDepth = 1024);

        /**
         * 析构函数
         */
        ~FIrInterpreter();

        /**
         * 执行方法（主执行入口）
         * @param MethodIndex 方法定义索引
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        int32_t ExecuteMethod(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult);

        /**
         * 执行单条指令
         * @param Frame 当前栈帧
         * @return 消耗的字节数（0表示分支指令，已手动设置PC）
         */
        int32_t ExecuteInstruction(FIrStackFrame& Frame);

        /**
         * 从字节流解码一条 IR 指令
         * @param Code 字节码指针
         * @param Offset 当前偏移
         * @param OutInstr 输出解码后的指令
         * @return 指令占用的字节数
         */
        int32_t DecodeInstruction(const uint8_t* Code, int32_t Offset, FIrpInstruction& OutInstr);

        /**
         * 获取当前栈帧
         * @return 当前栈帧指针
         */
        FIrStackFrame* GetCurrentFrame() const;

        /**
         * 注册方法到方法注册表
         * @param MethodIndex 方法定义索引
         * @param Entry 方法注册表条目
         */
        void RegisterMethod(int32_t MethodIndex, const FIrMethodEntry& Entry);

        /**
         * 注册类型到类型注册表
         * @param TypeIndex 类型定义索引
         * @param Entry 类型注册表条目
         */
        void RegisterType(int32_t TypeIndex, const FIrTypeEntry& Entry);

        /**
         * 查找方法注册表条目
         * @param MethodIndex 方法定义索引
         * @return 方法条目指针（未找到返回nullptr）
         */
        FIrMethodEntry* FindMethodEntry(int32_t MethodIndex);

        /**
         * 查找类型注册表条目
         * @param TypeIndex 类型定义索引
         * @return 类型条目指针（未找到返回nullptr）
         */
        FIrTypeEntry* FindTypeEntry(int32_t TypeIndex);

        /**
         * 注册字符串到字符串表
         * @param Index 字符串索引
         * @param Str 字符串内容
         */
        void RegisterString(int32_t Index, const FString& Str);

        /**
         * 查找字符串
         * @param Index 字符串索引
         * @return 字符串内容（未找到返回空字符串）
         */
        FString FindString(int32_t Index) const;

        /**
         * 全局查找字符串（静态方法，通过解释器实例访问字符串表）
         * @param Index 字符串索引
         * @return 字符串内容（未找到返回空字符串）
         */
        static FString FindStringGlobal(int32_t Index);

        /**
         * 从字节流解析方法体头部并初始化栈帧
         * @param Frame 目标栈帧
         * @param MethodBody 方法体字节码
         * @param MethodBodySize 方法体大小
         * @return 指令区起始偏移
         */
        int32_t ParseMethodBodyHeader(FIrStackFrame& Frame, const uint8_t* MethodBody, int32_t MethodBodySize);

    private:
        /**
         * 查找异常处理器
         * @param Frame 当前栈帧
         * @param ExHandlers 异常处理表
         * @param HandlerCount 处理器数量
         * @param ExTypeIndex 异常类型索引
         * @param StartFrom 开始查找的处理器索引（用于 filter 失败后跳过已尝试的处理器）
         * @return 匹配的处理器指针（未找到返回nullptr）
         */
        const FIrpSerializedExHandler* FindExceptionHandler(const FIrStackFrame& Frame,
            const FIrpSerializedExHandler* ExHandlers, int32_t HandlerCount,
            int32_t ExTypeIndex, int32_t StartFrom = 0);

        /**
         * 检查异常类型是否与 catch 类型兼容（含继承链和接口检查）
         * @param ExTypeIndex 异常对象的运行时类型索引
         * @param CatchTypeIndex catch 块声明的类型索引
         * @param Depth 递归深度，用于防止循环接口继承导致栈溢出 
         * @return true 表示类型兼容
         */
        bool IsExceptionTypeCompatible(int32_t ExTypeIndex, int32_t CatchTypeIndex, int32_t Depth = 0);

        /**
         * 从异常对象获取运行时类型索引
         * @param ExceptionObj 异常对象指针
         * @return 运行时类型索引（-1表示无法获取）
         */
        int32_t GetExceptionTypeIndex(void* ExceptionObj);

        /**
         * 查找包含指定 PC 的 finally 处理器（用于 Leave 指令跳转前先执行 finally）
         * @param ExHandlers 异常处理表
         * @param HandlerCount 处理器数量
         * @param PC 当前程序计数器
         * @return 匹配的 finally 处理器指针（未找到返回nullptr）
         */
        const FIrpSerializedExHandler* FindFinallyForPC(const FIrpSerializedExHandler* ExHandlers,
            int32_t HandlerCount, int32_t PC);

        /**
         * 根据操作码分派到对应的指令处理器
         * @param Frame 当前栈帧
         * @param Instr 当前指令
         * @return 消耗的字节数
         */
        int32_t DispatchInstruction(FIrStackFrame& Frame, const FIrpInstruction& Instr);

        /** 当前栈帧指针 */
        FIrStackFrame* CurrentFrame_;

        /** 方法注册表 */
        TMap<int32_t, FIrMethodEntry> MethodRegistry_;

        /** 类型注册表 */
        TMap<int32_t, FIrTypeEntry> TypeRegistry_;

        /** 字符串表 */
        TMap<int32_t, FString> StringTable_;

        /** 最大调用栈深度 */
        int32_t MaxCallDepth_;

        /** 当前调用深度 */
        int32_t CurrentCallDepth_;
    };

} // namespace ir2cpp_runtime
