#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

/**
 * 补丁签名生成器
 * 负责为补丁 DLL 生成签名和哈希，确保补丁的来源和完整性
 * 支持 HMAC-SHA256 和 RSA-SHA256 两种签名模式
 */
class IR2CPP_API FIrPatchSigner
{
public:
    /** 构造函数 */
    FIrPatchSigner();
    /** 析构函数 */
    ~FIrPatchSigner();

    /**
     * 签名补丁数据
     * 根据指定的验证模式对补丁数据进行签名
     * @param PatchData 补丁数据（包含文件头，签名将写入文件头）
     * @param PrivateKey RSA 私钥数据（RSA 模式使用）
     * @return 签名是否成功
     */
    bool SignPatch(TArray<uint8>& PatchData, const TArray<uint8>& PrivateKey);

    /**
     * 计算并嵌入 SHA256 哈希
     * 计算补丁数据（不含签名和哈希字段）的 SHA256 哈希，写入文件头
     * @param PatchData 补丁数据（包含文件头，哈希将写入文件头）
     * @return 嵌入是否成功
     */
    bool EmbedHash(TArray<uint8>& PatchData);

    /**
     * HMAC 签名
     * 使用 HMAC 密钥对补丁数据进行签名，签名写入文件头
     * @param PatchData 补丁数据（包含文件头，签名将写入文件头）
     * @param HmacKey HMAC 密钥
     * @return 签名是否成功
     */
    bool SignHmac(TArray<uint8>& PatchData, const TArray<uint8>& HmacKey);

    /**
     * RSA 签名
     * 使用 RSA 私钥对补丁数据进行签名，签名写入文件头
     * @param PatchData 补丁数据（包含文件头，签名将写入文件头）
     * @param PrivateKey RSA 私钥数据
     * @return 签名是否成功
     */
    bool SignRsa(TArray<uint8>& PatchData, const TArray<uint8>& PrivateKey);

    /**
     * 生成 RSA 密钥对
     * @param OutPublicKey 输出公钥
     * @param OutPrivateKey 输出私钥
     * @param KeySize 密钥位数（如 2048, 4096）
     * @return 生成是否成功
     */
    bool GenerateKeyPair(TArray<uint8>& OutPublicKey, TArray<uint8>& OutPrivateKey, int32_t KeySize);

    /**
     * 计算数据的 SHA256 哈希
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @param OutHash 输出哈希值（32字节）
     * @return 计算是否成功
     */
    bool ComputeSha256(const uint8* Data, int32_t DataSize, TArray<uint8>& OutHash);

    /**
     * 获取最后的错误信息
     * @return 错误信息字符串
     */
    FString GetLastError() const;

private:
    /**
     * 计算 HMAC-SHA256
     * @param Key 密钥指针
     * @param KeySize 密钥大小
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @param OutHmac 输出 HMAC 值（32字节）
     * @return 计算是否成功
     */
    bool ComputeHmacSha256(const uint8* Key, int32_t KeySize,
                           const uint8* Data, int32_t DataSize,
                           TArray<uint8>& OutHmac);

    /**
     * RSA 私钥签名
     * @param HashData 哈希数据指针
     * @param HashSize 哈希大小
     * @param PrivateKey 私钥数据
     * @param OutSignature 输出签名
     * @return 签名是否成功
     */
    bool RsaSignWithPrivateKey(const uint8* HashData, int32_t HashSize,
                               const TArray<uint8>& PrivateKey,
                               TArray<uint8>& OutSignature);

    /**
     * 判断补丁数据是否为差分补丁格式
     * @param PatchData 补丁数据
     * @return 是否为差分补丁
     */
    bool IsPatchDllFormat(const TArray<uint8>& PatchData) const;

    /** 最后的错误信息 */
    FString LastError;
};
