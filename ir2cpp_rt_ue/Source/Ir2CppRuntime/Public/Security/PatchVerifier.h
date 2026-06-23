#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 补丁签名验证器
 * 负责验证补丁 DLL 的来源和完整性，防止恶意补丁注入
 * 支持 HMAC-SHA256 和 RSA-SHA256 两种签名验证模式
 */
class FIrPatchVerifier
{
public:
    /** 构造函数 */
    FIrPatchVerifier();
    /** 析构函数 */
    ~FIrPatchVerifier();

    /**
     * 签名验证
     * 根据当前验证模式验证补丁数据的签名
     * @param Data 补丁数据指针
     * @param DataSize 数据大小
     * @param Signature 签名数据指针
     * @param SignatureSize 签名大小
     * @return 验证结果
     */
    EIrVerificationResult VerifySignature(const uint8* Data, int32_t DataSize,
                                          const uint8* Signature, int32_t SignatureSize);

    /**
     * 完整性校验
     * 计算补丁数据的 SHA256 哈希并与期望哈希比对
     * @param Data 补丁数据指针
     * @param DataSize 数据大小
     * @param ExpectedHash 期望的哈希值
     * @param HashSize 哈希大小
     * @return 验证结果
     */
    EIrVerificationResult VerifyIntegrity(const uint8* Data, int32_t DataSize,
                                          const uint8* ExpectedHash, int32_t HashSize);

    /**
     * AOT签名匹配校验
     * 确保补丁是为当前 AOT 版本生成的
     * @param PatchAotHash 补丁头中的 AOT 签名哈希
     * @param CurrentAotHash 当前运行时的 AOT 签名哈希
     * @return 验证结果
     */
    EIrVerificationResult VerifyAotSignature(uint64_t PatchAotHash, uint64_t CurrentAotHash);

    /**
     * 补丁版本链校验
     * 确保补丁的基线版本与当前补丁栈顶版本匹配
     * @param BasePatchVersion 补丁的基补丁版本号
     * @param CurrentTopVersion 当前补丁栈顶版本号
     * @return 验证结果
     */
    EIrVerificationResult VerifyPatchChain(uint32_t BasePatchVersion, uint32_t CurrentTopVersion);

    /**
     * 设置验证公钥（RSA 模式使用）
     * @param PublicKey 公钥数据
     */
    void SetPublicKey(const TArray<uint8>& PublicKey);

    /**
     * 设置 HMAC 密钥（HMAC 模式使用）
     * @param Key HMAC 密钥数据
     */
    void SetHmacKey(const TArray<uint8>& Key);

    /**
     * 设置验证模式
     * @param Mode 验证模式
     */
    void SetVerificationMode(EIrVerificationMode Mode);

    /**
     * 获取当前验证模式
     * @return 当前验证模式
     */
    EIrVerificationMode GetVerificationMode() const;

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
     * HMAC-SHA256 签名验证
     * 使用 HMAC 密钥验证数据的签名
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @param Signature 签名数据指针
     * @param SignatureSize 签名大小
     * @return 验证结果
     */
    EIrVerificationResult VerifyHmacSha256(const uint8* Data, int32_t DataSize,
                                           const uint8* Signature, int32_t SignatureSize);

    /**
     * RSA-SHA256 签名验证
     * 使用 RSA 公钥验证数据的签名
     * @param Data 数据指针
     * @param DataSize 数据大小
     * @param Signature 签名数据指针
     * @param SignatureSize 签名大小
     * @return 验证结果
     */
    EIrVerificationResult VerifyRsaSha256(const uint8* Data, int32_t DataSize,
                                          const uint8* Signature, int32_t SignatureSize);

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
     * RSA 公钥验证签名
     * @param HashData 哈希数据指针
     * @param HashSize 哈希大小
     * @param Signature 签名数据指针
     * @param SignatureSize 签名大小
     * @return 验证是否通过
     */
    bool RsaVerifyWithPublicKey(const uint8* HashData, int32_t HashSize,
                                const uint8* Signature, int32_t SignatureSize);

    /** 验证公钥（RSA 模式） */
    TArray<uint8> PublicKey;
    /** HMAC 密钥 */
    TArray<uint8> HmacKey;
    /** 验证模式 */
    EIrVerificationMode VerificationMode;
    /** 最后的错误信息 */
    FString LastError;
    /** 验证器锁，保护多线程访问安全 */
    mutable FCriticalSection VerifierLock;
};
