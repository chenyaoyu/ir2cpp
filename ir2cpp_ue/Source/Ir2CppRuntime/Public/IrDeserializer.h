#pragma once

#include "CoreMinimal.h"

/**
 * IR DLL 反序列化器
 * 从热更新 DLL 文件中加载元数据、IR 代码和字符串表
 * 参考 il2cpp 的 GlobalMetadataLoader
 */
class IR2CPPRUNTIME_API FIrDeserializer
{
public:
    /** 构造函数 */
    FIrDeserializer();
    /** 析构函数 */
    ~FIrDeserializer();

    /** 从文件加载 IR DLL */
    bool LoadFromFile(const FString& DllPath);

    /** 从内存缓冲区加载 IR DLL */
    bool LoadFromMemory(const TArray<uint8>& Data);

    /** 释放加载的数据 */
    void Reset();

    /** 获取 DLL 文件头 */
    const struct FIrpDllHeader& GetHeader() const;

    /** 获取类型定义数量 */
    int32_t GetTypeDefCount() const;

    /** 获取方法定义数量 */
    int32_t GetMethodDefCount() const;

    /** 获取字段定义数量 */
    int32_t GetFieldDefCount() const;

    /** 获取字符串表 */
    const TArray<FString>& GetStringTable() const;

    /** 通过索引获取字符串 */
    FString GetString(int32_t StringRef) const;

    /** 获取类型定义的序列化数据（按索引） */
    bool GetSerializedTypeDef(int32_t Index, struct FIrpSerializedTypeDef& OutTypeDef) const;

    /** 获取方法定义的序列化数据（按索引） */
    bool GetSerializedMethodDef(int32_t Index, struct FIrpSerializedMethodDef& OutMethodDef) const;

    /** 获取字段定义的序列化数据（按索引） */
    bool GetSerializedFieldDef(int32_t Index, struct FIrpSerializedFieldDef& OutFieldDef) const;

    /** 获取异常处理表项 */
    bool GetSerializedExHandler(int32_t Index, struct FIrpSerializedExHandler& OutExHandler) const;

    /** 获取 IR 代码段的原始数据 */
    const TArray<uint8>& GetIrCodeSection() const;

    /** 获取 IR 方法体数据（按偏移和大小） */
    bool GetIrMethodBody(int32_t Offset, int32_t Size, TArray<uint8>& OutData) const;

    /** 获取 AOT 签名哈希 */
    uint64_t GetAotSignatureHash() const;

    /** 获取反序列化错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 解析 DLL 文件头 */
    bool ParseHeader(const uint8* Data, int32_t DataSize);

    /** 解析元数据段 */
    bool ParseMetadataSection(const uint8* Data, int32_t DataSize);

    /** 解析 IR 代码段 */
    bool ParseIrCodeSection(const uint8* Data, int32_t DataSize);

    /** 解析字符串表段 */
    bool ParseStringTableSection(const uint8* Data, int32_t DataSize);

    /** 读取 int32（小端序） */
    static int32_t ReadInt32(const uint8* Data);
    /** 读取 uint32（小端序） */
    static uint32_t ReadUInt32(const uint8* Data);
    /** 读取 int64（小端序） */
    static int64_t ReadInt64(const uint8* Data);
    /** 读取 uint64（小端序） */
    static uint64_t ReadUInt64(const uint8* Data);
    /** 读取 int16（小端序） */
    static int16_t ReadInt16(const uint8* Data);
    /** 读取 uint16（小端序） */
    static uint16_t ReadUInt16(const uint8* Data);
    /** 读取 float（小端序） */
    static float ReadFloat(const uint8* Data);
    /** 读取 double（小端序） */
    static double ReadDouble(const uint8* Data);
    /** 读取 null 终止 UTF-8 字符串 */
    static FString ReadString(const uint8* Data, int32_t MaxLen);

    /** DLL 文件头 */
    FIrpDllHeader Header;
    /** 元数据段头 */
    FIrpMetadataSectionHeader MetadataSectionHeader;
    /** 序列化类型定义数组 */
    TArray<FIrpSerializedTypeDef> SerializedTypeDefs;
    /** 序列化方法定义数组 */
    TArray<FIrpSerializedMethodDef> SerializedMethodDefs;
    /** 序列化字段定义数组 */
    TArray<FIrpSerializedFieldDef> SerializedFieldDefs;
    /** 序列化异常处理表 */
    TArray<FIrpSerializedExHandler> SerializedExHandlers;
    /** 序列化泛型信息 */
    TArray<FIrpSerializedGenericInfo> SerializedGenericInfos;
    /** IR 代码段原始数据 */
    TArray<uint8> IrCodeSection;
    /** 字符串表 */
    TArray<FString> StringTable;
    /** 参数类型索引连续存储区 */
    TArray<int32_t> ParamTypeIndices;
    /** 泛型参数索引连续存储区 */
    TArray<int32_t> GenericArgIndices;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
