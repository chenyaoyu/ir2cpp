#include "VersionSigner.h"
#include "IrMetadata.h"
#include "IrMethod.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrNameKey.h"

/**
 * 构造函数 
 */
FIrVersionSigner::FIrVersionSigner()
{
}

/**
 * 析构函数 
 */
FIrVersionSigner::~FIrVersionSigner()
{
}

/**
 * 计算数据的 FNV-1a 哈希 
 * 使用 64 位 FNV-1a 算法对指定内存区域计算哈希值 
 * @param Data 数据指针 
 * @param Size 数据大小（字节） 
 * @param Seed 初始种子值（默认为 FNV offset basis） 
 * @return 64 位哈希值 
 */
uint64_t FIrVersionSigner::Fnv1aHash(const void* Data, int32_t Size, uint64_t Seed) const
{
    /* FNV-1a 64 位参数 */
    constexpr uint64_t FnvPrime = 0x00000100000001B3ULL;

    const uint8_t* Bytes = static_cast<const uint8_t*>(Data);
    uint64_t Hash = Seed;

    for (int32_t i = 0; i < Size; ++i)
    {
        Hash ^= static_cast<uint64_t>(Bytes[i]);
        Hash *= FnvPrime;
    }

    return Hash;
}

/**
 * 为类型定义列表生成 AOT 签名哈希 
 * 将所有类型定义的关键字段序列化后计算 FNV-1a 哈希 
 * 包含：类型名、命名空间、父类型、标志位、字段/方法/接口数量等 
 * @param TypeDefs 类型定义数组 
 * @return AOT 签名哈希值 
 */
uint64_t FIrVersionSigner::GenerateAotSignature(const TArray<FIrpTypeDefinition>& TypeDefs)
{
    LastError.Empty();

    uint64_t Hash = 0xcbf29ce484222325ULL;

    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        const FIrpTypeDefinition& Def = TypeDefs[i];

        /* 将类型定义的关键字段逐个喂入哈希 */
        Hash = Fnv1aHash(&Def.NameStringRef, sizeof(Def.NameStringRef), Hash);
        Hash = Fnv1aHash(&Def.NamespaceStringRef, sizeof(Def.NamespaceStringRef), Hash);
        Hash = Fnv1aHash(&Def.ParentTypeIndex, sizeof(Def.ParentTypeIndex), Hash);
        Hash = Fnv1aHash(&Def.OuterTypeIndex, sizeof(Def.OuterTypeIndex), Hash);
        Hash = Fnv1aHash(&Def.InstanceSize, sizeof(Def.InstanceSize), Hash);
        Hash = Fnv1aHash(&Def.Alignment, sizeof(Def.Alignment), Hash);
        Hash = Fnv1aHash(&Def.Flags, sizeof(Def.Flags), Hash);
        Hash = Fnv1aHash(&Def.VirtualMethodCount, sizeof(Def.VirtualMethodCount), Hash);

        /* 布尔标志打包后哈希 */
        uint8_t BoolFlags = 0;
        BoolFlags |= (Def.bIsValueType ? 0x01 : 0);
        BoolFlags |= (Def.bIsAbstract ? 0x02 : 0);
        BoolFlags |= (Def.bIsInterface ? 0x04 : 0);
        BoolFlags |= (Def.bIsSealed ? 0x08 : 0);
        BoolFlags |= (Def.bIsEnum ? 0x10 : 0);
        BoolFlags |= (Def.bIsDelegate ? 0x20 : 0);
        Hash = Fnv1aHash(&BoolFlags, sizeof(BoolFlags), Hash);

        /* 字段数量 */
        int32_t FieldCount = Def.FieldIndices.Num();
        Hash = Fnv1aHash(&FieldCount, sizeof(FieldCount), Hash);

        /* 方法数量 */
        int32_t MethodCount = Def.MethodIndices.Num();
        Hash = Fnv1aHash(&MethodCount, sizeof(MethodCount), Hash);

        /* 接口数量 */
        int32_t InterfaceCount = Def.InterfaceIndices.Num();
        Hash = Fnv1aHash(&InterfaceCount, sizeof(InterfaceCount), Hash);

        /* 泛型参数数量 */
        int32_t GenericArgCount = Def.GenericArgIndices.Num();
        Hash = Fnv1aHash(&GenericArgCount, sizeof(GenericArgCount), Hash);

        /* 字段索引 */
        for (int32_t j = 0; j < Def.FieldIndices.Num(); ++j)
        {
            Hash = Fnv1aHash(&Def.FieldIndices[j], sizeof(int32_t), Hash);
        }

        /* 方法索引 */
        for (int32_t j = 0; j < Def.MethodIndices.Num(); ++j)
        {
            Hash = Fnv1aHash(&Def.MethodIndices[j], sizeof(int32_t), Hash);
        }

        /* 接口索引 */
        for (int32_t j = 0; j < Def.InterfaceIndices.Num(); ++j)
        {
            Hash = Fnv1aHash(&Def.InterfaceIndices[j], sizeof(int32_t), Hash);
        }
    }

    return Hash;
}

/**
 * 为类型定义列表生成 AOT 签名哈希（基于实际字符串的语义对齐实现）
 * 使用字符串表将 NameStringRef 解析为实际类型名后计算哈希
 * 确保编译器端与运行时端（基于 FIrTypeDef::Name）的签名算法一致
 * 字段序列化顺序：类型名、父类型名、实例大小、对齐、标志、虚方法数、布尔标志、字段数、方法数、接口数
 * @param TypeDefs 类型定义数组
 * @param StringTable 字符串表（索引到实际字符串的映射）
 * @return AOT 签名哈希值
 */
uint64_t FIrVersionSigner::GenerateAotSignature(const TArray<FIrpTypeDefinition>& TypeDefs, const TArray<FString>& StringTable)
{
    LastError.Empty();

    uint64_t Hash = 0xcbf29ce484222325ULL;

    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        const FIrpTypeDefinition& Def = TypeDefs[i];

        /* 类型名（使用实际字符串，与运行时端 FIrTypeDef::Name 对齐） */
        if (Def.NameStringRef >= 0 && Def.NameStringRef < StringTable.Num())
        {
            const FString& TypeName = StringTable[Def.NameStringRef];
            FTCHARToANSI AnsiTypeName(*TypeName);
            Hash = Fnv1aHash(AnsiTypeName.Get(), AnsiTypeName.Length(), Hash);
        }

        /* 父类型名（使用实际字符串，与运行时端 FIrTypeDef::Parent->Name 对齐） */
        if (Def.ParentTypeIndex >= 0 && Def.ParentTypeIndex < TypeDefs.Num())
        {
            const FIrpTypeDefinition& ParentDef = TypeDefs[Def.ParentTypeIndex];
            if (ParentDef.NameStringRef >= 0 && ParentDef.NameStringRef < StringTable.Num())
            {
                const FString& ParentName = StringTable[ParentDef.NameStringRef];
                FTCHARToANSI AnsiParentName(*ParentName);
                Hash = Fnv1aHash(AnsiParentName.Get(), AnsiParentName.Length(), Hash);
            }
        }

        /* 实例大小（与运行时端 FIrTypeDef::Size 对齐） */
        Hash = Fnv1aHash(&Def.InstanceSize, sizeof(Def.InstanceSize), Hash);

        /* 对齐（与运行时端 FIrTypeDef::Alignment 对齐） */
        Hash = Fnv1aHash(&Def.Alignment, sizeof(Def.Alignment), Hash);

        /* 标志（与运行时端 FIrTypeDef::Flags 对齐） */
        Hash = Fnv1aHash(&Def.Flags, sizeof(Def.Flags), Hash);

        /* 虚方法数（与运行时端 FIrTypeDef::VTable.Slots.Num() 对齐） */
        Hash = Fnv1aHash(&Def.VirtualMethodCount, sizeof(Def.VirtualMethodCount), Hash);

        /* 布尔标志打包后哈希（与运行时端布尔标志对齐） */
        uint8_t BoolFlags = 0;
        BoolFlags |= (Def.bIsValueType ? 0x01 : 0);
        BoolFlags |= (Def.bIsAbstract ? 0x02 : 0);
        BoolFlags |= (Def.bIsInterface ? 0x04 : 0);
        BoolFlags |= (Def.bIsSealed ? 0x08 : 0);
        BoolFlags |= (Def.bIsEnum ? 0x10 : 0);
        BoolFlags |= (Def.bIsDelegate ? 0x20 : 0);
        Hash = Fnv1aHash(&BoolFlags, sizeof(BoolFlags), Hash);

        /* 字段数量（与运行时端 FIrTypeDef::Fields.Num() 对齐） */
        int32_t FieldCount = Def.FieldIndices.Num();
        Hash = Fnv1aHash(&FieldCount, sizeof(FieldCount), Hash);

        /* 方法数量（与运行时端 FIrTypeDef::Methods.Num() 对齐） */
        int32_t MethodCount = Def.MethodIndices.Num();
        Hash = Fnv1aHash(&MethodCount, sizeof(MethodCount), Hash);

        /* 接口数量（与运行时端 FIrTypeDef::Interfaces.Num() 对齐） */
        int32_t InterfaceCount = Def.InterfaceIndices.Num();
        Hash = Fnv1aHash(&InterfaceCount, sizeof(InterfaceCount), Hash);
    }

    return Hash;
}

/**
 * 为方法定义生成方法签名哈希
 * 将方法定义的关键字段序列化后计算 FNV-1a 哈希 
 * 包含：方法名、声明类型、返回类型、参数类型、标志位等 
 * @param MethodDef 方法定义 
 * @return 方法签名哈希值 
 */
uint64_t FIrVersionSigner::GenerateMethodSignature(const FIrpMethodDefinition& MethodDef)
{
    LastError.Empty();

    uint64_t Hash = 0xcbf29ce484222325ULL;

    /* 方法定义关键字段 */
    Hash = Fnv1aHash(&MethodDef.NameStringRef, sizeof(MethodDef.NameStringRef), Hash);
    Hash = Fnv1aHash(&MethodDef.DeclaringTypeIndex, sizeof(MethodDef.DeclaringTypeIndex), Hash);
    Hash = Fnv1aHash(&MethodDef.ReturnTypeIndex, sizeof(MethodDef.ReturnTypeIndex), Hash);
    Hash = Fnv1aHash(&MethodDef.ParamCount, sizeof(MethodDef.ParamCount), Hash);
    Hash = Fnv1aHash(&MethodDef.LocalCount, sizeof(MethodDef.LocalCount), Hash);
    Hash = Fnv1aHash(&MethodDef.RegCount, sizeof(MethodDef.RegCount), Hash);
    Hash = Fnv1aHash(&MethodDef.Slot, sizeof(MethodDef.Slot), Hash);
    Hash = Fnv1aHash(&MethodDef.Flags, sizeof(MethodDef.Flags), Hash);

    /* 参数类型索引 */
    for (int32_t i = 0; i < MethodDef.ParameterTypeIndices.Num(); ++i)
    {
        Hash = Fnv1aHash(&MethodDef.ParameterTypeIndices[i], sizeof(int32_t), Hash);
    }

    /* 异常处理器数量 */
    int32_t ExHandlerCount = MethodDef.ExHandlers.Num();
    Hash = Fnv1aHash(&ExHandlerCount, sizeof(ExHandlerCount), Hash);

    /* 异常处理器关键字段 */
    for (int32_t i = 0; i < MethodDef.ExHandlers.Num(); ++i)
    {
        const FIrpExHandler& Ex = MethodDef.ExHandlers[i];
        Hash = Fnv1aHash(&Ex.TryStart, sizeof(Ex.TryStart), Hash);
        Hash = Fnv1aHash(&Ex.TryEnd, sizeof(Ex.TryEnd), Hash);
        Hash = Fnv1aHash(&Ex.HandlerStart, sizeof(Ex.HandlerStart), Hash);
        Hash = Fnv1aHash(&Ex.HandlerEnd, sizeof(Ex.HandlerEnd), Hash);
        Hash = Fnv1aHash(&Ex.CatchTypeIndex, sizeof(Ex.CatchTypeIndex), Hash);
        Hash = Fnv1aHash(&Ex.HandlerKind, sizeof(Ex.HandlerKind), Hash);
    }

    return Hash;
}

/**
 * 校验两个签名是否兼容 
 * 签名完全一致时表示兼容（类型布局未发生变化） 
 * @param OldSignature 旧签名哈希 
 * @param NewSignature 新签名哈希 
 * @return true 表示签名兼容 
 */
bool FIrVersionSigner::IsSignatureCompatible(uint64_t OldSignature, uint64_t NewSignature) const
{
    return OldSignature == NewSignature;
}

/**
 * 获取最后的错误信息 
 * @return 错误信息字符串 
 */
FString FIrVersionSigner::GetLastError() const
{
    return LastError;
}
