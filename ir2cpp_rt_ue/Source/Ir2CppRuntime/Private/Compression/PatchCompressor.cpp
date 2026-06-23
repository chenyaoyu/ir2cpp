#include "Compression/PatchCompressor.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMemory.h"

/* CRC32查找表 */
uint32_t FIrPatchCompressor::CRC32Table[256];
/* CRC32查找表是否已初始化 */
bool FIrPatchCompressor::bCRC32TableInitialized = false;

FIrPatchCompressor::FIrPatchCompressor()
{
}

FIrPatchCompressor::~FIrPatchCompressor()
{
}

void FIrPatchCompressor::InitCRC32Table()
{
    if (bCRC32TableInitialized)
    {
        return;
    }

    /* 生成CRC32查找表，使用标准CRC32多项式 0xEDB88320 */
    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t Crc = i;
        for (int32_t j = 0; j < 8; ++j)
        {
            if (Crc & 1)
            {
                Crc = (Crc >> 1) ^ 0xEDB88320u;
            }
            else
            {
                Crc >>= 1;
            }
        }
        CRC32Table[i] = Crc;
    }

    bCRC32TableInitialized = true;
}

uint32_t FIrPatchCompressor::CalculateCRC32(const uint8* Data, int32_t DataSize)
{
    if (!Data || DataSize <= 0)
    {
        return 0;
    }

    InitCRC32Table();

    uint32_t Crc = 0xFFFFFFFFu;
    for (int32_t i = 0; i < DataSize; ++i)
    {
        Crc = (Crc >> 8) ^ CRC32Table[(Crc ^ Data[i]) & 0xFF];
    }
    return Crc ^ 0xFFFFFFFFu;
}

bool FIrPatchCompressor::Compress(const uint8* Data, int32_t DataSize, EIrCompressionFormat Format, int32_t Level, TArray<uint8>& OutCompressed)
{
    if (!Data || DataSize <= 0)
    {
        return false;
    }

    /* 压缩格式为None时直接拷贝原始数据 */
    if (Format == EIrCompressionFormat::None)
    {
        OutCompressed.SetNumUninitialized(DataSize);
        FMemory::Memcpy(OutCompressed.GetData(), Data, DataSize);
        return true;
    }

    /* 限制压缩级别范围 */
    Level = FMath::Clamp(Level, 1, 9);

    /* 压缩原始数据 */
    TArray<uint8> CompressedData;
    bool bCompressOk = false;

    switch (Format)
    {
    case EIrCompressionFormat::Zlib:
        bCompressOk = CompressZlib(Data, DataSize, Level, CompressedData);
        break;
    case EIrCompressionFormat::Lz4:
        bCompressOk = CompressLz4(Data, DataSize, Level, CompressedData);
        break;
    case EIrCompressionFormat::Zstd:
        bCompressOk = CompressZstd(Data, DataSize, Level, CompressedData);
        break;
    default:
        return false;
    }

    if (!bCompressOk || CompressedData.Num() == 0)
    {
        return false;
    }

    /* 如果压缩后数据比原始数据还大，则不压缩，直接存储原始数据 */
    if (static_cast<int32>(CompressedData.Num()) >= DataSize)
    {
        OutCompressed.SetNumUninitialized(DataSize);
        FMemory::Memcpy(OutCompressed.GetData(), Data, DataSize);
        return true;
    }

    /* 构建压缩头 */
    FIrCompressedPatchHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));
    Header.Magic = IR2CPP_COMPRESSED_PATCH_MAGIC;
    Header.Version = IR2CPP_COMPRESSED_PATCH_VERSION;
    Header.OriginalSize = static_cast<uint32_t>(DataSize);
    Header.CompressedSize = static_cast<uint32_t>(CompressedData.Num());
    Header.Format = Format;
    Header.Checksum = CalculateCRC32(Data, DataSize);
    FMemory::Memzero(Header.Reserved, sizeof(Header.Reserved));

    /* 输出：压缩头 + 压缩数据 */
    int32_t TotalSize = sizeof(FIrCompressedPatchHeader) + CompressedData.Num();
    OutCompressed.SetNumUninitialized(TotalSize);
    FMemory::Memcpy(OutCompressed.GetData(), &Header, sizeof(FIrCompressedPatchHeader));
    FMemory::Memcpy(OutCompressed.GetData() + sizeof(FIrCompressedPatchHeader), CompressedData.GetData(), CompressedData.Num());

    return true;
}

bool FIrPatchCompressor::Decompress(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed)
{
    if (!CompressedData || CompressedSize <= 0 || OriginalSize <= 0)
    {
        return false;
    }

    /* 检查是否包含压缩头 */
    if (CompressedSize < static_cast<int32>(sizeof(FIrCompressedPatchHeader)))
    {
        /* 数据太小不可能是压缩格式，直接拷贝 */
        OutDecompressed.SetNumUninitialized(CompressedSize);
        FMemory::Memcpy(OutDecompressed.GetData(), CompressedData, CompressedSize);
        return true;
    }

    /* 读取压缩头 */
    FIrCompressedPatchHeader Header;
    FMemory::Memcpy(&Header, CompressedData, sizeof(FIrCompressedPatchHeader));

    /* 校验魔数 */
    if (Header.Magic != IR2CPP_COMPRESSED_PATCH_MAGIC)
    {
        /* 不是压缩格式，直接拷贝原始数据 */
        OutDecompressed.SetNumUninitialized(CompressedSize);
        FMemory::Memcpy(OutDecompressed.GetData(), CompressedData, CompressedSize);
        return true;
    }

    /* 校验版本 */
    if (Header.Version != IR2CPP_COMPRESSED_PATCH_VERSION)
    {
        return false;
    }

    /* 校验压缩数据大小 */
    int32_t ExpectedCompressedSize = static_cast<int32>(Header.CompressedSize);
    if (sizeof(FIrCompressedPatchHeader) + ExpectedCompressedSize > CompressedSize)
    {
        return false;
    }

    /* 解压数据 */
    const uint8* PayloadData = CompressedData + sizeof(FIrCompressedPatchHeader);
    bool bDecompressOk = false;

    switch (Header.Format)
    {
    case EIrCompressionFormat::Zlib:
        bDecompressOk = DecompressZlib(PayloadData, ExpectedCompressedSize, static_cast<int32>(Header.OriginalSize), OutDecompressed);
        break;
    case EIrCompressionFormat::Lz4:
        bDecompressOk = DecompressLz4(PayloadData, ExpectedCompressedSize, static_cast<int32>(Header.OriginalSize), OutDecompressed);
        break;
    case EIrCompressionFormat::Zstd:
        bDecompressOk = DecompressZstd(PayloadData, ExpectedCompressedSize, static_cast<int32>(Header.OriginalSize), OutDecompressed);
        break;
    case EIrCompressionFormat::None:
    default:
        /* 无压缩，直接拷贝 */
        OutDecompressed.SetNumUninitialized(ExpectedCompressedSize);
        FMemory::Memcpy(OutDecompressed.GetData(), PayloadData, ExpectedCompressedSize);
        bDecompressOk = true;
        break;
    }

    if (!bDecompressOk)
    {
        return false;
    }

    /* 校验CRC32 */
    uint32_t CalculatedCrc = CalculateCRC32(OutDecompressed.GetData(), OutDecompressed.Num());
    if (CalculatedCrc != Header.Checksum)
    {
        OutDecompressed.Empty();
        return false;
    }

    return true;
}

bool FIrPatchCompressor::CompressPatchDll(const FString& InputPath, const FString& OutputPath, EIrCompressionFormat Format, int32_t Level)
{
    /* 读取输入文件 */
    TArray<uint8> RawData;
    if (!FFileHelper::LoadFileToArray(RawData, *InputPath))
    {
        return false;
    }

    if (RawData.Num() == 0)
    {
        return false;
    }

    /* 压缩数据 */
    TArray<uint8> CompressedData;
    if (!Compress(RawData.GetData(), RawData.Num(), Format, Level, CompressedData))
    {
        return false;
    }

    /* 写入输出文件 */
    if (!FFileHelper::SaveArrayToFile(CompressedData, *OutputPath))
    {
        return false;
    }

    return true;
}

bool FIrPatchCompressor::DecompressPatchDll(const FString& InputPath, TArray<uint8>& OutData)
{
    /* 读取输入文件 */
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *InputPath))
    {
        return false;
    }

    if (FileData.Num() == 0)
    {
        return false;
    }

    /* 检测是否为压缩格式 */
    if (!IsCompressed(FileData.GetData(), FileData.Num()))
    {
        /* 非压缩格式，直接返回原始数据 */
        OutData = MoveTemp(FileData);
        return true;
    }

    /* 读取压缩头获取原始大小 */
    FIrCompressedPatchHeader Header;
    FMemory::Memcpy(&Header, FileData.GetData(), sizeof(FIrCompressedPatchHeader));

    /* 解压数据 */
    return Decompress(FileData.GetData(), FileData.Num(), static_cast<int32>(Header.OriginalSize), OutData);
}

bool FIrPatchCompressor::IsCompressed(const uint8* Data, int32_t DataSize)
{
    if (!Data || DataSize < static_cast<int32>(sizeof(FIrCompressedPatchHeader)))
    {
        return false;
    }

    /* 检查压缩头魔数 */
    FIrCompressedPatchHeader Header;
    FMemory::Memcpy(&Header, Data, sizeof(FIrCompressedPatchHeader));

    return (Header.Magic == IR2CPP_COMPRESSED_PATCH_MAGIC && Header.Version == IR2CPP_COMPRESSED_PATCH_VERSION);
}

float FIrPatchCompressor::GetCompressionRatio(const uint8* Data, int32_t DataSize)
{
    if (!Data || DataSize < static_cast<int32>(sizeof(FIrCompressedPatchHeader)))
    {
        return 1.0f;
    }

    FIrCompressedPatchHeader Header;
    FMemory::Memcpy(&Header, Data, sizeof(FIrCompressedPatchHeader));

    if (Header.Magic != IR2CPP_COMPRESSED_PATCH_MAGIC)
    {
        return 1.0f;
    }

    if (Header.OriginalSize == 0)
    {
        return 1.0f;
    }

    return static_cast<float>(Header.CompressedSize + sizeof(FIrCompressedPatchHeader)) / static_cast<float>(Header.OriginalSize);
}

bool FIrPatchCompressor::CompressZlib(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed)
{
    /* 使用UE内置的zlib压缩 */
    int32_t CompressedSize = DataSize + (DataSize >> 12) + (DataSize >> 14) + (DataSize >> 25) + 13;
    OutCompressed.SetNumUninitialized(CompressedSize);

    /* 使用UE的压缩接口 */
    int32_t Flags = Level;
    bool bResult = FCompression::CompressMemory(
        NAME_Zlib,
        OutCompressed.GetData(),
        CompressedSize,
        Data,
        DataSize,
        Flags);

    if (!bResult || CompressedSize <= 0)
    {
        OutCompressed.Empty();
        return false;
    }

    OutCompressed.SetNum(CompressedSize);
    return true;
}

bool FIrPatchCompressor::DecompressZlib(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed)
{
    /* 使用UE内置的zlib解压 */
    OutDecompressed.SetNumUninitialized(OriginalSize);

    bool bResult = FCompression::DecompressMemory(
        NAME_Zlib,
        OutDecompressed.GetData(),
        OriginalSize,
        CompressedData,
        CompressedSize);

    if (!bResult)
    {
        OutDecompressed.Empty();
        return false;
    }

    return true;
}

bool FIrPatchCompressor::CompressLz4(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed)
{
    /* 使用UE的LZ4压缩接口 */
    int32_t CompressedSize = FCompression::CompressMemoryBound(NAME_LZ4, DataSize);
    OutCompressed.SetNumUninitialized(CompressedSize);

    bool bResult = FCompression::CompressMemory(
        NAME_LZ4,
        OutCompressed.GetData(),
        CompressedSize,
        Data,
        DataSize,
        Level);

    if (!bResult || CompressedSize <= 0)
    {
        OutCompressed.Empty();
        return false;
    }

    OutCompressed.SetNum(CompressedSize);
    return true;
}

bool FIrPatchCompressor::DecompressLz4(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed)
{
    /* 使用UE的LZ4解压接口 */
    OutDecompressed.SetNumUninitialized(OriginalSize);

    bool bResult = FCompression::DecompressMemory(
        NAME_LZ4,
        OutDecompressed.GetData(),
        OriginalSize,
        CompressedData,
        CompressedSize);

    if (!bResult)
    {
        OutDecompressed.Empty();
        return false;
    }

    return true;
}

bool FIrPatchCompressor::CompressZstd(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed)
{
    /* 尝试使用UE的Zstd压缩接口，如果不支持则回退到zlib */
    if (FCompression::GetCompressionFormat(NAME_Zstd) != ECompressionFlags::COMPRESS_NoFlags ||
        FCompression::CompressMemoryBound(NAME_Zstd, DataSize) > 0)
    {
        int32_t CompressedSize = FCompression::CompressMemoryBound(NAME_Zstd, DataSize);
        if (CompressedSize > 0)
        {
            OutCompressed.SetNumUninitialized(CompressedSize);

            bool bResult = FCompression::CompressMemory(
                NAME_Zstd,
                OutCompressed.GetData(),
                CompressedSize,
                Data,
                DataSize,
                Level);

            if (bResult && CompressedSize > 0)
            {
                OutCompressed.SetNum(CompressedSize);
                return true;
            }

            OutCompressed.Empty();
        }
    }

    /* Zstd不可用时回退到zlib */
    return CompressZlib(Data, DataSize, Level, OutCompressed);
}

bool FIrPatchCompressor::DecompressZstd(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed)
{
    /* 尝试使用UE的Zstd解压接口，如果不支持则回退到zlib */
    OutDecompressed.SetNumUninitialized(OriginalSize);

    bool bResult = FCompression::DecompressMemory(
        NAME_Zstd,
        OutDecompressed.GetData(),
        OriginalSize,
        CompressedData,
        CompressedSize);

    if (bResult)
    {
        return true;
    }

    /* Zstd不可用时回退到zlib */
    OutDecompressed.Empty();
    return DecompressZlib(CompressedData, CompressedSize, OriginalSize, OutDecompressed);
}
