#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"
#include "IrMethod.h"
#include "IrOpcodes.h"

/**
 * 跨域调用方向枚举（编译器端）
 * 与运行时端 EIrCallDirection 保持同步
 */
enum class EIrAnalyzerCallDirection : uint8_t
{
    AotToHotUpdate = 0,       // AOT代码调用热更新方法 
    HotUpdateToAot = 1,       // 热更新代码调用AOT方法 
    HotUpdateToHotUpdate = 2, // 热更新代码间调用（同域优化） 
};

/**
 * Wrapper类型枚举（编译器端）
 * 与运行时端 EIrWrapperType 保持同步
 */
enum class EIrAnalyzerWrapperType : uint8_t
{
    DirectCall = 0,  // 直接调用（同调用约定，无需转换） 
    BoxThunk = 1,    // 装箱thunk（值类型→引用类型） 
    UnboxThunk = 2,  // 拆箱thunk（引用类型→值类型） 
    AdapterCall = 3, // 适配器调用（调用约定不同） 
};

/**
 * 跨域调用点信息
 * 记录一个跨域调用位置的完整信息
 */
struct FIrCrossDomainCallSite
{
    /** 调用者方法索引 */
    int32_t CallerMethodIndex = -1;
    /** 被调用方法索引 */
    int32_t CalleeMethodIndex = -1;
    /** 调用方向 */
    EIrAnalyzerCallDirection Direction = EIrAnalyzerCallDirection::AotToHotUpdate;
    /** 推断的wrapper类型 */
    EIrAnalyzerWrapperType WrapperType = EIrAnalyzerWrapperType::DirectCall;
    /** 调用指令在IR中的偏移 */
    int32_t CallInstructionOffset = -1;
    /** 是否需要装箱 */
    bool bNeedsBoxing = false;
    /** 是否需要拆箱 */
    bool bNeedsUnboxing = false;
    /** 需要装箱的参数索引列表 */
    TArray<int32_t> BoxedParamIndices;
};

/**
 * Wrapper请求信息
 * 描述运行时需要生成的wrapper的完整信息
 */
struct FIrWrapperRequest
{
    /** 目标方法索引 */
    int32_t MethodIndex = -1;
    /** 调用方向 */
    EIrAnalyzerCallDirection Direction = EIrAnalyzerCallDirection::AotToHotUpdate;
    /** wrapper类型 */
    EIrAnalyzerWrapperType WrapperType = EIrAnalyzerWrapperType::DirectCall;
    /** 方法名（序列化用） */
    FString MethodName;
    /** 参数数量 */
    int32_t ParamCount = 0;
    /** 是否有返回值 */
    bool bHasReturn = false;
    /** 返回值是否为值类型 */
    bool bIsValueTypeReturn = false;
    /** 是否需要装箱 */
    bool bNeedsBoxing = false;
    /** 需要装箱的参数索引列表 */
    TArray<int32_t> BoxedParamIndices;
};

/**
 * 装箱/拆箱调用点信息
 * 记录需要装箱或拆箱的调用位置
 */
struct FIrBoxingSite
{
    /** 调用者方法索引 */
    int32_t MethodIndex = -1;
    /** 指令偏移 */
    int32_t InstructionOffset = -1;
    /** 值类型索引 */
    int32_t ValueTypeIndex = -1;
    /** 是否为装箱（true=装箱，false=拆箱） */
    bool bIsBox = false;
};

/**
 * 跨域调用分析器
 * 在编译期分析所有跨域调用，生成wrapper请求列表
 * 参考 HybridCLR 的跨域调用分析与wrapper生成机制
 */
class IR2CPP_API FIrCrossDomainCallAnalyzer
{
public:
    /** 构造跨域调用分析器 */
    FIrCrossDomainCallAnalyzer();
    /** 析构跨域调用分析器 */
    ~FIrCrossDomainCallAnalyzer();

    /**
     * 设置全局类型定义表
     * @param InTypeDefs 类型定义数组
     */
    void SetTypeDefs(const TArray<FIrpTypeDefinition>* InTypeDefs);

    /**
     * 设置全局方法定义表
     * @param InMethodDefs 方法定义数组
     */
    void SetMethodDefs(const TArray<FIrpMethodDefinition>* InMethodDefs);

    /**
     * 设置全局IR方法体表
     * @param InIrMethods IR方法体数组
     */
    void SetIrMethods(const TArray<FIrpMethod>* InIrMethods);

    /**
     * 设置字符串表（用于方法名解析）
     * @param InStringTable 字符串数组
     */
    void SetStringTable(const TArray<FString>* InStringTable);

    /**
     * 分析所有跨域调用
     * 遍历所有方法体，识别跨域调用点，推断wrapper类型
     * @param Methods 方法定义数组
     * @return 分析是否成功
     */
    bool AnalyzeCrossDomainCalls(const TArray<FIrpMethodDefinition>& Methods);

    /**
     * 分类调用方向
     * 根据调用者和被调用者的方法属性判断调用方向
     * @param CallerMethodId 调用者方法索引
     * @param CalleeMethodId 被调用方法索引
     * @return 调用方向
     */
    EIrAnalyzerCallDirection ClassifyCallDirection(int32_t CallerMethodId, int32_t CalleeMethodId) const;

    /**
     * 收集需要装箱/拆箱的调用点
     * @return 装箱/拆箱调用点列表
     */
    const TArray<FIrBoxingSite>& CollectBoxingSites() const;

    /**
     * 生成wrapper请求列表
     * @return wrapper请求列表
     */
    const TArray<FIrWrapperRequest>& GenerateWrapperRequestList() const;

    /**
     * 序列化wrapper请求
     * 将wrapper请求列表序列化为二进制数据，供运行时加载
     * @param OutData 输出的二进制数据
     * @return 序列化是否成功
     */
    bool SerializeWrapperRequests(TArray<uint8>& OutData) const;

    /** 获取所有跨域调用点 */
    const TArray<FIrCrossDomainCallSite>& GetCallSites() const;

    /** 获取分析错误信息 */
    const TArray<FString>& GetErrors() const;

    /** 清空分析结果 */
    void Clear();

private:
    /**
     * 判断方法是否为热更新方法
     * @param MethodIndex 方法索引
     * @return 是否热更新方法
     */
    bool IsHotUpdateMethod(int32_t MethodIndex) const;

    /**
     * 推断wrapper类型
     * @param CallerMethodId 调用者方法索引
     * @param CalleeMethodId 被调用方法索引
     * @return wrapper类型
     */
    EIrAnalyzerWrapperType InferWrapperType(int32_t CallerMethodId, int32_t CalleeMethodId) const;

    /**
     * 收集方法中需要装箱的参数索引
     * @param MethodIndex 方法索引
     * @return 参数索引列表
     */
    TArray<int32_t> CollectBoxedParamIndices(int32_t MethodIndex) const;

    /**
     * 判断返回值是否为值类型
     * @param MethodIndex 方法索引
     * @return 是否值类型返回
     */
    bool IsValueTypeReturn(int32_t MethodIndex) const;

    /**
     * 判断类型是否为值类型
     * @param TypeIndex 类型索引
     * @return 是否值类型
     */
    bool IsValueType(int32_t TypeIndex) const;

    /**
     * 获取方法名
     * @param MethodIndex 方法索引
     * @return 方法名
     */
    FString GetMethodName(int32_t MethodIndex) const;

    /**
     * 分析单个方法体中的跨域调用
     * @param MethodIndex 方法索引
     */
    void AnalyzeMethodBody(int32_t MethodIndex);

    /**
     * 写入int32到字节流
     * @param OutData 输出字节流
     * @param Value 值
     */
    void WriteInt32(TArray<uint8>& OutData, int32_t Value) const;

    /**
     * 写入字符串到字节流
     * @param OutData 输出字节流
     * @param Str 字符串
     */
    void WriteString(TArray<uint8>& OutData, const FString& Str) const;

    /** 类型定义表 */
    const TArray<FIrpTypeDefinition>* TypeDefs;
    /** 方法定义表 */
    const TArray<FIrpMethodDefinition>* MethodDefs;
    /** IR方法体表 */
    const TArray<FIrpMethod>* IrMethods;
    /** 字符串表 */
    const TArray<FString>* StringTable;
    /** 已分析的跨域调用点列表 */
    TArray<FIrCrossDomainCallSite> CallSites;
    /** 装箱/拆箱调用点列表 */
    TArray<FIrBoxingSite> BoxingSites;
    /** wrapper请求列表（mutable支持const方法中的惰性求值） */
    mutable TArray<FIrWrapperRequest> WrapperRequests;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
