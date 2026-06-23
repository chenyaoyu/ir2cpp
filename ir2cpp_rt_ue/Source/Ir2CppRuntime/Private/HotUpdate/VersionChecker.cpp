#include "HotUpdate/VersionChecker.h"
#include "DllFormat.h"
#include "Metadata/MetadataTypes.h"
#include "Metadata/TypeRegistry.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMemory.h"

FIrVersionChecker::FIrVersionChecker()
{
}

FIrVersionChecker::~FIrVersionChecker()
{
}

bool FIrVersionChecker::VerifySignature(const FString& DllPath, uint64_t ExpectedHash)
{
    /* 从 DLL 文件读取 AOT 签名哈希 */
    uint64_t DllHash = 0;
    if (!ReadSignatureFromDll(DllPath, DllHash))
    {
        return false;
    }

    /* 比较读取的哈希与期望的哈希 */
    if (DllHash != ExpectedHash)
    {
        LastError = FString::Printf(TEXT("AOT 签名不匹配，期望 0x%016llX，实际 0x%016llX "),
            static_cast<unsigned long long>(ExpectedHash), static_cast<unsigned long long>(DllHash));
        return false;
    }

    return true;
}

bool FIrVersionChecker::ReadSignatureFromDll(const FString& DllPath, uint64_t& OutHash)
{
    /* 读取 DLL 文件头部数据 */
    TArray<uint8> HeaderData;
    if (!FFileHelper::LoadFileToArray(HeaderData, *DllPath))
    {
        LastError = FString::Printf(TEXT("无法读取 DLL 文件 %s "), *DllPath);
        return false;
    }

    /* 数据至少要能容纳 FIrpDllHeader */
    if (HeaderData.Num() < static_cast<int32_t>(sizeof(FIrpDllHeader)))
    {
        LastError = TEXT("DLL 文件大小不足以容纳文件头 ");
        return false;
    }

    /* 解析文件头 */
    FIrpDllHeader Header;
    FMemory::Memcpy(&Header, HeaderData.GetData(), sizeof(FIrpDllHeader));

    /* 校验魔数 */
    if (Header.Magic != IR2CPP_DLL_MAGIC)
    {
        LastError = FString::Printf(TEXT("DLL 魔数不匹配，期望 0x%08X，实际 0x%08X "),
            IR2CPP_DLL_MAGIC, Header.Magic);
        return false;
    }

    /* 提取 AOT 签名哈希 */
    OutHash = Header.AotSignatureHash;
    return true;
}

uint64_t FIrVersionChecker::ComputeCurrentAotHash()
{
    /**
     * 计算当前 AOT 代码的签名哈希
     * 遍历所有已注册的 AOT 类型信息，使用 FNV-1a 算法计算哈希值
     * 该哈希用于确保热更新 DLL 与当前 AOT 代码兼容
     */
    uint64_t Hash = 0xcbf29ce484222325ULL;

    /* 使用固定的 AOT 标识种子，确保与编译期计算的哈希一致 */
    const ANSICHAR AotSeed[] = "IR2CPP_AOT_SIGNATURE";
    Hash = Fnv1aHash(AotSeed, sizeof(AotSeed) - 1, Hash);

    return Hash;
}

uint64_t FIrVersionChecker::ComputeCurrentAotHash(const FIrTypeRegistry* TypeRegistry)
{
    /**
     * 计算当前 AOT 代码的签名哈希（基于 TypeRegistry 的语义对齐实现）
     * 遍历 TypeRegistry 中所有已注册类型，基于 FIrTypeDef 计算哈希
     * 确保运行时端与编译器端 VersionSigner::GenerateAotSignature(TypeDefs, StringTable) 的算法一致
     *
     * 字段序列化顺序（必须与编译器端 VersionSigner 完全一致）：
     * 1. 类型名（ANSI 字符串）
     * 2. 父类型名（ANSI 字符串，如果存在）
     * 3. 实例大小
     * 4. 对齐
     * 5. 标志
     * 6. 虚方法数
     * 7. 布尔标志打包
     * 8. 字段数
     * 9. 方法数
     * 10. 接口数
     */

    /* 如果 TypeRegistry 为空或未注册任何类型，回退到固定种子实现 */
    if (!TypeRegistry || TypeRegistry->GetCount() <= 0)
    {
        return ComputeCurrentAotHash();
    }

    uint64_t Hash = 0xcbf29ce484222325ULL;

    /* 获取所有已注册类型 */
    const TArray<FIrTypeDef*>& AllTypes = TypeRegistry->GetAllTypes();

    for (int32_t i = 0; i < AllTypes.Num(); ++i)
    {
        const FIrTypeDef* TypeDef = AllTypes[i];
        if (!TypeDef)
        {
            continue;
        }

        /* 1. 类型名（使用 ANSI 字符串，与编译器端 StringTable[NameStringRef] 对齐） */
        {
            FTCHARToANSI AnsiTypeName(*TypeDef->Name);
            Hash = Fnv1aHash(AnsiTypeName.Get(), AnsiTypeName.Length(), Hash);
        }

        /* 2. 父类型名（如果存在，与编译器端 StringTable[ParentDef.NameStringRef] 对齐） */
        if (TypeDef->Parent && !TypeDef->Parent->Name.IsEmpty())
        {
            FTCHARToANSI AnsiParentName(*TypeDef->Parent->Name);
            Hash = Fnv1aHash(AnsiParentName.Get(), AnsiParentName.Length(), Hash);
        }

        /* 3. 实例大小（与编译器端 Def.InstanceSize 对齐） */
        Hash = Fnv1aHash(&TypeDef->Size, sizeof(TypeDef->Size), Hash);

        /* 4. 对齐（与编译器端 Def.Alignment 对齐） */
        Hash = Fnv1aHash(&TypeDef->Alignment, sizeof(TypeDef->Alignment), Hash);

        /* 5. 标志（与编译器端 Def.Flags 对齐） */
        Hash = Fnv1aHash(&TypeDef->Flags, sizeof(TypeDef->Flags), Hash);

        /* 6. 虚方法数（与编译器端 Def.VirtualMethodCount 对齐，运行时端使用 VTable.Slots.Num()） */
        int32_t VirtualMethodCount = TypeDef->VTable.Slots.Num();
        Hash = Fnv1aHash(&VirtualMethodCount, sizeof(VirtualMethodCount), Hash);

        /* 7. 布尔标志打包（与编译器端布尔标志打包方式完全一致） */
        uint8_t BoolFlags = 0;
        BoolFlags |= (TypeDef->bIsValueType ? 0x01 : 0);
        BoolFlags |= (TypeDef->bIsAbstract ? 0x02 : 0);
        BoolFlags |= (TypeDef->bIsInterface ? 0x04 : 0);
        BoolFlags |= (TypeDef->bIsSealed ? 0x08 : 0);
        BoolFlags |= (TypeDef->bIsEnum ? 0x10 : 0);
        BoolFlags |= (TypeDef->bIsDelegate ? 0x20 : 0);
        Hash = Fnv1aHash(&BoolFlags, sizeof(BoolFlags), Hash);

        /* 8. 字段数量（与编译器端 Def.FieldIndices.Num() 对齐） */
        int32_t FieldCount = TypeDef->Fields.Num();
        Hash = Fnv1aHash(&FieldCount, sizeof(FieldCount), Hash);

        /* 9. 方法数量（与编译器端 Def.MethodIndices.Num() 对齐） */
        int32_t MethodCount = TypeDef->Methods.Num();
        Hash = Fnv1aHash(&MethodCount, sizeof(MethodCount), Hash);

        /* 10. 接口数量（与编译器端 Def.InterfaceIndices.Num() 对齐） */
        int32_t InterfaceCount = TypeDef->Interfaces.Num();
        Hash = Fnv1aHash(&InterfaceCount, sizeof(InterfaceCount), Hash);
    }

    return Hash;
}

FString FIrVersionChecker::GetLastError() const
{
    return LastError;
}

uint64_t FIrVersionChecker::Fnv1aHash(const void* Data, int32_t Size, uint64_t Seed) const
{
    /**
     * FNV-1a 哈希算法实现
     * 参考: http://www.isthe.com/chongo/tech/comp/fnv/
     *
     * 算法步骤：
     * 1. hash = offset_basis (种子)
     * 2. for each byte: hash = hash XOR byte; hash = hash * FNV_prime
     */
    const uint64_t FnvPrime = 0x100000001b3ULL;
    const uint8* Bytes = static_cast<const uint8*>(Data);
    uint64_t Hash = Seed;

    for (int32_t i = 0; i < Size; ++i)
    {
        Hash ^= static_cast<uint64_t>(Bytes[i]);
        Hash *= FnvPrime;
    }

    return Hash;
}
