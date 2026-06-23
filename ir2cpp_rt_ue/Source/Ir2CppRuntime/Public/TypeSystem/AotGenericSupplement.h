#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrGenericInstantiationGenerator;
class FIrMetadataContext;

/**
 * AOT 泛型补充请求结构
 * 描述运行时检测到 AOT 代码中缺失的泛型实例化补充请求
 * 参考 HybridCLR RuntimeApi::GetGenericMethod 和 GetGenericInstType 机制
 */
struct FIrGenericSupplementRequest
{
    /** 请求 ID（全局唯一，用于追踪补充请求） */
    int32_t RequestId;
    /** 泛型类型定义 ID（类型实例化时有效） */
    int32_t GenericTypeId;
    /** 泛型方法定义 ID（方法实例化时有效，-1 表示类型实例化） */
    int32_t GenericMethodId;
    /** 类型参数列表（TypeId 数组，对应类级别泛型参数） */
    TArray<int32_t> TypeArguments;
    /** 方法参数列表（TypeId 数组，对应方法级别泛型参数，可为空） */
    TArray<int32_t> MethodArguments;
    /** 是否类型实例化补充 */
    bool bIsTypeInstantiation;
    /** 是否方法实例化补充 */
    bool bIsMethodInstantiation;

    /** 默认构造函数，初始化为无效请求 */
    FIrGenericSupplementRequest()
        : RequestId(-1)
        , GenericTypeId(-1)
        , GenericMethodId(-1)
        , bIsTypeInstantiation(false)
        , bIsMethodInstantiation(false)
    {
    }
};

/**
 * AOT 泛型补充结果结构
 * 描述泛型补充请求的处理结果，包含实例化后的类型或方法 ID
 */
struct FIrGenericSupplementResult
{
    /** 对应的请求 ID */
    int32_t RequestId;
    /** 是否成功 */
    bool bSuccess;
    /** 实例化后的类型 ID（类型补充成功时有效，-1 表示无效） */
    int32_t InstantiatedTypeId;
    /** 实例化后的方法 ID（方法补充成功时有效，-1 表示无效） */
    int32_t InstantiatedMethodId;
    /** 错误信息（失败时填充） */
    FString ErrorMessage;

    /** 默认构造函数，初始化为失败结果 */
    FIrGenericSupplementResult()
        : RequestId(-1)
        , bSuccess(false)
        , InstantiatedTypeId(-1)
        , InstantiatedMethodId(-1)
    {
    }
};

/**
 * AOT 泛型补充统计信息
 * 记录泛型补充机制的整体运行情况，用于性能分析和诊断
 */
struct FIrGenericSupplementStats
{
    /** 总请求数 */
    int32_t TotalRequests;
    /** 成功补充数 */
    int32_t SuccessfulSupplements;
    /** 失败数 */
    int32_t FailedSupplements;
    /** 类型实例化数 */
    int32_t TypeInstantiations;
    /** 方法实例化数 */
    int32_t MethodInstantiations;
    /** 缓存命中数（已有实例化直接复用） */
    int32_t CachedSupplements;

    /** 默认构造函数，初始化所有计数器为零 */
    FIrGenericSupplementStats()
        : TotalRequests(0)
        , SuccessfulSupplements(0)
        , FailedSupplements(0)
        , TypeInstantiations(0)
        , MethodInstantiations(0)
        , CachedSupplements(0)
    {
    }
};

/**
 * AOT 泛型补充管理器
 * 负责 AOT 代码中缺失泛型实例化的运行时动态补充
 * 核心机制：
 *   1. 注册 AOT 泛型类型和方法定义（从 DLL 加载时注册）
 *   2. 检测缺失的泛型实例化请求
 *   3. 委托泛型实例化代码生成器生成 IR 代码
 *   4. 将补充结果注册到方法表/类型表
 * 参考 HybridCLR AOT 泛型补充机制（Il2CppCodeRegistration::genericMethodPointers 补充）
 */
class FIrAotGenericSupplement
{
public:
    /** 构造函数 */
    FIrAotGenericSupplement();
    /** 析构函数 */
    ~FIrAotGenericSupplement();

    /**
     * 初始化 AOT 泛型补充管理器
     * @param InMetadataContext 元数据上下文指针
     * @param InGenerator 泛型实例化代码生成器指针
     */
    void Initialize(FIrMetadataContext* InMetadataContext, FIrGenericInstantiationGenerator* InGenerator);

    /**
     * 设置元数据上下文
     * 在热更新管理器加载 DLL 后调用，更新管理器持有的元数据上下文指针
     * @param InMetadataContext 元数据上下文指针
     */
    void SetMetadataContext(FIrMetadataContext* InMetadataContext);

    /** 关闭管理器，释放资源 */
    void Shutdown();

    /**
     * 请求类型实例化补充
     * 当 AOT 代码中缺少某个泛型类型的实例化时调用
     * @param GenericTypeId 泛型类型定义 ID
     * @param TypeArgs 类型参数列表（TypeId 数组）
     * @return 补充结果
     */
    FIrGenericSupplementResult RequestTypeInstantiation(
        int32_t GenericTypeId,
        const TArray<int32_t>& TypeArgs);

    /**
     * 请求方法实例化补充
     * 当 AOT 代码中缺少某个泛型方法的实例化时调用
     * @param GenericMethodId 泛型方法定义 ID
     * @param TypeArgs 类型参数列表（类级别泛型参数）
     * @param MethodArgs 方法参数列表（方法级别泛型参数，可为空）
     * @return 补充结果
     */
    FIrGenericSupplementResult RequestMethodInstantiation(
        int32_t GenericMethodId,
        const TArray<int32_t>& TypeArgs,
        const TArray<int32_t>& MethodArgs);

    /**
     * 处理补充请求
     * 根据请求类型（类型实例化或方法实例化）执行相应的补充流程
     * @param Request 补充请求
     * @return 补充结果
     */
    FIrGenericSupplementResult ProcessRequest(const FIrGenericSupplementRequest& Request);

    /**
     * 查找已有实例化
     * 在已注册的泛型实例化中查找匹配的类型实例化
     * @param GenericTypeId 泛型类型定义 ID
     * @param TypeArgs 类型参数列表
     * @return 实例化后的类型 ID，未找到返回 -1
     */
    int32_t FindExistingInstantiation(int32_t GenericTypeId, const TArray<int32_t>& TypeArgs);

    /**
     * 生成实例化类型
     * 委托泛型实例化代码生成器生成实例化类型
     * @param GenericTypeId 泛型类型定义 ID
     * @param TypeArgs 类型参数列表
     * @return 实例化后的类型 ID，失败返回 -1
     */
    int32_t GenerateInstantiatedType(int32_t GenericTypeId, const TArray<int32_t>& TypeArgs);

    /**
     * 生成实例化方法
     * 委托泛型实例化代码生成器生成实例化方法
     * @param GenericMethodId 泛型方法定义 ID
     * @param TypeArgs 类型参数列表
     * @param MethodArgs 方法参数列表
     * @return 实例化后的方法 ID，失败返回 -1
     */
    int32_t GenerateInstantiatedMethod(
        int32_t GenericMethodId,
        const TArray<int32_t>& TypeArgs,
        const TArray<int32_t>& MethodArgs);

    /**
     * 注册补充结果
     * 将补充的泛型实例化记录到注册表，便于后续查找和复用
     * @param Request 原始请求
     * @param Result 补充结果
     */
    void RegisterSupplement(const FIrGenericSupplementRequest& Request, const FIrGenericSupplementResult& Result);

    /**
     * 查找已补充的实例化
     * 在补充注册表中查找匹配的泛型实例化
     * @param GenericId 泛型定义 ID（类型或方法）
     * @param TypeArgs 类型参数列表
     * @return 补充结果指针，未找到返回 nullptr
     */
    const FIrGenericSupplementResult* FindSupplement(int32_t GenericId, const TArray<int32_t>& TypeArgs) const;

    /**
     * 获取补充统计信息
     * @return 当前补充统计
     */
    FIrGenericSupplementStats GetSupplementStats() const;

    /**
     * 清除所有补充记录
     * 释放补充管理器持有的所有补充实例化资源
     */
    void ClearSupplements();

    /**
     * 验证类型参数有效性
     * 检查类型参数列表是否与泛型定义的参数数量匹配，且类型 ID 有效
     * @param GenericId 泛型定义 ID
     * @param TypeArgs 类型参数列表
     * @return true 表示参数有效
     */
    bool ValidateTypeArguments(int32_t GenericId, const TArray<int32_t>& TypeArgs);

    /**
     * 检查泛型约束
     * 验证类型参数是否满足泛型定义的约束条件
     * @param GenericId 泛型定义 ID
     * @param TypeArgs 类型参数列表
     * @param OutErrorMsg 输出错误信息（约束不满足时）
     * @return true 表示满足所有约束
     */
    bool CheckConstraints(int32_t GenericId, const TArray<int32_t>& TypeArgs, FString& OutErrorMsg);

    /**
     * 注册 AOT 泛型方法定义
     * 从 DLL 加载时调用，将 AOT 泛型方法定义注册到管理器
     * @param GenericMethodId 泛型方法定义 ID
     * @param MethodDef 方法定义指针
     * @return true 表示注册成功
     */
    bool RegisterAotGenericMethod(int32_t GenericMethodId, FIrMethodDef* MethodDef);

    /**
     * 注册 AOT 泛型类型定义
     * 从 DLL 加载时调用，将 AOT 泛型类型定义注册到管理器
     * @param GenericTypeId 泛型类型定义 ID
     * @param TypeDef 类型定义指针
     * @return true 表示注册成功
     */
    bool RegisterAotGenericType(int32_t GenericTypeId, FIrTypeDef* TypeDef);

    /**
     * 判断指定方法是否为 AOT 泛型方法
     * @param MethodId 方法定义 ID
     * @return true 表示是 AOT 泛型方法
     */
    bool IsAotGenericMethod(int32_t MethodId) const;

    /**
     * 判断指定类型是否为 AOT 泛型类型
     * @param TypeId 类型定义 ID
     * @return true 表示是 AOT 泛型类型
     */
    bool IsAotGenericType(int32_t TypeId) const;

    /**
     * 获取 AOT 泛型方法定义
     * @param MethodId 方法定义 ID
     * @return 方法定义指针，未注册返回 nullptr
     */
    FIrMethodDef* GetAotGenericMethodDef(int32_t MethodId) const;

    /**
     * 获取 AOT 泛型类型定义
     * @param TypeId 类型定义 ID
     * @return 类型定义指针，未注册返回 nullptr
     */
    FIrTypeDef* GetAotGenericTypeDef(int32_t TypeId) const;

    /**
     * 查找补充的类型定义
     * 优先在补充类型表查找，再回退到主类型表
     * @param TypeId 类型定义 ID
     * @return 类型定义指针，未找到返回 nullptr
     */
    FIrTypeDef* FindSupplementTypeDef(int32_t TypeId) const;

private:
    /**
     * 生成补充请求的唯一键
     * 用于补充注册表的键值查找
     * @param GenericId 泛型定义 ID
     * @param TypeArgs 类型参数列表
     * @param MethodArgs 方法参数列表（方法实例化时使用）
     * @return 唯一键字符串
     */
    FString MakeSupplementKey(
        int32_t GenericId,
        const TArray<int32_t>& TypeArgs,
        const TArray<int32_t>& MethodArgs) const;

    /**
     * 分配下一个请求 ID
     * @return 新的请求 ID
     */
    int32_t AllocateRequestId();

    /**
     * 分配下一个实例化类型 ID
     * @return 新的类型 ID
     */
    int32_t AllocateInstantiatedTypeId();

    /**
     * 分配下一个实例化方法 ID
     * @return 新的方法 ID
     */
    int32_t AllocateInstantiatedMethodId();

    /** 元数据上下文指针 */
    FIrMetadataContext* MetadataContext;
    /** 泛型实例化代码生成器指针 */
    FIrGenericInstantiationGenerator* InstantiationGenerator;
    /** AOT 泛型方法定义注册表（方法 ID → 方法定义指针） */
    TMap<int32_t, FIrMethodDef*> AotGenericMethodRegistry;
    /** AOT 泛型类型定义注册表（类型 ID → 类型定义指针） */
    TMap<int32_t, FIrTypeDef*> AotGenericTypeRegistry;
    /** 补充的类型定义表（高位段 TypeId → 类型定义指针，避免扩展主 TypeDefs 数组导致内存膨胀） */
    TMap<int32_t, FIrTypeDef*> SupplementTypeDefs;
    /** 补充结果注册表（唯一键 → 补充结果） */
    TMap<FString, FIrGenericSupplementResult> SupplementRegistry;
    /** 补充统计信息 */
    mutable FIrGenericSupplementStats Stats;
    /** 下一个请求 ID（原子递增） */
    int32_t NextRequestId;
    /** 下一个实例化类型 ID（从高位段分配，避免与 AOT 类型 ID 冲突） */
    int32_t NextInstantiatedTypeId;
    /** 下一个实例化方法 ID（从高位段分配，避免与 AOT 方法 ID 冲突） */
    int32_t NextInstantiatedMethodId;
    /** 线程安全锁 */
    mutable FCriticalSection SupplementLock;
};
