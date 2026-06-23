#include "TypeSystem/AotGenericSupplement.h"
#include "TypeSystem/GenericInstantiationGenerator.h"
#include "Reflection/IrReflection.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 构造函数
 */
FIrAotGenericSupplement::FIrAotGenericSupplement()
    : MetadataContext(nullptr)
    , InstantiationGenerator(nullptr)
    , NextRequestId(1)
    , NextInstantiatedTypeId(1000000)
    , NextInstantiatedMethodId(1000000)
{
}

/**
 * 析构函数
 */
FIrAotGenericSupplement::~FIrAotGenericSupplement()
{
    Shutdown();
}

/**
 * 初始化 AOT 泛型补充管理器
 * @param InMetadataContext 元数据上下文指针
 * @param InGenerator 泛型实例化代码生成器指针
 */
void FIrAotGenericSupplement::Initialize(FIrMetadataContext* InMetadataContext, FIrGenericInstantiationGenerator* InGenerator)
{
    FIrScopeLock Lock(SupplementLock);
    MetadataContext = InMetadataContext;
    InstantiationGenerator = InGenerator;
}

/**
 * 设置元数据上下文
 * 在热更新管理器加载 DLL 后调用，更新管理器持有的元数据上下文指针
 * @param InMetadataContext 元数据上下文指针
 */
void FIrAotGenericSupplement::SetMetadataContext(FIrMetadataContext* InMetadataContext)
{
    FIrScopeLock Lock(SupplementLock);
    MetadataContext = InMetadataContext;
}

/** 关闭管理器，释放资源 */
void FIrAotGenericSupplement::Shutdown()
{
    ClearSupplements();
    FIrScopeLock Lock(SupplementLock);
    MetadataContext = nullptr;
    InstantiationGenerator = nullptr;
    AotGenericMethodRegistry.Empty();
    AotGenericTypeRegistry.Empty();
    SupplementTypeDefs.Empty();
}

/**
 * 请求类型实例化补充
 * 当 AOT 代码中缺少某个泛型类型的实例化时调用
 * @param GenericTypeId 泛型类型定义 ID
 * @param TypeArgs 类型参数列表（TypeId 数组）
 * @return 补充结果
 */
FIrGenericSupplementResult FIrAotGenericSupplement::RequestTypeInstantiation(
    int32_t GenericTypeId,
    const TArray<int32_t>& TypeArgs)
{
    FIrGenericSupplementRequest Request;
    Request.RequestId = AllocateRequestId();
    Request.GenericTypeId = GenericTypeId;
    Request.GenericMethodId = -1;
    Request.TypeArguments = TypeArgs;
    Request.bIsTypeInstantiation = true;
    Request.bIsMethodInstantiation = false;

    return ProcessRequest(Request);
}

/**
 * 请求方法实例化补充
 * 当 AOT 代码中缺少某个泛型方法的实例化时调用
 * @param GenericMethodId 泛型方法定义 ID
 * @param TypeArgs 类型参数列表（类级别泛型参数）
 * @param MethodArgs 方法参数列表（方法级别泛型参数，可为空）
 * @return 补充结果
 */
FIrGenericSupplementResult FIrAotGenericSupplement::RequestMethodInstantiation(
    int32_t GenericMethodId,
    const TArray<int32_t>& TypeArgs,
    const TArray<int32_t>& MethodArgs)
{
    FIrGenericSupplementRequest Request;
    Request.RequestId = AllocateRequestId();
    Request.GenericTypeId = -1;
    Request.GenericMethodId = GenericMethodId;
    Request.TypeArguments = TypeArgs;
    Request.MethodArguments = MethodArgs;
    Request.bIsTypeInstantiation = false;
    Request.bIsMethodInstantiation = true;

    return ProcessRequest(Request);
}

/**
 * 处理补充请求
 * 根据请求类型（类型实例化或方法实例化）执行相应的补充流程
 * @param Request 补充请求
 * @return 补充结果
 */
FIrGenericSupplementResult FIrAotGenericSupplement::ProcessRequest(const FIrGenericSupplementRequest& Request)
{
    FIrGenericSupplementResult Result;
    Result.RequestId = Request.RequestId;

    /* 更新统计信息 */
    {
        FIrScopeLock Lock(SupplementLock);
        Stats.TotalRequests++;
    }

    /* 验证类型参数有效性 */
    int32_t GenericId = Request.bIsTypeInstantiation ? Request.GenericTypeId : Request.GenericMethodId;
    if (!ValidateTypeArguments(GenericId, Request.TypeArguments))
    {
        Result.bSuccess = false;
        Result.ErrorMessage = TEXT("类型参数验证失败：参数数量不匹配或类型 ID 无效");
        FIrScopeLock Lock(SupplementLock);
        Stats.FailedSupplements++;
        return Result;
    }

    /* 检查泛型约束 */
    FString ConstraintError;
    if (!CheckConstraints(GenericId, Request.TypeArguments, ConstraintError))
    {
        Result.bSuccess = false;
        Result.ErrorMessage = ConstraintError;
        FIrScopeLock Lock(SupplementLock);
        Stats.FailedSupplements++;
        return Result;
    }

    /* 查找已有补充（缓存命中） */
    const FIrGenericSupplementResult* Existing = FindSupplement(GenericId, Request.TypeArguments);
    if (Existing != nullptr && Existing->bSuccess)
    {
        Result.bSuccess = true;
        Result.InstantiatedTypeId = Existing->InstantiatedTypeId;
        Result.InstantiatedMethodId = Existing->InstantiatedMethodId;
        FIrScopeLock Lock(SupplementLock);
        Stats.CachedSupplements++;
        return Result;
    }

    /* 根据请求类型执行补充 */
    if (Request.bIsTypeInstantiation)
    {
        /* 类型实例化补充 */
        int32_t InstantiatedTypeId = GenerateInstantiatedType(Request.GenericTypeId, Request.TypeArguments);
        if (InstantiatedTypeId != -1)
        {
            Result.bSuccess = true;
            Result.InstantiatedTypeId = InstantiatedTypeId;
            FIrScopeLock Lock(SupplementLock);
            Stats.SuccessfulSupplements++;
            Stats.TypeInstantiations++;
        }
        else
        {
            Result.bSuccess = false;
            Result.ErrorMessage = TEXT("生成实例化类型失败");
            FIrScopeLock Lock(SupplementLock);
            Stats.FailedSupplements++;
        }
    }
    else if (Request.bIsMethodInstantiation)
    {
        /* 方法实例化补充 */
        int32_t InstantiatedMethodId = GenerateInstantiatedMethod(
            Request.GenericMethodId, Request.TypeArguments, Request.MethodArguments);
        if (InstantiatedMethodId != -1)
        {
            Result.bSuccess = true;
            Result.InstantiatedMethodId = InstantiatedMethodId;
            FIrScopeLock Lock(SupplementLock);
            Stats.SuccessfulSupplements++;
            Stats.MethodInstantiations++;
        }
        else
        {
            Result.bSuccess = false;
            Result.ErrorMessage = TEXT("生成实例化方法失败");
            FIrScopeLock Lock(SupplementLock);
            Stats.FailedSupplements++;
        }
    }
    else
    {
        Result.bSuccess = false;
        Result.ErrorMessage = TEXT("无效的补充请求：既不是类型实例化也不是方法实例化");
        FIrScopeLock Lock(SupplementLock);
        Stats.FailedSupplements++;
    }

    /* 注册补充结果 */
    if (Result.bSuccess)
    {
        RegisterSupplement(Request, Result);
    }

    return Result;
}

/**
 * 查找已有实例化
 * 在已注册的泛型实例化中查找匹配的类型实例化
 * @param GenericTypeId 泛型类型定义 ID
 * @param TypeArgs 类型参数列表
 * @return 实例化后的类型 ID，未找到返回 -1
 */
int32_t FIrAotGenericSupplement::FindExistingInstantiation(int32_t GenericTypeId, const TArray<int32_t>& TypeArgs)
{
    const FIrGenericSupplementResult* Existing = FindSupplement(GenericTypeId, TypeArgs);
    if (Existing != nullptr && Existing->bSuccess)
    {
        return Existing->InstantiatedTypeId;
    }
    return -1;
}

/**
 * 生成实例化类型
 * 委托泛型实例化代码生成器生成实例化类型
 * @param GenericTypeId 泛型类型定义 ID
 * @param TypeArgs 类型参数列表
 * @return 实例化后的类型 ID，失败返回 -1
 */
int32_t FIrAotGenericSupplement::GenerateInstantiatedType(int32_t GenericTypeId, const TArray<int32_t>& TypeArgs)
{
    FIrScopeLock Lock(SupplementLock);

    if (InstantiationGenerator == nullptr)
    {
        return -1;
    }

    /* 获取泛型类型定义 */
    FIrTypeDef* GenericTypeDef = GetAotGenericTypeDef(GenericTypeId);
    if (GenericTypeDef == nullptr)
    {
        return -1;
    }

    /* 将 TypeId 数组转换为 FIrTypeHandle* 数组 */
    TArray<FIrTypeHandle*> TypeArgHandles;
    for (int32_t TypeId : TypeArgs)
    {
        /* 使用 FindSupplementTypeDef 查找类型定义，兼容主数组和高位段补充类型表 */
        FIrTypeDef* TypeDef = FindSupplementTypeDef(TypeId);
        if (TypeDef != nullptr)
        {
            TypeArgHandles.Add(new FIrTypeHandle(TypeDef));
        }
    }

    if (TypeArgHandles.Num() != TypeArgs.Num())
    {
        /* 类型参数解析失败 */
        for (FIrTypeHandle* Handle : TypeArgHandles)
        {
            delete Handle;
        }
        return -1;
    }

    /* 委托生成器实例化类型 */
    FIrTypeDef* InstantiatedType = InstantiationGenerator->InstantiateType(GenericTypeDef, TypeArgHandles);

    /* 释放临时类型句柄（生成器内部会管理实例化后的句柄） */
    for (FIrTypeHandle* Handle : TypeArgHandles)
    {
        delete Handle;
    }

    if (InstantiatedType == nullptr)
    {
        return -1;
    }

    /* 将实例化类型注册到元数据上下文 */
    if (MetadataContext != nullptr)
    {
        /* 分配新的高位段 TypeId，避免与 AOT 类型 ID 冲突 */
        int32_t NewTypeId = AllocateInstantiatedTypeId();
        InstantiatedType->TypeId = NewTypeId;

        /* 使用补充类型表存储高位段 TypeId 的类型定义
         * 不再扩展 MetadataContext->TypeDefs 主数组，避免高位段 TypeId（1000000+）导致数组膨胀到 1000001+ 元素 */
        SupplementTypeDefs.Add(NewTypeId, InstantiatedType);
        MetadataContext->TypeNameToId.Add(InstantiatedType->Name, NewTypeId);
    }

    return InstantiatedType->TypeId;
}

/**
 * 生成实例化方法
 * 委托泛型实例化代码生成器生成实例化方法
 * @param GenericMethodId 泛型方法定义 ID
 * @param TypeArgs 类型参数列表
 * @param MethodArgs 方法参数列表
 * @return 实例化后的方法 ID，失败返回 -1
 */
int32_t FIrAotGenericSupplement::GenerateInstantiatedMethod(
    int32_t GenericMethodId,
    const TArray<int32_t>& TypeArgs,
    const TArray<int32_t>& MethodArgs)
{
    FIrScopeLock Lock(SupplementLock);

    if (InstantiationGenerator == nullptr)
    {
        return -1;
    }

    /* 获取泛型方法定义 */
    FIrMethodDef* GenericMethodDef = GetAotGenericMethodDef(GenericMethodId);
    if (GenericMethodDef == nullptr)
    {
        return -1;
    }

    /* 将 TypeId 数组转换为 FIrTypeHandle* 数组 */
    TArray<FIrTypeHandle*> TypeArgHandles;
    for (int32_t TypeId : TypeArgs)
    {
        /* 使用 FindSupplementTypeDef 查找类型定义，兼容主数组和高位段补充类型表 */
        FIrTypeDef* TypeDef = FindSupplementTypeDef(TypeId);
        if (TypeDef != nullptr)
        {
            TypeArgHandles.Add(new FIrTypeHandle(TypeDef));
        }
    }

    TArray<FIrTypeHandle*> MethodArgHandles;
    for (int32_t TypeId : MethodArgs)
    {
        /* 使用 FindSupplementTypeDef 查找类型定义，兼容主数组和高位段补充类型表 */
        FIrTypeDef* TypeDef = FindSupplementTypeDef(TypeId);
        if (TypeDef != nullptr)
        {
            MethodArgHandles.Add(new FIrTypeHandle(TypeDef));
        }
    }

    /* 委托生成器实例化方法 */
    FIrMethodDef* InstantiatedMethod = InstantiationGenerator->InstantiateMethod(
        GenericMethodDef, TypeArgHandles, MethodArgHandles);

    /* 释放临时类型句柄 */
    for (FIrTypeHandle* Handle : TypeArgHandles)
    {
        delete Handle;
    }
    for (FIrTypeHandle* Handle : MethodArgHandles)
    {
        delete Handle;
    }

    if (InstantiatedMethod == nullptr)
    {
        return -1;
    }

    /* 将实例化方法注册到元数据上下文 */
    if (MetadataContext != nullptr)
    {
        int32_t NewMethodId = AllocateInstantiatedMethodId();
        if (NewMethodId >= MetadataContext->MethodDefs.Num())
        {
            MetadataContext->MethodDefs.SetNum(NewMethodId + 1);
        }
        MetadataContext->MethodDefs[NewMethodId] = InstantiatedMethod;
        MetadataContext->MethodNameToId.Add(InstantiatedMethod->Name, NewMethodId);
        return NewMethodId;
    }

    return -1;
}

/**
 * 注册补充结果
 * 将补充的泛型实例化记录到注册表，便于后续查找和复用
 * @param Request 原始请求
 * @param Result 补充结果
 */
void FIrAotGenericSupplement::RegisterSupplement(const FIrGenericSupplementRequest& Request, const FIrGenericSupplementResult& Result)
{
    FIrScopeLock Lock(SupplementLock);

    int32_t GenericId = Request.bIsTypeInstantiation ? Request.GenericTypeId : Request.GenericMethodId;
    FString Key = MakeSupplementKey(GenericId, Request.TypeArguments, Request.MethodArguments);

    SupplementRegistry.Add(Key, Result);
}

/**
 * 查找已补充的实例化
 * 在补充注册表中查找匹配的泛型实例化
 * @param GenericId 泛型定义 ID（类型或方法）
 * @param TypeArgs 类型参数列表
 * @return 补充结果指针，未找到返回 nullptr
 */
const FIrGenericSupplementResult* FIrAotGenericSupplement::FindSupplement(int32_t GenericId, const TArray<int32_t>& TypeArgs) const
{
    FIrScopeLock Lock(SupplementLock);

    FString Key = MakeSupplementKey(GenericId, TypeArgs, TArray<int32_t>());
    const FIrGenericSupplementResult* Found = SupplementRegistry.Find(Key);
    return Found;
}

/**
 * 获取补充统计信息
 * @return 当前补充统计
 */
FIrGenericSupplementStats FIrAotGenericSupplement::GetSupplementStats() const
{
    FIrScopeLock Lock(SupplementLock);
    return Stats;
}

/**
 * 清除所有补充记录
 * 释放补充管理器持有的所有补充实例化资源
 */
void FIrAotGenericSupplement::ClearSupplements()
{
    FIrScopeLock Lock(SupplementLock);
    SupplementRegistry.Empty();
    SupplementTypeDefs.Empty();
    Stats = FIrGenericSupplementStats();
}

/**
 * 验证类型参数有效性
 * 检查类型参数列表是否与泛型定义的参数数量匹配，且类型 ID 有效
 * @param GenericId 泛型定义 ID
 * @param TypeArgs 类型参数列表
 * @return true 表示参数有效
 */
bool FIrAotGenericSupplement::ValidateTypeArguments(int32_t GenericId, const TArray<int32_t>& TypeArgs)
{
    if (GenericId < 0)
    {
        return false;
    }

    /* 检查类型参数是否有效 */
    for (int32_t TypeId : TypeArgs)
    {
        /* 允许负值段（运行时生成的实例化类型） */
        if (TypeId == 0)
        {
            return false;
        }

        /* 检查正值段类型 ID 是否在元数据上下文范围内 */
        if (TypeId > 0 && MetadataContext != nullptr)
        {
            if (TypeId >= MetadataContext->TypeDefs.Num())
            {
                /* 主数组中不存在，检查补充类型表（高位段 TypeId） */
                FIrScopeLock Lock(SupplementLock);
                if (!SupplementTypeDefs.Contains(TypeId))
                {
                    return false;
                }
            }
            else if (MetadataContext->TypeDefs[TypeId] == nullptr)
            {
                return false;
            }
        }
    }

    return true;
}

/**
 * 检查泛型约束
 * 验证类型参数是否满足泛型定义的约束条件
 * @param GenericId 泛型定义 ID
 * @param TypeArgs 类型参数列表
 * @param OutErrorMsg 输出错误信息（约束不满足时）
 * @return true 表示满足所有约束
 */
bool FIrAotGenericSupplement::CheckConstraints(int32_t GenericId, const TArray<int32_t>& TypeArgs, FString& OutErrorMsg)
{
    OutErrorMsg.Empty();

    if (MetadataContext == nullptr)
    {
        /* 无元数据上下文时跳过约束检查 */
        return true;
    }

    /* 检查是否为 AOT 泛型类型 */
    FIrTypeDef* GenericTypeDef = GetAotGenericTypeDef(GenericId);
    if (GenericTypeDef != nullptr)
    {
        /* 类型约束检查：遍历类型参数，验证约束 */
        for (int32_t i = 0; i < TypeArgs.Num(); ++i)
        {
            int32_t TypeId = TypeArgs[i];
            if (TypeId < 0)
            {
                continue;
            }

            /* 使用 FindSupplementTypeDef 查找类型定义，兼容主数组和高位段补充类型表 */
            FIrTypeDef* ArgType = FindSupplementTypeDef(TypeId);
            if (ArgType == nullptr)
            {
                OutErrorMsg = FString::Printf(TEXT("类型参数 %d 的类型定义为空"), i);
                return false;
            }
        }
    }

    /* 检查是否为 AOT 泛型方法 */
    FIrMethodDef* GenericMethodDef = GetAotGenericMethodDef(GenericId);
    if (GenericMethodDef != nullptr)
    {
        /* 方法约束检查 */
        for (int32_t i = 0; i < TypeArgs.Num(); ++i)
        {
            int32_t TypeId = TypeArgs[i];
            if (TypeId < 0)
            {
                continue;
            }

            /* 使用 FindSupplementTypeDef 查找类型定义，兼容主数组和高位段补充类型表 */
            FIrTypeDef* ArgType = FindSupplementTypeDef(TypeId);
            if (ArgType == nullptr)
            {
                OutErrorMsg = FString::Printf(TEXT("方法类型参数 %d 的类型定义为空"), i);
                return false;
            }
        }
    }

    return true;
}

/**
 * 注册 AOT 泛型方法定义
 * 从 DLL 加载时调用，将 AOT 泛型方法定义注册到管理器
 * @param GenericMethodId 泛型方法定义 ID
 * @param MethodDef 方法定义指针
 * @return true 表示注册成功
 */
bool FIrAotGenericSupplement::RegisterAotGenericMethod(int32_t GenericMethodId, FIrMethodDef* MethodDef)
{
    if (GenericMethodId < 0 || MethodDef == nullptr)
    {
        return false;
    }

    FIrScopeLock Lock(SupplementLock);
    AotGenericMethodRegistry.Add(GenericMethodId, MethodDef);
    return true;
}

/**
 * 注册 AOT 泛型类型定义
 * 从 DLL 加载时调用，将 AOT 泛型类型定义注册到管理器
 * @param GenericTypeId 泛型类型定义 ID
 * @param TypeDef 类型定义指针
 * @return true 表示注册成功
 */
bool FIrAotGenericSupplement::RegisterAotGenericType(int32_t GenericTypeId, FIrTypeDef* TypeDef)
{
    if (GenericTypeId < 0 || TypeDef == nullptr)
    {
        return false;
    }

    FIrScopeLock Lock(SupplementLock);
    AotGenericTypeRegistry.Add(GenericTypeId, TypeDef);
    return true;
}

/**
 * 判断指定方法是否为 AOT 泛型方法
 * @param MethodId 方法定义 ID
 * @return true 表示是 AOT 泛型方法
 */
bool FIrAotGenericSupplement::IsAotGenericMethod(int32_t MethodId) const
{
    FIrScopeLock Lock(SupplementLock);
    return AotGenericMethodRegistry.Contains(MethodId);
}

/**
 * 判断指定类型是否为 AOT 泛型类型
 * @param TypeId 类型定义 ID
 * @return true 表示是 AOT 泛型类型
 */
bool FIrAotGenericSupplement::IsAotGenericType(int32_t TypeId) const
{
    FIrScopeLock Lock(SupplementLock);
    return AotGenericTypeRegistry.Contains(TypeId);
}

/**
 * 获取 AOT 泛型方法定义
 * @param MethodId 方法定义 ID
 * @return 方法定义指针，未注册返回 nullptr
 */
FIrMethodDef* FIrAotGenericSupplement::GetAotGenericMethodDef(int32_t MethodId) const
{
    FIrScopeLock Lock(SupplementLock);
    FIrMethodDef* const* Found = AotGenericMethodRegistry.Find(MethodId);
    return (Found != nullptr) ? *Found : nullptr;
}

/**
 * 获取 AOT 泛型类型定义
 * @param TypeId 类型定义 ID
 * @return 类型定义指针，未注册返回 nullptr
 */
FIrTypeDef* FIrAotGenericSupplement::GetAotGenericTypeDef(int32_t TypeId) const
{
    FIrScopeLock Lock(SupplementLock);
    FIrTypeDef* const* Found = AotGenericTypeRegistry.Find(TypeId);
    return (Found != nullptr) ? *Found : nullptr;
}

/**
 * 查找补充的类型定义
 * 优先在补充类型表查找，再回退到主类型表
 * @param TypeId 类型定义 ID
 * @return 类型定义指针，未找到返回 nullptr
 */
FIrTypeDef* FIrAotGenericSupplement::FindSupplementTypeDef(int32_t TypeId) const
{
    FIrScopeLock Lock(SupplementLock);

    /* 优先在补充类型表查找（高位段 TypeId） */
    FIrTypeDef* const* SupplementFound = SupplementTypeDefs.Find(TypeId);
    if (SupplementFound != nullptr)
    {
        return *SupplementFound;
    }

    /* 回退到主类型表查找（AOT 类型 ID） */
    if (MetadataContext != nullptr && TypeId >= 0 && TypeId < MetadataContext->TypeDefs.Num())
    {
        return MetadataContext->TypeDefs[TypeId];
    }

    return nullptr;
}

/**
 * 生成补充请求的唯一键
 * 用于补充注册表的键值查找
 * @param GenericId 泛型定义 ID
 * @param TypeArgs 类型参数列表
 * @param MethodArgs 方法参数列表（方法实例化时使用）
 * @return 唯一键字符串
 */
FString FIrAotGenericSupplement::MakeSupplementKey(
    int32_t GenericId,
    const TArray<int32_t>& TypeArgs,
    const TArray<int32_t>& MethodArgs) const
{
    FString Key = FString::FromInt(GenericId) + TEXT(":T:");
    for (int32_t i = 0; i < TypeArgs.Num(); ++i)
    {
        if (i > 0)
        {
            Key += TEXT(",");
        }
        Key += FString::FromInt(TypeArgs[i]);
    }
    if (MethodArgs.Num() > 0)
    {
        Key += TEXT(":M:");
        for (int32_t i = 0; i < MethodArgs.Num(); ++i)
        {
            if (i > 0)
            {
                Key += TEXT(",");
            }
            Key += FString::FromInt(MethodArgs[i]);
        }
    }
    return Key;
}

/**
 * 分配下一个请求 ID
 * @return 新的请求 ID
 */
int32_t FIrAotGenericSupplement::AllocateRequestId()
{
    FIrScopeLock Lock(SupplementLock);
    return NextRequestId++;
}

/**
 * 分配下一个实例化类型 ID
 * @return 新的类型 ID
 */
int32_t FIrAotGenericSupplement::AllocateInstantiatedTypeId()
{
    FIrScopeLock Lock(SupplementLock);
    return NextInstantiatedTypeId++;
}

/**
 * 分配下一个实例化方法 ID
 * @return 新的方法 ID
 */
int32_t FIrAotGenericSupplement::AllocateInstantiatedMethodId()
{
    FIrScopeLock Lock(SupplementLock);
    return NextInstantiatedMethodId++;
}
