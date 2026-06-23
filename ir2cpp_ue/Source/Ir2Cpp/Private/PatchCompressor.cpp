#include "PatchCompressor.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMemory.h"
#include "Misc/Paths.h"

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

bool FIrPatchCompressor::CompressPatchDll(const FString& InputPath, const FString& OutputPath, EIrCompressionFormat Format, int32_t Level)
{
    /* 不压缩时直接拷贝文件 */
    if (Format == EIrCompressionFormat::None)
    {
        TArray<uint8> RawData;
        if (!FFileHelper::LoadFileToArray(RawData, *InputPath))
        {
            return false;
        }
        return FFileHelper::SaveArrayToFile(RawData, *OutputPath);
    }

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

    /* 限制压缩级别范围 */
    Level = FMath::Clamp(Level, 1, 9);

    /* 压缩原始数据 */
    TArray<uint8> CompressedData;
    bool bCompressOk = false;

    switch (Format)
    {
    case EIrCompressionFormat::Zlib:
        bCompressOk = CompressZlib(RawData.GetData(), RawData.Num(), Level, CompressedData);
        break;
    case EIrCompressionFormat::Lz4:
        bCompressOk = CompressLz4(RawData.GetData(), RawData.Num(), Level, CompressedData);
        break;
    case EIrCompressionFormat::Zstd:
        bCompressOk = CompressZstd(RawData.GetData(), RawData.Num(), Level, CompressedData);
        break;
    default:
        return false;
    }

    if (!bCompressOk || CompressedData.Num() == 0)
    {
        return false;
    }

    /* 如果压缩后数据比原始数据还大，则不压缩，直接存储原始数据 */
    if (CompressedData.Num() >= RawData.Num())
    {
        return FFileHelper::SaveArrayToFile(RawData, *OutputPath);
    }

    /* 构建压缩头 */
    FIrCompressedPatchHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));
    Header.Magic = IR2CPP_COMPRESSED_PATCH_MAGIC;
    Header.Version = IR2CPP_COMPRESSED_PATCH_VERSION;
    Header.OriginalSize = static_cast<uint32_t>(RawData.Num());
    Header.CompressedSize = static_cast<uint32_t>(CompressedData.Num());
    Header.Format = Format;
    Header.Checksum = CalculateCRC32(RawData.GetData(), RawData.Num());
    FMemory::Memzero(Header.Reserved, sizeof(Header.Reserved));

    /* 输出：压缩头 + 压缩数据 */
    int32_t TotalSize = sizeof(FIrCompressedPatchHeader) + CompressedData.Num();
    TArray<uint8> OutputData;
    OutputData.SetNumUninitialized(TotalSize);
    FMemory::Memcpy(OutputData.GetData(), &Header, sizeof(FIrCompressedPatchHeader));
    FMemory::Memcpy(OutputData.GetData() + sizeof(FIrCompressedPatchHeader), CompressedData.GetData(), CompressedData.Num());

    /* 写入输出文件 */
    return FFileHelper::SaveArrayToFile(OutputData, *OutputPath);
}

TArray<FString> FIrPatchCompressor::GetAvailableFormats()
{
    TArray<FString> Formats;

    /* zlib始终可用（UE内置） */
    Formats.Add(TEXT("Zlib"));

    /* LZ4始终可用（UE内置） */
    Formats.Add(TEXT("Lz4"));

    /* Zstd可能可用，取决于UE版本和配置 */
    Formats.Add(TEXT("Zstd"));

    return Formats;
}

float FIrPatchCompressor::EstimateCompressionRatio(const FString& InputPath, EIrCompressionFormat Format)
{
    /* 读取输入文件 */
    TArray<uint8> RawData;
    if (!FFileHelper::LoadFileToArray(RawData, *InputPath))
    {
        return 1.0f;
    }

    if (RawData.Num() == 0)
    {
        return 1.0f;
    }

    /* 对数据进行采样压缩以预估压缩比 */
    int32_t SampleSize = FMath::Min(RawData.Num(), 65536);
    TArray<uint8> CompressedSample;
    bool bCompressOk = false;

    switch (Format)
    {
    case EIrCompressionFormat::Zlib:
        bCompressOk = CompressZlib(RawData.GetData(), SampleSize, 6, CompressedSample);
        break;
    case EIrCompressionFormat::Lz4:
        bCompressOk = CompressLz4(RawData.GetData(), SampleSize, 6, CompressedSample);
        break;
    case EIrCompressionFormat::Zstd:
        bCompressOk = CompressZstd(RawData.GetData(), SampleSize, 6, CompressedSample);
        break;
    default:
        return 1.0f;
    }

    if (!bCompressOk || CompressedSample.Num() == 0)
    {
        return 1.0f;
    }

    /* 根据采样压缩比推算整体压缩比 */
    float SampleRatio = static_cast<float>(CompressedSample.Num()) / static_cast<float>(SampleSize);
    /* 加上压缩头的开销 */
    float HeaderOverhead = static_cast<float>(sizeof(FIrCompressedPatchHeader)) / static_cast<float>(RawData.Num());
    return SampleRatio + HeaderOverhead;
}

bool FIrPatchCompressor::CompressZlib(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed)
{
    /* 使用UE内置的zlib压缩 */
    int32_t CompressedSize = DataSize + (DataSize >> 12) + (DataSize >> 14) + (DataSize >> 25) + 13;
    OutCompressed.SetNumUninitialized(CompressedSize);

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

bool FIrPatchCompressor::CompressZstd(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed)
{
    /* 尝试使用UE的Zstd压缩接口，如果不支持则回退到zlib */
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

    /* Zstd不可用时回退到zlib */
    return CompressZlib(Data, DataSize, Level, OutCompressed);
}
