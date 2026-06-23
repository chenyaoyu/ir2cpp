#include "DllPackager.h"
#include "IrSerializer.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "IrNameKey.h"
#include "VersionSigner.h"
#include "HAL/PlatformFileManager.h"

/**
 * 构造函数 
 */
FIrDllPackager::FIrDllPackager()
{
}

/**
 * 析构函数 
 */
FIrDllPackager::~FIrDllPackager()
{
}

/**
 * 构建文件头 
 * 根据各段大小和数量信息构建 FIrpDllHeader
 * @param MetadataSize 元数据段大小 
 * @param IrCodeSize IR 代码段大小 
 * @param StringTableSize 字符串表大小 
 * @param TypeDefCount 类型定义数量 
 * @param MethodDefCount 方法定义数量 
 * @param FieldDefCount 字段定义数量 
 * @param AotSignatureHash AOT 签名哈希 
 * @return 构建好的文件头 
 */
FIrpDllHeader FIrDllPackager::BuildHeader(
    uint32_t MetadataSize, uint32_t IrCodeSize, uint32_t StringTableSize,
    uint32_t TypeDefCount, uint32_t MethodDefCount, uint32_t FieldDefCount,
    uint64_t AotSignatureHash) const
{
    FIrpDllHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));

    Header.Magic = IR2CPP_DLL_MAGIC;
    Header.Version = IR2CPP_DLL_VERSION;
    Header.AotSignatureHash = AotSignatureHash;

    /* 计算各段偏移：文件头紧接在 FIrpDllHeader 之后 */
    const uint32_t HeaderSize = sizeof(FIrpDllHeader);
    Header.MetadataOffset = HeaderSize;
    Header.MetadataSize = MetadataSize;

    Header.IrCodeOffset = Header.MetadataOffset + MetadataSize;
    Header.IrCodeSize = IrCodeSize;

    Header.StringTableOffset = Header.IrCodeOffset + IrCodeSize;
    Header.StringTableSize = StringTableSize;

    Header.TotalSize = Header.StringTableOffset + StringTableSize;

    Header.TypeDefCount = TypeDefCount;
    Header.MethodDefCount = MethodDefCount;
    Header.FieldDefCount = FieldDefCount;

    /* 异常表和泛型信息数量暂设为 0，由元数据段内部携带 */
    Header.ExTableCount = 0;
    Header.GenericInfoCount = 0;

    return Header;
}

/**
 * 打包热更新 DLL
 * 流程： 
 *   1. 序列化元数据段（TypeDefs + MethodDefs + FieldDefs + ExHandlers） 
 *   2. 序列化 IR 代码段（所有方法的字节码） 
 *   3. 序列化字符串表 
 *   4. 构建文件头 
 *   5. 按偏移拼接并写入文件 
 * @param TypeDefs 类型定义数组 
 * @param MethodDefs 方法定义数组 
 * @param FieldDefs 字段定义数组 
 * @param IrMethods IR 方法数组 
 * @param StringTable 字符串表 
 * @param AotSignatureHash AOT 签名哈希 
 * @param OutputPath 输出文件路径 
 * @return true 表示打包成功 
 */
bool FIrDllPackager::Package(
    const TArray<FIrpTypeDefinition>& TypeDefs,
    const TArray<FIrpMethodDefinition>& MethodDefs,
    const TArray<FIrpFieldDefinition>& FieldDefs,
    const TArray<FIrpMethod>& IrMethods,
    const TArray<FString>& StringTable,
    uint64_t AotSignatureHash,
    const FString& OutputPath)
{
    Errors.Reset();

    /* ===== 步骤 0：序列化 IR 代码段（需要先计算各方法体的偏移） ===== */
    FIrSerializer IrSerializer;
    TArray<uint8> IrCodeData;

    /* IR 代码段头：方法数量 */
    {
        int32_t MethodCount = IrMethods.Num();
        const uint8_t* CountBytes = reinterpret_cast<const uint8_t*>(&MethodCount);
        for (int32_t i = 0; i < 4; ++i)
        {
            IrCodeData.Add(CountBytes[i]);
        }
    }

    /* 逐个序列化方法体，同时记录每个方法体在 IR 代码段中的偏移 */
    TArray<int32_t> MethodBodyOffsets;
    MethodBodyOffsets.SetNum(IrMethods.Num());
    for (int32_t i = 0; i < IrMethods.Num(); ++i)
    {
        /* 记录方法体在 IR 代码段中的偏移（相对于 IR 代码段起始） */
        MethodBodyOffsets[i] = IrCodeData.Num();

        if (!IrSerializer.SerializeIrMethod(IrMethods[i], IrCodeData))
        {
            Errors.Append(IrSerializer.GetErrors());
            Errors.Add(FString::Printf(TEXT("序列化 IR 方法 %d 失败"), i));
            return false;
        }
    }

    /* 创建可修改的 MethodDefs 副本，更新 IrCodeOffset */
    TArray<FIrpMethodDefinition> MutableMethodDefs = MethodDefs;
    for (int32_t i = 0; i < IrMethods.Num() && i < MutableMethodDefs.Num(); ++i)
    {
        /* IrMethods 与 MethodDefs 按索引对应 */
        if (MutableMethodDefs[i].IrCodeOffset == INDEX_NONE)
        {
            /* 设置为 IR 代码段内的偏移（跳过 4 字节的方法数量头） */
            MutableMethodDefs[i].IrCodeOffset = MethodBodyOffsets[i];
            MutableMethodDefs[i].IrCodeSize = IrCodeData.Num() - MethodBodyOffsets[i];
        }
    }

    /* ===== 步骤 1：序列化元数据段 ===== */
    FIrSerializer MetaSerializer;
    TArray<uint8> MetadataData;

    /* 写入元数据段头 */
    FIrpMetadataSectionHeader MetaSectionHeader;
    FMemory::Memzero(&MetaSectionHeader, sizeof(MetaSectionHeader));

    /* 先预留元数据段头的空间，后面回填偏移 */
    int32_t MetaSectionHeaderOffset = MetadataData.Num();
    for (int32_t i = 0; i < sizeof(FIrpMetadataSectionHeader); ++i)
    {
        MetadataData.Add(0);
    }

    /* 序列化类型定义 */
    MetaSectionHeader.TypeDefsOffset = MetadataData.Num();
    if (!MetaSerializer.SerializeTypeDefs(TypeDefs, MetadataData))
    {
        Errors.Append(MetaSerializer.GetErrors());
        Errors.Add(TEXT("序列化类型定义失败"));
        return false;
    }

    /* 序列化方法定义（使用更新了 IrCodeOffset 的副本） */
    MetaSectionHeader.MethodDefsOffset = MetadataData.Num();
    if (!MetaSerializer.SerializeMethodDefs(MutableMethodDefs, MetadataData))
    {
        Errors.Append(MetaSerializer.GetErrors());
        Errors.Add(TEXT("序列化方法定义失败"));
        return false;
    }

    /* 序列化字段定义 */
    MetaSectionHeader.FieldDefsOffset = MetadataData.Num();
    if (!MetaSerializer.SerializeFieldDefs(FieldDefs, MetadataData))
    {
        Errors.Append(MetaSerializer.GetErrors());
        Errors.Add(TEXT("序列化字段定义失败"));
        return false;
    }

    /* 收集所有异常处理器并序列化 */
    TArray<FIrpExHandler> AllExHandlers;
    for (int32_t i = 0; i < MutableMethodDefs.Num(); ++i)
    {
        for (int32_t j = 0; j < MutableMethodDefs[i].ExHandlers.Num(); ++j)
        {
            AllExHandlers.Add(MutableMethodDefs[i].ExHandlers[j]);
        }
    }
    MetaSectionHeader.ExTablesOffset = MetadataData.Num();
    if (!MetaSerializer.SerializeExHandlers(AllExHandlers, MetadataData))
    {
        Errors.Append(MetaSerializer.GetErrors());
        Errors.Add(TEXT("序列化异常处理表失败"));
        return false;
    }

    /* 泛型信息段偏移（暂无泛型信息，设为当前偏移） */
    MetaSectionHeader.GenericInfosOffset = MetadataData.Num();

    /* 回填元数据段头 */
    FMemory::Memcpy(
        MetadataData.GetData() + MetaSectionHeaderOffset,
        &MetaSectionHeader,
        sizeof(FIrpMetadataSectionHeader)
    );

    /* ===== 步骤 3：序列化字符串表 ===== */
    FIrSerializer StrSerializer;
    TArray<uint8> StringTableData;

    if (!StrSerializer.SerializeStringTable(StringTable, StringTableData))
    {
        Errors.Append(StrSerializer.GetErrors());
        Errors.Add(TEXT("序列化字符串表失败"));
        return false;
    }

    /* ===== 步骤 4：构建文件头 ===== */
    uint32_t MetadataSize = static_cast<uint32_t>(MetadataData.Num());
    uint32_t IrCodeSize = static_cast<uint32_t>(IrCodeData.Num());
    uint32_t StringTableSize = static_cast<uint32_t>(StringTableData.Num());

    FIrpDllHeader Header = BuildHeader(
        MetadataSize, IrCodeSize, StringTableSize,
        static_cast<uint32_t>(TypeDefs.Num()),
        static_cast<uint32_t>(MethodDefs.Num()),
        static_cast<uint32_t>(FieldDefs.Num()),
        AotSignatureHash
    );

    /* 统计异常处理器总数 */
    Header.ExTableCount = static_cast<uint32_t>(AllExHandlers.Num());

    /* ===== 步骤 5：写入文件 ===== */
    IFileManager& FileManager = IFileManager::Get();
    IFileHandle* FileHandle = FileManager.CreateFileWriter(*OutputPath);
    if (!FileHandle)
    {
        Errors.Add(FString::Printf(TEXT("无法创建输出文件：%s"), *OutputPath));
        return false;
    }

    /* 写入文件头 */
    FileHandle->Write(reinterpret_cast<const uint8_t*>(&Header), sizeof(FIrpDllHeader));

    /* 写入元数据段 */
    if (MetadataData.Num() > 0)
    {
        FileHandle->Write(MetadataData.GetData(), MetadataData.Num());
    }

    /* 写入 IR 代码段 */
    if (IrCodeData.Num() > 0)
    {
        FileHandle->Write(IrCodeData.GetData(), IrCodeData.Num());
    }

    /* 写入字符串表 */
    if (StringTableData.Num() > 0)
    {
        FileHandle->Write(StringTableData.GetData(), StringTableData.Num());
    }

    delete FileHandle;

    return true;
}

/**
 * 获取打包错误信息 
 * @return 错误信息列表 
 */
const TArray<FString>& FIrDllPackager::GetErrors() const
{
    return Errors;
}
