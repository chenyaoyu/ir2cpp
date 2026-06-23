#include "TypeSystem/GenericSharingManager.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 构造函数
 */
FIrGenericSharingManager::FIrGenericSharingManager()
    : MetadataContext(nullptr)
{
}

/**
 * 析构函数
 */
FIrGenericSharingManager::~FIrGenericSharingManager()
{
    Clear();
}

/**
 * 初始化泛型共享管理器
 * @param InMetadataContext 元数据上下文指针
 */
void FIrGenericSharingManager::Initialize(FIrMetadataContext* InMetadataContext)
{
    MetadataContext = InMetadataContext;
}

/**
 * 分类类型
 * 根据类型种类和是否值类型，判断该类型在泛型共享中属于哪个分类
 * @param TypeKind 类型种类
 * @param bIsValueType 是否值类型
 * @return 泛型共享分类
 */
EIrGenericCategory FIrGenericSharingManager::ClassifyType(EIrTypeKind TypeKind, bool bIsValueType) const
{
    /* 原始类型：I4/I8/R4/R8/Void 等，需要独立实例化 */
    if (IsPrimitiveTypeKind(TypeKind))
    {
        return EIrGenericCategory::PrimitiveType;
    }

    /* 值类型：大小不同的结构体，需要独立实例化 */
    if (bIsValueType || TypeKind == EIrTypeKind::ValueType)
    {
        return EIrGenericCategory::ValueType;
    }

    /* 引用类型：Class/Array/SzArray/GenericInst/Ptr 等，底层都是指针大小，可共享 */
    if (IsReferenceTypeKind(TypeKind))
    {
        return EIrGenericCategory::ReferenceType;
    }

    /* ByRef 类型：按引用传递，底层也是指针大小，可共享 */
    if (TypeKind == EIrTypeKind::ByRef || TypeKind == EIrTypeKind::Ref)
    {
        return EIrGenericCategory::ReferenceType;
    }

    /* GenericVar/GenericMVar：泛型参数本身，需要根据约束判断
     * 如果有 class 约束则为引用类型，否则保守处理为值类型 */
    if (TypeKind == EIrTypeKind::GenericVar || TypeKind == EIrTypeKind::GenericMVar)
    {
        /* 无法确定具体分类，保守处理为值类型（不可共享） */
        return EIrGenericCategory::ValueType;
    }

    /* FnPtr：函数指针，底层为指针大小，可共享 */
    if (TypeKind == EIrTypeKind::FnPtr)
    {
        return EIrGenericCategory::ReferenceType;
    }

    /* 默认保守处理为值类型 */
    return EIrGenericCategory::ValueType;
}

/**
 * 获取或创建共享方法
 * 如果指定泛型方法定义和参数类型组合已有共享方法，返回共享方法
 * 否则创建新的共享方法并注册
 * @param GenericMethodDef 泛型方法定义指针
 * @param ArgTypes 泛型参数的类型种类列表
 * @return 共享方法定义指针（如果不可共享则返回 nullptr）
 */
FIrMethodDef* FIrGenericSharingManager::GetOrCreateSharedMethod(
    FIrMethodDef* GenericMethodDef,
    const TArray<EIrTypeKind>& ArgTypes)
{
    if (GenericMethodDef == nullptr || GenericMethodDef->DeclaringType == nullptr)
    {
        return nullptr;
    }

    /* 检查是否可共享 */
    if (!CanShareGenericInstantiation(GenericMethodDef->DeclaringType, ArgTypes))
    {
        return nullptr;
    }

    /* 计算共享键 */
    FIrGenericSharingKey Key = GetSharingKey(GenericMethodDef->DeclaringType, ArgTypes);

    /* 查找方法在声明类型中的索引 */
    int32_t MethodIndex = -1;
    for (int32_t i = 0; i < GenericMethodDef->DeclaringType->Methods.Num(); ++i)
    {
        if (GenericMethodDef->DeclaringType->Methods[i] == GenericMethodDef)
        {
            MethodIndex = i;
            break;
        }
    }

    if (MethodIndex < 0)
    {
        return nullptr;
    }

    /* 查找已有的共享方法 */
    FIrMethodDef* ExistingShared = FindSharedMethod(Key, MethodIndex);
    if (ExistingShared != nullptr)
    {
        /* 更新统计：共享实例化数增加 */
        FIrScopeLock Lock(SharingLock);
        Stats.SharedInstantiations++;
        return ExistingShared;
    }

    /* 创建新的共享方法（规范实例化）
     * 使用第一个引用类型参数作为规范参数，生成规范实例化方法 */
    FIrMethodDef* SharedMethod = new FIrMethodDef();
    SharedMethod->Name = GenericMethodDef->Name;
    SharedMethod->DeclaringType = GenericMethodDef->DeclaringType;
    SharedMethod->SignatureIndex = GenericMethodDef->SignatureIndex;
    SharedMethod->IrCode = GenericMethodDef->IrCode;
    SharedMethod->IrCodeSize = GenericMethodDef->IrCodeSize;
    SharedMethod->LocalCount = GenericMethodDef->LocalCount;
    SharedMethod->ParamCount = GenericMethodDef->ParamCount;
    SharedMethod->RegCount = GenericMethodDef->RegCount;
    SharedMethod->Slot = GenericMethodDef->Slot;
    SharedMethod->Flags = GenericMethodDef->Flags;
    SharedMethod->ExHandlers = GenericMethodDef->ExHandlers;
    SharedMethod->ReturnType = GenericMethodDef->ReturnType;
    SharedMethod->ParamTypes = GenericMethodDef->ParamTypes;
    SharedMethod->LocalTypes = GenericMethodDef->LocalTypes;
    SharedMethod->bIsStatic = GenericMethodDef->bIsStatic;
    SharedMethod->bIsVirtual = GenericMethodDef->bIsVirtual;
    SharedMethod->bIsHotUpdate = GenericMethodDef->bIsHotUpdate;

    /* 注册共享方法 */
    RegisterSharedMethod(Key, MethodIndex, SharedMethod);

    /* 更新统计 */
    {
        FIrScopeLock Lock(SharingLock);
        Stats.TotalInstantiations++;
        Stats.UniqueCodeCopies++;
    }

    return SharedMethod;
}

/**
 * 获取共享类型
 * 根据泛型类型定义和参数类型分类，获取共享的规范类型
 * @param GenericTypeDef 泛型类型定义指针
 * @param ArgTypes 泛型参数的类型种类列表
 * @return 共享类型定义指针（如果不可共享则返回 nullptr）
 */
FIrTypeDef* FIrGenericSharingManager::GetSharedType(
    FIrTypeDef* GenericTypeDef,
    const TArray<EIrTypeKind>& ArgTypes)
{
    if (GenericTypeDef == nullptr)
    {
        return nullptr;
    }

    /* 检查是否可共享 */
    if (!CanShareGenericInstantiation(GenericTypeDef, ArgTypes))
    {
        return nullptr;
    }

    /* 计算共享键 */
    FIrGenericSharingKey Key = GetSharingKey(GenericTypeDef, ArgTypes);
    uint32 KeyHash = FIrGenericSharingKeyFuncs::GetKeyHash(Key);

    /* 查找已有的共享类型 */
    {
        FIrScopeLock Lock(SharingLock);
        FIrTypeDef** Found = SharedTypeMap.Find(KeyHash);
        if (Found != nullptr)
        {
            return *Found;
        }
    }

    /* 没有找到共享类型，将当前泛型类型定义作为规范类型注册 */
    {
        FIrScopeLock Lock(SharingLock);
        SharedTypeMap.Add(KeyHash, GenericTypeDef);
    }

    return GenericTypeDef;
}

/**
 * 判断是否可共享泛型实例化
 * 如果所有泛型参数都是引用类型，则可共享
 * 只要有一个值类型或原始类型参数，则不可共享
 * @param GenericTypeDef 泛型类型定义指针
 * @param ArgTypes 泛型参数的类型种类列表
 * @return true 表示可以共享
 */
bool FIrGenericSharingManager::CanShareGenericInstantiation(
    FIrTypeDef* GenericTypeDef,
    const TArray<EIrTypeKind>& ArgTypes) const
{
    if (GenericTypeDef == nullptr)
    {
        return false;
    }

    /* 没有泛型参数，不需要共享 */
    if (ArgTypes.Num() == 0)
    {
        return false;
    }

    /* 遍历所有泛型参数，检查是否全部为引用类型 */
    for (const EIrTypeKind& TypeKind : ArgTypes)
    {
        EIrGenericCategory Category = ClassifyType(TypeKind, false);
        if (Category != EIrGenericCategory::ReferenceType)
        {
            /* 存在非引用类型参数，不可共享 */
            return false;
        }
    }

    /* 所有泛型参数都是引用类型，可以共享 */
    return true;
}

/**
 * 计算共享键
 * 引用类型参数统一标记为 ReferenceType，值类型和原始类型保持原样
 * 相同共享键的实例化共享同一份 IR 代码
 * @param GenericTypeDef 泛型类型定义指针
 * @param ArgTypes 泛型参数的类型种类列表
 * @return 共享键
 */
FIrGenericSharingKey FIrGenericSharingManager::GetSharingKey(
    FIrTypeDef* GenericTypeDef,
    const TArray<EIrTypeKind>& ArgTypes) const
{
    FIrGenericSharingKey Key;
    Key.GenericTypeDefIndex = GenericTypeDef->TypeId;

    /* 对每个泛型参数进行分类，引用类型统一标记为 ReferenceType */
    for (const EIrTypeKind& TypeKind : ArgTypes)
    {
        EIrGenericCategory Category = ClassifyType(TypeKind, false);
        Key.CategoryList.Add(Category);
    }

    return Key;
}

/**
 * 注册共享方法
 * 将共享键和方法索引对应的共享方法记录到注册表
 * @param Key 共享键
 * @param MethodIndex 方法定义索引
 * @param SharedMethod 共享方法定义指针
 * @return true 表示注册成功
 */
bool FIrGenericSharingManager::RegisterSharedMethod(
    const FIrGenericSharingKey& Key,
    int32_t MethodIndex,
    FIrMethodDef* SharedMethod)
{
    if (SharedMethod == nullptr || MethodIndex < 0)
    {
        return false;
    }

    FString SharedKey = MakeSharedMethodKey(Key, MethodIndex);

    FIrScopeLock Lock(SharingLock);

    /* 检查是否已注册 */
    if (SharedMethodRegistry.Contains(SharedKey))
    {
        /* 已存在，更新共享方法指针 */
        FIrSharedMethodEntry& Entry = SharedMethodRegistry.FindChecked(SharedKey);
        Entry.SharedMethod = SharedMethod;
        Entry.IrCodeSize = SharedMethod->IrCodeSize;
        return true;
    }

    /* 创建新条目 */
    FIrSharedMethodEntry NewEntry;
    NewEntry.MethodIndex = MethodIndex;
    NewEntry.SharedMethod = SharedMethod;
    NewEntry.IrCodeSize = SharedMethod->IrCodeSize;

    SharedMethodRegistry.Add(SharedKey, MoveTemp(NewEntry));
    AllSharedMethods.Add(NewEntry);

    return true;
}

/**
 * 查找共享方法
 * 根据共享键和方法索引查找已注册的共享方法
 * @param Key 共享键
 * @param MethodIndex 方法定义索引
 * @return 共享方法定义指针，未找到返回 nullptr
 */
FIrMethodDef* FIrGenericSharingManager::FindSharedMethod(
    const FIrGenericSharingKey& Key,
    int32_t MethodIndex) const
{
    FString SharedKey = MakeSharedMethodKey(Key, MethodIndex);

    FIrScopeLock Lock(SharingLock);

    const FIrSharedMethodEntry* Entry = SharedMethodRegistry.Find(SharedKey);
    if (Entry != nullptr)
    {
        return Entry->SharedMethod;
    }

    return nullptr;
}

/**
 * 获取所有共享方法
 * @return 共享方法条目数组
 */
const TArray<FIrSharedMethodEntry>& FIrGenericSharingManager::GetAllSharedMethods() const
{
    return AllSharedMethods;
}

/**
 * 获取共享统计信息
 * @return 共享统计信息
 */
FIrGenericSharingStats FIrGenericSharingManager::GetSharingStats() const
{
    FIrScopeLock Lock(SharingLock);

    /* 计算节省的代码字节数
     * 节省量 = 共享实例化数 * 平均 IR 代码大小
     * 平均 IR 代码大小从已注册的共享方法中估算 */
    FIrGenericSharingStats Result = Stats;

    if (AllSharedMethods.Num() > 0 && Stats.SharedInstantiations > 0)
    {
        int64_t TotalCodeSize = 0;
        for (const FIrSharedMethodEntry& Entry : AllSharedMethods)
        {
            TotalCodeSize += Entry.IrCodeSize;
        }
        int64_t AvgCodeSize = TotalCodeSize / AllSharedMethods.Num();
        Result.SavedCodeBytes = static_cast<int64_t>(Stats.SharedInstantiations) * AvgCodeSize;
    }

    return Result;
}

/**
 * 清除所有注册信息
 */
void FIrGenericSharingManager::Clear()
{
    FIrScopeLock Lock(SharingLock);

    /* 释放共享方法的内存 */
    for (auto& Pair : SharedMethodRegistry)
    {
        if (Pair.Value.SharedMethod != nullptr)
        {
            delete Pair.Value.SharedMethod;
            Pair.Value.SharedMethod = nullptr;
        }
    }

    SharedMethodRegistry.Empty();
    SharedTypeMap.Empty();
    AllSharedMethods.Empty();
    Stats = FIrGenericSharingStats();
}

/**
 * 生成共享方法的唯一键字符串
 * @param Key 共享键
 * @param MethodIndex 方法定义索引
 * @return 唯一键字符串
 */
FString FIrGenericSharingManager::MakeSharedMethodKey(
    const FIrGenericSharingKey& Key,
    int32_t MethodIndex) const
{
    FString Result = FString::FromInt(Key.GenericTypeDefIndex) + TEXT(":M") + FString::FromInt(MethodIndex) + TEXT(":");
    for (int32_t i = 0; i < Key.CategoryList.Num(); ++i)
    {
        if (i > 0)
        {
            Result += TEXT(",");
        }
        Result += FString::FromInt(static_cast<int32_t>(Key.CategoryList[i]));
    }
    return Result;
}

/**
 * 判断类型种类是否为引用类型
 * Class、Array、SzArray、GenericInst、Ptr 等在底层都是指针大小
 * @param TypeKind 类型种类
 * @return true 表示为引用类型
 */
bool FIrGenericSharingManager::IsReferenceTypeKind(EIrTypeKind TypeKind) const
{
    switch (TypeKind)
    {
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::Ptr:
        return true;
    default:
        return false;
    }
}

/**
 * 判断类型种类是否为原始类型
 * I4、I8、R4、R8 等原始数值类型
 * @param TypeKind 类型种类
 * @return true 表示为原始类型
 */
bool FIrGenericSharingManager::IsPrimitiveTypeKind(EIrTypeKind TypeKind) const
{
    switch (TypeKind)
    {
    case EIrTypeKind::Void:
    case EIrTypeKind::I4:
    case EIrTypeKind::I8:
    case EIrTypeKind::R4:
    case EIrTypeKind::R8:
        return true;
    default:
        return false;
    }
}
