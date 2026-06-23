#pragma once

#include "CoreMinimal.h"

/**
 * 压缩格式枚举
 * 定义补丁 DLL 支持的压缩算法
 */
enum class EIrCompressionFormat : uint8_t
{
    None = 0,   // 不压缩
    Zlib = 1,   // zlib压缩（通用，压缩比好）
    Lz4  = 2,   // LZ4压缩（极快，压缩比一般）
    Zstd = 3,   // Zstandard压缩（快且压缩比好）
};

/**
 * 压缩配置结构体
 * 描述压缩操作的参数配置
 */
struct FIrCompressionConfig
{
    /** 压缩格式 */
    EIrCompressionFormat Format = EIrCompressionFormat::Zlib;
    /** 压缩级别（1-9，1最快9最小） */
    int32_t CompressionLevel = 6;
    /** 是否校验校验和 */
    bool bVerifyChecksum = true;
};

/**
 * 压缩补丁头结构体
 * 描述压缩后的补丁数据格式，包含原始大小、压缩大小和校验信息
 */
struct FIrCompressedPatchHeader
{
    /** 魔数 "IRCP" */
    uint32_t Magic;
    /** 版本号 */
    uint32_t Version;
    /** 原始大小 */
    uint32_t OriginalSize;
    /** 压缩后大小 */
    uint32_t CompressedSize;
    /** 压缩格式 */
    EIrCompressionFormat Format;
    /** CRC32校验和（原始数据的校验和） */
    uint32_t Checksum;
    /** 保留字段 */
    uint8_t Reserved[8];
};

/** 压缩补丁魔数 */
constexpr uint32_t IR2CPP_COMPRESSED_PATCH_MAGIC = 0x50435249;  // "IRCP"

/** 压缩补丁版本号 */
constexpr uint32_t IR2CPP_COMPRESSED_PATCH_VERSION = 1;

/**
 * 补丁压缩器
 * 负责补丁 DLL 的压缩和解压操作，支持 zlib/LZ4/Zstd 压缩格式
 * 压缩后的补丁在文件头中包含压缩信息，运行时透明解压
 */
class FIrPatchCompressor
{
public:
    /** 构造补丁压缩器 */
    FIrPatchCompressor();
    /** 析构补丁压缩器 */
    ~FIrPatchCompressor();

    /**
     * 压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Format 压缩格式
     * @param Level 压缩级别（1-9）
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    static bool Compress(const uint8* Data, int32_t DataSize, EIrCompressionFormat Format, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 解压数据
     * @param CompressedData 压缩数据指针
     * @param CompressedSize 压缩数据大小
     * @param OriginalSize 原始数据大小
     * @param OutDecompressed 输出解压数据
     * @return 解压是否成功
     */
    static bool Decompress(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed);

    /**
     * 压缩补丁DLL文件
     * @param InputPath 输入文件路径
     * @param OutputPath 输出文件路径
     * @param Format 压缩格式
     * @param Level 压缩级别（1-9）
     * @return 压缩是否成功
     */
    static bool CompressPatchDll(const FString& InputPath, const FString& OutputPath, EIrCompressionFormat Format, int32_t Level);

    /**
     * 解压补丁DLL文件
     * @param InputPath 输入文件路径
     * @param OutData 输出解压后的数据
     * @return 解压是否成功
     */
    static bool DecompressPatchDll(const FString& InputPath, TArray<uint8>& OutData);

    /**
     * 检测数据是否已压缩（检查魔数）
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @return 是否为压缩格式
     */
    static bool IsCompressed(const uint8* Data, int32_t DataSize);

    /**
     * 获取压缩比
     * @param Data 压缩数据指针（需包含压缩头）
     * @param DataSize 数据大小
     * @return 压缩比（0.0-1.0，越小压缩率越高；无效返回1.0）
     */
    static float GetCompressionRatio(const uint8* Data, int32_t DataSize);

    /**
     * 计算CRC32校验和
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @return CRC32校验和
     */
    static uint32_t CalculateCRC32(const uint8* Data, int32_t DataSize);

private:
    /**
     * 使用zlib压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    static bool CompressZlib(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 使用zlib解压数据
     * @param CompressedData 压缩数据指针
     * @param CompressedSize 压缩数据大小
     * @param OriginalSize 原始数据大小
     * @param OutDecompressed 输出解压数据
     * @return 解压是否成功
     */
    static bool DecompressZlib(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed);

    /**
     * 使用LZ4压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    static bool CompressLz4(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 使用LZ4解压数据
     * @param CompressedData 压缩数据指针
     * @param CompressedSize 压缩数据大小
     * @param OriginalSize 原始数据大小
     * @param OutDecompressed 输出解压数据
     * @return 解压是否成功
     */
    static bool DecompressLz4(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed);

    /**
     * 使用Zstd压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    static bool CompressZstd(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 使用Zstd解压数据
     * @param CompressedData 压缩数据指针
     * @param CompressedSize 压缩数据大小
     * @param OriginalSize 原始数据大小
     * @param OutDecompressed 输出解压数据
     * @return 解压是否成功
     */
    static bool DecompressZstd(const uint8* CompressedData, int32_t CompressedSize, int32_t OriginalSize, TArray<uint8>& OutDecompressed);

    /** CRC32查找表 */
    static uint32_t CRC32Table[256];
    /** CRC32查找表是否已初始化 */
    static bool bCRC32TableInitialized;

    /**
     * 初始化CRC32查找表
     */
    static void InitCRC32Table();
};
