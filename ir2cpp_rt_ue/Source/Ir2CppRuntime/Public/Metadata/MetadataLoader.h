#pragma once

#include "CoreMinimal.h"

class FIrMetadataContext;

/**
 * 元数据加载结果
 */
enum class EIrMetadataLoadResult : uint8_t
{
    Success = 0,          // 加载成功
    InvalidFormat = 1,    // 格式无效
    VersionMismatch = 2,  // 版本不匹配
    CorruptData = 3,      // 数据损坏
    OutOfMemory = 4,      // 内存不足
};

/**
 * 元数据加载器
 * 解析热更新 DLL 的元数据段，构建运行时元数据上下文
 */
class FIrMetadataLoader
{
public:
    /** 构造函数 */
    FIrMetadataLoader();
    /** 析构函数 */
    ~FIrMetadataLoader();

    /** 从二进制数据加载元数据 */
    EIrMetadataLoadResult LoadFromMemory(const uint8* Data, int32_t Size, FIrMetadataContext& OutContext);

    /** 从文件加载元数据 */
    EIrMetadataLoadResult LoadFromFile(const FString& FilePath, FIrMetadataContext& OutContext);

    /** 获取加载错误信息 */
    FString GetLastError() const;

private:
    /** 解析 DLL 文件头 */
    bool ParseHeader(const uint8* Data, int32_t Size);
    /** 解析元数据段 */
    bool ParseMetadataSection(const uint8* Data, const struct FIrpDllHeader& Header, FIrMetadataContext& OutContext);
    /** 解析类型定义数组 */
    bool ParseTypeDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext);
    /** 解析方法定义数组 */
    bool ParseMethodDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext);
    /** 解析字段定义数组 */
    bool ParseFieldDefs(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext);
    /** 解析异常处理表 */
    bool ParseExTables(const uint8* Data, int32_t Offset, int32_t Count, FIrMetadataContext& OutContext);
    /** 解析字符串表 */
    bool ParseStringTable(const uint8* Data, int32_t Offset, int32_t Size, FIrMetadataContext& OutContext);
    /** 解析 IR 代码段 */
    bool ParseIrCodeSection(const uint8* Data, int32_t Offset, int32_t Size, FIrMetadataContext& OutContext);

    /** 设置错误信息 */
    void SetError(const FString& Error);

    /** 最后的错误信息 */
    FString LastError;
    /** 解析后的 DLL 头 */
    struct FIrpDllHeader ParsedHeader;
    /** IR 代码段基指针（指向加载的内存区域内部，不拥有） */
    const uint8* IrCodeBase = nullptr;
    /** 字符串表基指针（指向加载的内存区域内部，不拥有） */
    const uint8* StringTableBase = nullptr;
    /** 字符串表各条目的偏移和长度 */
    TArray<int32_t> StringOffsets;
    /** 参数类型索引表（方法间共享） */
    TArray<int32_t> ParamTypeIndices;
    /** 接口索引表（类型间共享） */
    TArray<int32_t> InterfaceIndices;
    /** 泛型参数索引表（类型间共享） */
    TArray<int32_t> GenericArgIndices;
};
