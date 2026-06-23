#include "AotBridge/AotTypeRegistrar.h"
#include "HAL/PlatformMath.h"

// ========================================================================
// FIrAotTypeRegistrar 实现
// ========================================================================

/** 构造函数 */
FIrAotTypeRegistrar::FIrAotTypeRegistrar()
{
}

/** 析构函数 */
FIrAotTypeRegistrar::~FIrAotTypeRegistrar()
{
    FScopeLock Lock(&RegistrarLock);
    AotTypes.Empty();
    AotMethods.Empty();
    AotMethodSignatureMap.Empty();
    AotFields.Empty();
    Errors.Empty();
}

/**
 * 注册 AOT 类型
 * 验证并存储类型条目
 */
bool FIrAotTypeRegistrar::RegisterAotType(const FString& TypeName, const FString& Namespace,
    int32_t TypeDefIndex, int32_t InstanceSize, void* AotTypePtr)
{
    FScopeLock Lock(&RegistrarLock);
    Errors.Reset();

    /* 验证类型名 */
    if (TypeName.IsEmpty())
    {
        Errors.Add(TEXT("RegisterAotType: 类型名为空"));
        return false;
    }

    /* 验证类型定义索引 */
    if (TypeDefIndex < 0)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotType: 类型定义索引无效，索引=%d"), TypeDefIndex));
        return false;
    }

    /* 验证实例大小 */
    if (InstanceSize < 0)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotType: 实例大小无效，大小=%d"), InstanceSize));
        return false;
    }

    /* 检查是否已注册 */
    if (AotTypes.Contains(TypeName))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("AotTypeRegistrar: 类型已注册，将覆盖，类型名=%s"), *TypeName);
    }

    /* 创建并存储类型条目 */
    FIrAotTypeEntry Entry;
    Entry.TypeName = TypeName;
    Entry.Namespace = Namespace;
    Entry.TypeDefIndex = TypeDefIndex;
    Entry.InstanceSize = InstanceSize;
    Entry.AotTypePtr = AotTypePtr;

    AotTypes.Add(TypeName, MoveTemp(Entry));

    UE_LOG(LogTemp, Log,
        TEXT("AotTypeRegistrar: AOT 类型已注册，类型名=%s，命名空间=%s，索引=%d，大小=%d"),
        *TypeName, *Namespace, TypeDefIndex, InstanceSize);

    return true;
}

/**
 * 注册 AOT 方法
 * 计算签名哈希，存储方法条目
 */
bool FIrAotTypeRegistrar::RegisterAotMethod(const FString& MethodName, const FString& DeclaringTypeName,
    int32_t MethodDefIndex, void* AotFunctionPtr, const TArray<FString>& ParamTypeNames)
{
    FScopeLock Lock(&RegistrarLock);
    Errors.Reset();

    /* 验证方法名 */
    if (MethodName.IsEmpty())
    {
        Errors.Add(TEXT("RegisterAotMethod: 方法名为空"));
        return false;
    }

    /* 验证声明类型名 */
    if (DeclaringTypeName.IsEmpty())
    {
        Errors.Add(TEXT("RegisterAotMethod: 声明类型名为空"));
        return false;
    }

    /* 验证方法定义索引 */
    if (MethodDefIndex < 0)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotMethod: 方法定义索引无效，索引=%d"), MethodDefIndex));
        return false;
    }

    /* 验证 AOT 函数指针 */
    if (AotFunctionPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotMethod: AOT 函数指针为空，方法名=%s"), *MethodName));
        return false;
    }

    /* 计算方法签名哈希 */
    uint64_t SignatureHash = ComputeMethodSignatureHash(MethodName, ParamTypeNames);

    /* 检查是否已注册 */
    if (AotMethods.Contains(MethodName))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("AotTypeRegistrar: 方法已注册，将覆盖，方法名=%s"), *MethodName);
    }

    /* 创建并存储方法条目 */
    FIrAotMethodEntry Entry;
    Entry.MethodName = MethodName;
    Entry.DeclaringTypeName = DeclaringTypeName;
    Entry.MethodDefIndex = MethodDefIndex;
    Entry.SignatureHash = SignatureHash;
    Entry.AotFunctionPtr = AotFunctionPtr;
    Entry.ParamTypeNames = ParamTypeNames;

    AotMethods.Add(MethodName, MoveTemp(Entry));

    /* 更新签名哈希映射 */
    AotMethodSignatureMap.Add(SignatureHash, MethodName);

    UE_LOG(LogTemp, Log,
        TEXT("AotTypeRegistrar: AOT 方法已注册，方法名=%s，声明类型=%s，索引=%d，签名哈希=0x%016llX"),
        *MethodName, *DeclaringTypeName, MethodDefIndex, SignatureHash);

    return true;
}

/**
 * 注册 AOT 字段
 * 存储字段条目
 */
bool FIrAotTypeRegistrar::RegisterAotField(const FString& FieldName, const FString& DeclaringTypeName,
    int32_t FieldDefIndex, int32_t Offset, void* AotFieldPtr)
{
    FScopeLock Lock(&RegistrarLock);
    Errors.Reset();

    /* 验证字段名 */
    if (FieldName.IsEmpty())
    {
        Errors.Add(TEXT("RegisterAotField: 字段名为空"));
        return false;
    }

    /* 验证声明类型名 */
    if (DeclaringTypeName.IsEmpty())
    {
        Errors.Add(TEXT("RegisterAotField: 声明类型名为空"));
        return false;
    }

    /* 验证字段定义索引 */
    if (FieldDefIndex < 0)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotField: 字段定义索引无效，索引=%d"), FieldDefIndex));
        return false;
    }

    /* 检查是否已注册 */
    if (AotFields.Contains(FieldName))
    {
        UE_LOG(LogTemp, Warning,
            TEXT("AotTypeRegistrar: 字段已注册，将覆盖，字段名=%s"), *FieldName);
    }

    /* 创建并存储字段条目 */
    FIrAotFieldEntry Entry;
    Entry.FieldName = FieldName;
    Entry.DeclaringTypeName = DeclaringTypeName;
    Entry.FieldDefIndex = FieldDefIndex;
    Entry.Offset = Offset;
    Entry.AotFieldPtr = AotFieldPtr;

    AotFields.Add(FieldName, MoveTemp(Entry));

    UE_LOG(LogTemp, Log,
        TEXT("AotTypeRegistrar: AOT 字段已注册，字段名=%s，声明类型=%s，索引=%d，偏移=%d"),
        *FieldName, *DeclaringTypeName, FieldDefIndex, Offset);

    return true;
}

/**
 * 通过签名哈希查找 AOT 方法
 */
const FIrAotMethodEntry* FIrAotTypeRegistrar::GetAotMethodBySignature(uint64_t SignatureHash) const
{
    FScopeLock Lock(&RegistrarLock);

    const FString* MethodName = AotMethodSignatureMap.Find(SignatureHash);
    if (MethodName == nullptr)
    {
        return nullptr;
    }

    const FIrAotMethodEntry* Entry = AotMethods.Find(*MethodName);
    return Entry;
}

/**
 * 通过方法名查找 AOT 方法
 */
const FIrAotMethodEntry* FIrAotTypeRegistrar::GetAotMethodByName(const FString& MethodName) const
{
    FScopeLock Lock(&RegistrarLock);

    const FIrAotMethodEntry* Entry = AotMethods.Find(MethodName);
    return Entry;
}

/**
 * 通过类型名查找 AOT 类型
 */
const FIrAotTypeEntry* FIrAotTypeRegistrar::GetAotTypeByName(const FString& TypeName) const
{
    FScopeLock Lock(&RegistrarLock);

    const FIrAotTypeEntry* Entry = AotTypes.Find(TypeName);
    return Entry;
}

/**
 * 计算方法签名哈希
 * 哈希方法名 + 参数类型名
 */
uint64_t FIrAotTypeRegistrar::ComputeMethodSignatureHash(const FString& MethodName, const TArray<FString>& ParamTypeNames)
{
    /* 使用 FNV-1a 哈希算法 */
    uint64_t Hash = 14695981039346656037ULL; /* FNV 偏移基数 */

    /* 哈希方法名 */
    const TCHAR* MethodNamePtr = *MethodName;
    while (*MethodNamePtr != 0)
    {
        Hash ^= static_cast<uint64_t>(*MethodNamePtr);
        Hash *= 1099511628211ULL; /* FNV 质数 */
        ++MethodNamePtr;
    }

    /* 哈希参数类型名 */
    for (const FString& ParamTypeName : ParamTypeNames)
    {
        /* 分隔符，避免 "AB" + "" == "A" + "B" 的冲突 */
        Hash ^= static_cast<uint64_t>(',');
        Hash *= 1099511628211ULL;

        const TCHAR* ParamPtr = *ParamTypeName;
        while (*ParamPtr != 0)
        {
            Hash ^= static_cast<uint64_t>(*ParamPtr);
            Hash *= 1099511628211ULL;
            ++ParamPtr;
        }
    }

    return Hash;
}

/** 清空所有注册信息 */
void FIrAotTypeRegistrar::Reset()
{
    FScopeLock Lock(&RegistrarLock);

    AotTypes.Empty();
    AotMethods.Empty();
    AotMethodSignatureMap.Empty();
    AotFields.Empty();
    Errors.Empty();

    UE_LOG(LogTemp, Log, TEXT("AotTypeRegistrar: 注册信息已清空"));
}

/** 获取已注册的 AOT 类型数量 */
int32_t FIrAotTypeRegistrar::GetAotTypeCount() const
{
    FScopeLock Lock(&RegistrarLock);
    return AotTypes.Num();
}

/** 获取已注册的 AOT 方法数量 */
int32_t FIrAotTypeRegistrar::GetAotMethodCount() const
{
    FScopeLock Lock(&RegistrarLock);
    return AotMethods.Num();
}

/** 获取已注册的 AOT 字段数量 */
int32_t FIrAotTypeRegistrar::GetAotFieldCount() const
{
    FScopeLock Lock(&RegistrarLock);
    return AotFields.Num();
}

/** 获取错误信息列表 */
const TArray<FString>& FIrAotTypeRegistrar::GetErrors() const
{
    return Errors;
}
