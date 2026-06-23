#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

/**
 * 压缩格式枚举
 * 定义补丁 DLL 支持的压缩算法（编译器端版本）
 */
enum class EIrCompressionFormat : uint8_t
{
    None = 0,   // 不压缩
    Zlib = 1,   // zlib压缩（通用，压缩比好）
    Lz4  = 2,   // LZ4压缩（极快，压缩比一般）
    Zstd = 3,   // Zstandard压缩（快且压缩比好）
};

/**
 * 补丁压缩器（编译器端版本）
 * 负责在编译打包阶段对补丁 DLL 进行压缩
 * 支持预估压缩比和获取可用压缩格式
 */
class IR2CPP_API FIrPatchCompressor
{
public:
    /** 构造补丁压缩器 */
    FIrPatchCompressor();
    /** 析构补丁压缩器 */
    ~FIrPatchCompressor();

    /**
     * 压缩补丁DLL文件
     * @param InputPath 输入文件路径
     * @param OutputPath 输出文件路径
     * @param Format 压缩格式
     * @param Level 压缩级别（1-9，1最快9最小）
     * @return 压缩是否成功
     */
    bool CompressPatchDll(const FString& InputPath, const FString& OutputPath, EIrCompressionFormat Format, int32_t Level);

    /**
     * 获取可用压缩格式列表
     * @return 可用压缩格式名称列表
     */
    TArray<FString> GetAvailableFormats();

    /**
     * 预估压缩比
     * @param InputPath 输入文件路径
     * @param Format 压缩格式
     * @return 预估压缩比（0.0-1.0，越小压缩率越高；失败返回1.0）
     */
    float EstimateCompressionRatio(const FString& InputPath, EIrCompressionFormat Format);

private:
    /**
     * 使用zlib压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    bool CompressZlib(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 使用LZ4压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    bool CompressLz4(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 使用Zstd压缩数据
     * @param Data 原始数据指针
     * @param DataSize 原始数据大小
     * @param Level 压缩级别
     * @param OutCompressed 输出压缩数据
     * @return 压缩是否成功
     */
    bool CompressZstd(const uint8* Data, int32_t DataSize, int32_t Level, TArray<uint8>& OutCompressed);

    /**
     * 计算CRC32校验和
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @return CRC32校验和
     */
    static uint32_t CalculateCRC32(const uint8* Data, int32_t DataSize);

    /** CRC32查找表 */
    static uint32_t CRC32Table[256];
    /** CRC32查找表是否已初始化 */
    static bool bCRC32TableInitialized;

    /**
     * 初始化CRC32查找表
     */
    static void InitCRC32Table();
};

/**
 * 压缩补丁头结构体（编译器端版本）
 * 描述压缩后的补丁数据格式，与运行时端保持一致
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
