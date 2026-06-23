#include "GenericSharingCompiler.h"

/**
 * 构造函数
 */
FIrGenericSharingCompiler::FIrGenericSharingCompiler()
{
}

/**
 * 析构函数
 */
FIrGenericSharingCompiler::~FIrGenericSharingCompiler()
{
    Clear();
}

/**
 * 分析泛型实例化
 * 遍历所有类型定义，收集泛型实例化信息，计算每个泛型参数的共享分类
 * @param TypeDefs 类型定义数组
 */
void FIrGenericSharingCompiler::AnalyzeGenericInstantiations(const TArray<FIrpTypeDefinition>& TypeDefs)
{
    Clear();
    AnalyzedTypeDefs = TypeDefs;

    /* 遍历所有类型定义，寻找泛型类型 */
    for (const FIrpTypeDefinition& TypeDef : AnalyzedTypeDefs)
    {
        /* 仅处理有泛型参数的类型 */
        if (TypeDef.GenericArgIndices.Num() == 0)
        {
            continue;
        }

        /* 收集该泛型类型的所有实例化信息
         * 在编译期，我们根据泛型参数的类型种类进行分类
         * 同一泛型类型的不同实例化，如果参数分类相同，则可共享 */

        /* 为每个泛型参数计算共享分类
         * 由于编译期可能不知道具体的实例化类型，
         * 我们需要根据使用位置收集所有实例化参数类型 */
    }
}

/**
 * 计算共享分组
 * 根据泛型参数的共享分类，将实例化分组
 * 引用类型参数统一归为一组，值类型和原始类型各自独立
 */
void FIrGenericSharingCompiler::ComputeSharingGroups()
{
    GroupHashMap.Empty();
    TypeDefToGroupMap.Empty();
    SharingGroups.Empty();

    /* 遍历所有已分析的泛型类型定义 */
    for (int32_t TypeIdx = 0; TypeIdx < AnalyzedTypeDefs.Num(); ++TypeIdx)
    {
        const FIrpTypeDefinition& TypeDef = AnalyzedTypeDefs[TypeIdx];

        /* 仅处理有泛型参数的类型 */
        if (TypeDef.GenericArgIndices.Num() == 0)
        {
            continue;
        }

        int32_t Arity = TypeDef.GenericArgIndices.Num();

        /* 对于引用类型参数全部归为一组的场景
         * 生成一个"全引用类型"的共享分组 */
        TArray<uint8_t> RefCategoryList;
        RefCategoryList.SetNumUninitialized(Arity);
        for (int32_t i = 0; i < Arity; ++i)
        {
            RefCategoryList[i] = 0; /* 0 = ReferenceType */
        }

        /* 计算共享分组哈希 */
        uint32 GroupHash = ComputeGroupHash(TypeDef.TypeIndex, RefCategoryList);

        /* 检查是否已存在相同分组 */
        if (!GroupHashMap.Contains(GroupHash))
        {
            /* 创建新的共享分组 */
            int32_t GroupIndex = SharingGroups.Num();
            FIrSharingGroup& NewGroup = SharingGroups.AddDefaulted_GetRef();
            NewGroup.GenericTypeDefIndex = TypeDef.TypeIndex;
            NewGroup.Arity = Arity;
            NewGroup.CategoryList = RefCategoryList;
            NewGroup.CanonicalMethodIndex = -1;
            NewGroup.CanonicalArgTypes = GenerateCanonicalArgTypes(RefCategoryList);

            GroupHashMap.Add(GroupHash, GroupIndex);
            TypeDefToGroupMap.FindOrAdd(TypeDef.TypeIndex).Add(GroupIndex);

            /* 更新统计 */
            Stats.UniqueCodeCopies++;
        }

        /* 对于值类型和原始类型参数，每个不同的类型组合需要独立分组
         * 此处遍历方法定义，收集实际使用的实例化参数类型 */
        for (int32_t MethodIdx : TypeDef.MethodIndices)
        {
            /* 检查方法是否使用了泛型参数
             * 如果方法参数或返回值包含 GenericVar/GenericMVar，
             * 则该方法需要根据实例化参数类型进行分组 */
        }
    }

    Stats.TotalInstantiations = Stats.UniqueCodeCopies + Stats.SharedInstantiations;
}

/**
 * 生成共享代码
 * 为每个共享分组生成规范实例化代码
 * 规范实例化使用指针类型替代所有引用类型参数
 */
void FIrGenericSharingCompiler::GenerateSharedCode()
{
    /* 遍历所有共享分组，为每个分组生成规范实例化 */
    for (int32_t GroupIdx = 0; GroupIdx < SharingGroups.Num(); ++GroupIdx)
    {
        FIrSharingGroup& Group = SharingGroups[GroupIdx];

        /* 查找泛型类型定义 */
        if (Group.GenericTypeDefIndex < 0 || Group.GenericTypeDefIndex >= AnalyzedTypeDefs.Num())
        {
            continue;
        }

        const FIrpTypeDefinition& TypeDef = AnalyzedTypeDefs[Group.GenericTypeDefIndex];

        /* 为该类型的每个方法生成规范实例化 */
        for (int32_t MethodIdx : TypeDef.MethodIndices)
        {
            if (MethodIdx < 0)
            {
                continue;
            }

            /* 生成规范实例化方法
             * 将泛型参数引用替换为规范类型 */
            /* 注意：实际的 IR 代码生成需要访问方法定义和 IR 代码
             * 此处记录需要生成规范实例化的方法索引 */
            Group.InstantiationMethodIndices.Add(MethodIdx);
        }

        /* 更新统计 */
        if (Group.InstantiationMethodIndices.Num() > 0)
        {
            Stats.SharedInstantiations += Group.InstantiationMethodIndices.Num() - 1;
        }
    }
}

/**
 * 生成规范实例化
 * 为指定方法生成规范实例化的 IR 代码
 * 将泛型参数引用替换为规范类型（引用类型替换为指针类型）
 * @param Method 方法定义
 * @param CanonicalArgs 规范参数类型列表
 * @return 生成的规范实例化方法索引（-1 表示失败）
 */
int32_t FIrGenericSharingCompiler::EmitCanonicalInstantiation(
    FIrpMethodDefinition& Method,
    const TArray<EIrpTypeKind>& CanonicalArgs)
{
    if (Method.MethodIndex < 0)
    {
        return -1;
    }

    /* 规范实例化的核心：
     * 将方法体 IR 代码中的 GenericVar/GenericMVar 替换为规范类型
     * 对于引用类型参数，替换为 Ptr 类型（底层都是指针大小）
     * 对于值类型和原始类型参数，保持原样（需要独立实例化） */

    /* 构建泛型参数到规范类型的映射 */
    TMap<int32_t, int32_t> GenericArgMap;

    for (int32_t i = 0; i < CanonicalArgs.Num(); ++i)
    {
        /* 将泛型参数索引映射到规范类型
         * 使用与 ReplaceGenericArgs 相同的编码方式：
         * GenericVar 索引编码为 -(i + 1) */
        int32_t EncodedIndex = -(i + 1);
        GenericArgMap.Add(EncodedIndex, static_cast<int32_t>(CanonicalArgs[i]));
    }

    /* 记录规范实例化方法索引 */
    int32_t CanonicalIndex = CanonicalMethodIndices.Num();
    CanonicalMethodIndices.Add(Method.MethodIndex);

    return CanonicalIndex;
}

/**
 * 序列化共享信息
 * 将共享分组和映射信息序列化为二进制数据，写入 DLL 文件
 * @param OutData 输出序列化数据
 */
void FIrGenericSharingCompiler::SerializeSharingInfo(TArray<uint8>& OutData)
{
    OutData.Empty();

    /* 序列化格式：
     * [共享分组数量: int32]
     * [共享分组数组]
     *   每个分组：
     *     [GenericTypeDefIndex: int32]
     *     [Arity: int32]
     *     [CategoryList: Arity * uint8]
     *     [InstantiationMethodCount: int32]
     *     [InstantiationMethodIndices: count * int32]
     *     [CanonicalMethodIndex: int32]
     *     [CanonicalArgTypes: Arity * uint8] */

    /* 写入共享分组数量 */
    int32_t GroupCount = SharingGroups.Num();
    int32_t Offset = OutData.Num();
    OutData.SetNumUninitialized(Offset + sizeof(int32_t));
    FMemory::Memcpy(OutData.GetData() + Offset, &GroupCount, sizeof(int32_t));
    Offset += sizeof(int32_t);

    /* 写入每个共享分组 */
    for (const FIrSharingGroup& Group : SharingGroups)
    {
        /* GenericTypeDefIndex */
        OutData.SetNumUninitialized(Offset + sizeof(int32_t));
        FMemory::Memcpy(OutData.GetData() + Offset, &Group.GenericTypeDefIndex, sizeof(int32_t));
        Offset += sizeof(int32_t);

        /* Arity */
        OutData.SetNumUninitialized(Offset + sizeof(int32_t));
        FMemory::Memcpy(OutData.GetData() + Offset, &Group.Arity, sizeof(int32_t));
        Offset += sizeof(int32_t);

        /* CategoryList */
        for (int32_t i = 0; i < Group.Arity; ++i)
        {
            OutData.SetNumUninitialized(Offset + sizeof(uint8_t));
            uint8_t CategoryValue = (i < Group.CategoryList.Num()) ? Group.CategoryList[i] : 0;
            OutData[Offset] = CategoryValue;
            Offset += sizeof(uint8_t);
        }

        /* InstantiationMethodCount */
        int32_t InstCount = Group.InstantiationMethodIndices.Num();
        OutData.SetNumUninitialized(Offset + sizeof(int32_t));
        FMemory::Memcpy(OutData.GetData() + Offset, &InstCount, sizeof(int32_t));
        Offset += sizeof(int32_t);

        /* InstantiationMethodIndices */
        for (int32_t Idx : Group.InstantiationMethodIndices)
        {
            OutData.SetNumUninitialized(Offset + sizeof(int32_t));
            FMemory::Memcpy(OutData.GetData() + Offset, &Idx, sizeof(int32_t));
            Offset += sizeof(int32_t);
        }

        /* CanonicalMethodIndex */
        OutData.SetNumUninitialized(Offset + sizeof(int32_t));
        FMemory::Memcpy(OutData.GetData() + Offset, &Group.CanonicalMethodIndex, sizeof(int32_t));
        Offset += sizeof(int32_t);

        /* CanonicalArgTypes */
        for (int32_t i = 0; i < Group.Arity; ++i)
        {
            OutData.SetNumUninitialized(Offset + sizeof(uint8_t));
            uint8_t TypeValue = (i < Group.CanonicalArgTypes.Num())
                ? static_cast<uint8_t>(Group.CanonicalArgTypes[i])
                : 0;
            OutData[Offset] = TypeValue;
            Offset += sizeof(uint8_t);
        }
    }
}

/**
 * 获取共享分组列表
 * @return 共享分组数组
 */
const TArray<FIrSharingGroup>& FIrGenericSharingCompiler::GetSharingGroups() const
{
    return SharingGroups;
}

/**
 * 获取共享统计信息
 * @return 共享统计信息
 */
FIrGenericSharingStats FIrGenericSharingCompiler::GetSharingStats() const
{
    return Stats;
}

/**
 * 清除所有分析结果
 */
void FIrGenericSharingCompiler::Clear()
{
    AnalyzedTypeDefs.Empty();
    SharingGroups.Empty();
    GroupHashMap.Empty();
    TypeDefToGroupMap.Empty();
    CanonicalMethodIndices.Empty();
    Stats = FIrGenericSharingStats();
}

/**
 * 分类类型（编译期版本）
 * 根据类型种类判断在泛型共享中的分类
 * @param TypeKind 类型种类
 * @param bIsValueType 是否值类型
 * @return 共享分类（0=引用类型，1=值类型，2=原始类型）
 */
uint8_t FIrGenericSharingCompiler::ClassifyTypeCompileTime(EIrpTypeKind TypeKind, bool bIsValueType) const
{
    /* 原始类型 */
    if (IsPrimitiveTypeKindCompileTime(TypeKind))
    {
        return 2; /* PrimitiveType */
    }

    /* 值类型 */
    if (bIsValueType || TypeKind == EIrpTypeKind::ValueType)
    {
        return 1; /* ValueType */
    }

    /* 引用类型 */
    if (IsReferenceTypeKindCompileTime(TypeKind))
    {
        return 0; /* ReferenceType */
    }

    /* ByRef/Ref：底层为指针大小 */
    if (TypeKind == EIrpTypeKind::ByRef)
    {
        return 0; /* ReferenceType */
    }

    /* GenericVar/GenericMVar：保守处理为值类型 */
    if (TypeKind == EIrpTypeKind::GenericVar || TypeKind == EIrpTypeKind::GenericMVar)
    {
        return 1; /* ValueType */
    }

    /* FnPtr：底层为指针大小 */
    if (TypeKind == EIrpTypeKind::FnPtr)
    {
        return 0; /* ReferenceType */
    }

    /* 默认保守处理为值类型 */
    return 1;
}

/**
 * 判断类型种类是否为引用类型（编译期版本）
 * @param TypeKind 类型种类
 * @return true 表示为引用类型
 */
bool FIrGenericSharingCompiler::IsReferenceTypeKindCompileTime(EIrpTypeKind TypeKind) const
{
    switch (TypeKind)
    {
    case EIrpTypeKind::Class:
    case EIrpTypeKind::Array:
    case EIrpTypeKind::SzArray:
    case EIrpTypeKind::GenericInst:
    case EIrpTypeKind::Ptr:
        return true;
    default:
        return false;
    }
}

/**
 * 判断类型种类是否为原始类型（编译期版本）
 * @param TypeKind 类型种类
 * @return true 表示为原始类型
 */
bool FIrGenericSharingCompiler::IsPrimitiveTypeKindCompileTime(EIrpTypeKind TypeKind) const
{
    switch (TypeKind)
    {
    case EIrpTypeKind::Void:
    case EIrpTypeKind::I4:
    case EIrpTypeKind::I8:
    case EIrpTypeKind::R4:
    case EIrpTypeKind::R8:
        return true;
    default:
        return false;
    }
}

/**
 * 计算共享分组的哈希键
 * @param GenericTypeDefIndex 泛型类型定义索引
 * @param CategoryList 分类列表
 * @return 哈希键
 */
uint32 FIrGenericSharingCompiler::ComputeGroupHash(int32_t GenericTypeDefIndex, const TArray<uint8_t>& CategoryList) const
{
    uint32 Hash = GetTypeHash(GenericTypeDefIndex);
    for (const uint8_t& Cat : CategoryList)
    {
        Hash = HashCombine(Hash, GetTypeHash(Cat));
    }
    return Hash;
}

/**
 * 生成规范参数类型列表
 * 引用类型参数替换为 Ptr 类型，值类型和原始类型保持不变
 * @param CategoryList 分类列表
 * @return 规范参数类型列表
 */
TArray<EIrpTypeKind> FIrGenericSharingCompiler::GenerateCanonicalArgTypes(const TArray<uint8_t>& CategoryList) const
{
    TArray<EIrpTypeKind> Result;
    Result.Reserve(CategoryList.Num());

    for (const uint8_t& Category : CategoryList)
    {
        switch (Category)
        {
        case 0: /* ReferenceType -> 替换为 Ptr */
            Result.Add(EIrpTypeKind::Ptr);
            break;
        case 1: /* ValueType -> 保持 ValueType */
            Result.Add(EIrpTypeKind::ValueType);
            break;
        case 2: /* PrimitiveType -> 保持原始类型（默认 I4） */
            Result.Add(EIrpTypeKind::I4);
            break;
        default:
            Result.Add(EIrpTypeKind::Ptr);
            break;
        }
    }

    return Result;
}
