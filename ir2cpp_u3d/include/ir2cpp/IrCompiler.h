#pragma once

#include "IrPlatform.h"
#include "IrMetadata.h"

namespace ir2cpp
{

    /** PE/CLI 元数据解析器前向声明 */
    class FPeMetadataParser;

    /** IL 解析器前向声明 */
    class FIlParser;

    /** IL→IR 转换器前向声明 */
    class FIlToIrConverter;

    /** IR 优化器前向声明 */
    class FIrOptimizer;

    /** 签名解析器前向声明 */
    class FSignatureParser;

    /** 程序集解析器前向声明 */
    class FAssemblyResolver;

    /**
     * ir2cpp 编译器主入口
     * 整合 PE/CLI 解析器、IL 解析器、IL→IR 转换器、IR 优化器、序列化器和打包器
     * 完整编译管线：C# DLL → .ir.dll
     */
    class FIrCompiler
    {
    public:
        FIrCompiler();
        ~FIrCompiler();

        /** 编译选项 */
        struct FCompileOptions
        {
            FString InputDllPath;       // 输入 C# DLL 文件路径
            FString OutputIrDllPath;    // 输出 .ir.dll 文件路径
            TArray<FString> SearchPaths; // 程序集搜索路径列表
            FString AotDllPath;         // AOT 参考DLL路径（DHE模式下用于差分比对）
            bool bEnableOptimization;   // 是否启用 IR 优化
            bool bDheMode;             // 是否为 DHE 差分混合执行模式
            uint64_t AotSignatureHash;  // AOT 签名哈希（DHE 模式下使用）
            bool bVerbose;             // 是否输出详细日志

            /** 默认构造函数 */
            FCompileOptions()
                : bEnableOptimization(true)
                , bDheMode(false)
                , AotSignatureHash(0)
                , bVerbose(false)
            {
            }
        };

        /** 编译结果统计 */
        struct FCompileStats
        {
            int32_t TypeCount;          // 类型数量 
            int32_t MethodCount;        // 方法数量 
            int32_t FieldCount;         // 字段数量 
            int32_t IrInstructionCount; // IR 指令总数 
            int32_t AotMethodCount;     // AOT 方法引用数量 
            int32_t OptimizedCount;     // 优化掉的指令数 
            int32_t StringCount;        // 字符串表条目数 
            int32_t ExHandlerCount;     // 异常处理器数量 
            uint32_t OutputFileSize;    // 输出文件大小 
            double CompileTimeMs;       // 编译耗时（毫秒）

            /** 默认构造函数 */
            FCompileStats()
                : TypeCount(0)
                , MethodCount(0)
                , FieldCount(0)
                , IrInstructionCount(0)
                , AotMethodCount(0)
                , OptimizedCount(0)
                , StringCount(0)
                , ExHandlerCount(0)
                , OutputFileSize(0)
                , CompileTimeMs(0.0)
            {
            }
        };

        /**
         * 编译 C# DLL 为 .ir.dll
         * @param Options 编译选项
         * @param OutStats 输出编译统计
         * @return true 表示编译成功
         */
        bool Compile(const FCompileOptions& Options, FCompileStats& OutStats);

        /**
         * 从内存编译 C# DLL
         * @param DllData DLL 二进制数据
         * @param Options 编译选项
         * @param OutIrDllData 输出 .ir.dll 二进制数据
         * @param OutStats 输出编译统计
         * @return true 表示编译成功
         */
        bool CompileFromMemory(const TArray<uint8_t>& DllData, const FCompileOptions& Options,
            TArray<uint8_t>& OutIrDllData, FCompileStats& OutStats);

    private:
        /**
         * 执行编译管线的核心逻辑
         * 1. 解析 PE/CLI 元数据
         * 2. 遍历所有方法，解析 IL → 转换为 IR
         * 3. 优化 IR（可选）
         * 4. 构建编译上下文
         * 5. 序列化并打包为 .ir.dll
         */
        bool CompileCore(const TArray<uint8_t>& DllData, const FCompileOptions& Options,
            TArray<uint8_t>& OutIrDllData, FCompileStats& OutStats);

        /**
         * 从 PE 元数据构建 IR 编译上下文
         * 遍历 TypeDef/MethodDef/FieldDef 表，
         * 构建 FIrpTypeDefinition/FIrpMethodDefinition/FIrpFieldDefinition
         * 使用 AssemblyResolver 解析跨程序集类型引用
         */
        bool BuildCompileContext(FPeMetadataParser& Parser, FIrpCompileContext& Context,
            const FCompileOptions& Options, FAssemblyResolver& AssemblyResolver);

        /**
         * 编译单个方法：解析 IL → 转换 IR → 优化
         */
        bool CompileMethod(FPeMetadataParser& Parser, FIlParser& IlParser,
            FIlToIrConverter& Converter, FIrOptimizer& Optimizer,
            int32_t MethodIndex, FIrpCompileContext& Context,
            const FCompileOptions& Options);

        /**
         * 执行DHE差分分析
         * 比较热更新DLL与AOT参考DLL，标记方法为替换或新增
         * - bIsDheReplaced: 方法在AOT中存在但IL体不同
         * - bIsDheAdded: 方法在AOT中不存在，是新增的
         * - 未变更的方法不会被编译为IR（运行时使用AOT版本）
         * @param HotUpdateParser 热更新DLL的PE解析器
         * @param AotParser AOT参考DLL的PE解析器
         * @param Context 编译上下文（方法定义将被标记）
         * @return true 表示差分分析成功
         */
        bool PerformDheDiffAnalysis(FPeMetadataParser& HotUpdateParser,
            FPeMetadataParser& AotParser, FIrpCompileContext& Context);

        /**
         * 计算方法签名哈希
         * 基于方法名、声明类型、参数和IL方法体生成唯一哈希值
         * @param Parser PE元数据解析器
         * @param MethodIndex 方法定义索引
         * @return 方法签名哈希值
         */
        uint64_t ComputeMethodSignatureHash(FPeMetadataParser& Parser, int32_t MethodIndex);

        /**
         * 构建方法签名键
         * 包含参数类型名称，可区分重载方法
         * 格式：Namespace.TypeName::MethodName(Type1,Type2,...)[flags=...]
         * @param Parser PE元数据解析器
         * @param MethodIndex 方法定义索引
         * @return 方法签名键字符串
         */
        FString BuildMethodSignatureKey(FPeMetadataParser& Parser, int32_t MethodIndex);

        /**
         * 解析字段签名获取字段类型索引（版本 3 新增）
         * 解析 FieldDef 的签名 Blob，将签名中的类型映射到 TypeDef 索引或核心类型索引
         * 支持基本类型（int/float 等）、值类型引用（VALUETYPE）、类类型引用（CLASS）
         * @param Parser PE元数据解析器
         * @param FieldDefIndex 字段定义索引
         * @param Context 编译上下文（用于访问 AssemblyResolver 和 SignatureParser）
         * @return 字段类型索引（>=0 为有效索引，-1 表示解析失败）
         */
        int32_t ResolveFieldTypeId(FPeMetadataParser& Parser, int32_t FieldDefIndex,
            FIrpCompileContext& Context);

        /**
         * HFA 识别算法（版本 3 新增）
         * 基于 ARM64 AAPCS64 规范识别同构浮点聚合（HFA）类型
         * 规则：
         *   1. 必须是值类型（struct）且非枚举
         *   2. 所有非静态字段必须是 float（R4）或 double（R8）
         *   3. 所有字段的浮点类型必须相同
         *   4. 字段数量 1-4
         *   5. 不允许有非浮点类型的字段（简化版，不支持嵌套 HFA）
         * @param TypeDef 类型定义
         * @param Context 编译上下文（用于访问 FieldDefs）
         * @param OutElementType 输出 HFA 元素类型（None/Float/Double）
         * @param OutElementCount 输出 HFA 元素数量（1-4，0 表示非 HFA）
         * @return true 表示该类型为 HFA
         */
        bool ClassifyHfa(const FIrpTypeDefinition& TypeDef,
            const FIrpCompileContext& Context,
            EIrpHfaElementType& OutElementType,
            uint8_t& OutElementCount);

        /**
         * 计算字段大小和对齐要求（版本 3 新增）
         * 根据字段签名类型精确计算字段占用的字节数和对齐要求
         * 支持基本类型（int/float 等）、值类型（递归计算）、引用类型（指针大小）
         * @param Parser PE元数据解析器
         * @param FieldDefIndex 字段定义索引
         * @param Context 编译上下文
         * @param OutSize 输出字段大小（字节）
         * @param OutAlignment 输出字段对齐要求（字节）
         * @return true 表示计算成功
         */
        bool ComputeFieldSizeAndAlignment(FPeMetadataParser& Parser, int32_t FieldDefIndex,
            const FIrpCompileContext& Context, int32_t& OutSize, int32_t& OutAlignment);

        /**
         * 计算值类型定义的实例大小和对齐要求（版本 3 新增）
         * 递归遍历值类型的所有非静态字段，累加大小并取最大对齐
         * 用于字段布局计算和 struct 参数 ABI 分类
         * @param TypeDefIndex 类型定义索引
         * @param Context 编译上下文
         * @param OutSize 输出实例大小（字节，不含对象头）
         * @param OutAlignment 输出对齐要求（字节）
         * @param Visited 已访问类型索引集合（防止循环引用导致无限递归）
         * @return true 表示计算成功
         */
        bool ComputeValueTypeSizeAndAlignment(int32_t TypeDefIndex,
            const FIrpCompileContext& Context, int32_t& OutSize, int32_t& OutAlignment,
            TSet<int32_t>& Visited);

        /**
         * 计算所有类型的实例大小和对齐要求（版本 3 新增）
         * 遍历所有类型定义，根据字段布局精确计算实例大小
         * 在字段签名解析完成后调用，用于修正 TypeDef.InstanceSize
         * @param Context 编译上下文
         */
        void ComputeAllTypeSizes(FIrpCompileContext& Context);

        /** 日志输出 */
        void Log(const FString& Message) const;

        bool bVerbose_;
    };

} // namespace ir2cpp
