#include "Security/PatchVerifier.h"
#include "HAL/PlatformMemory.h"

/**
 * SHA-256 初始哈希值
 */
static const uint32_t Sha256InitState[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
};

/**
 * SHA-256 轮常量
 */
static const uint32_t Sha256RoundConstants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

/**
 * 循环右移
 */
static inline uint32_t Rotr32(uint32_t X, int32_t N)
{
    return (X >> N) | (X << (32 - N));
}

/**
 * SHA-256 处理一个 512-bit 数据块
 */
static void Sha256Transform(uint32_t State[8], const uint8 Block[64])
{
    uint32_t W[64];
    uint32_t A, B, C, D, E, F, G, H;

    /* 将 64 字节块扩展为 64 个 32 位字 */
    for (int32_t i = 0; i < 16; ++i)
    {
        W[i] = (static_cast<uint32_t>(Block[i * 4]) << 24)
             | (static_cast<uint32_t>(Block[i * 4 + 1]) << 16)
             | (static_cast<uint32_t>(Block[i * 4 + 2]) << 8)
             | (static_cast<uint32_t>(Block[i * 4 + 3]));
    }

    for (int32_t i = 16; i < 64; ++i)
    {
        uint32_t S0 = Rotr32(W[i - 15], 7) ^ Rotr32(W[i - 15], 18) ^ (W[i - 15] >> 3);
        uint32_t S1 = Rotr32(W[i - 2], 17) ^ Rotr32(W[i - 2], 19) ^ (W[i - 2] >> 10);
        W[i] = W[i - 16] + S0 + W[i - 7] + S1;
    }

    A = State[0]; B = State[1]; C = State[2]; D = State[3];
    E = State[4]; F = State[5]; G = State[6]; H = State[7];

    /* 64 轮压缩 */
    for (int32_t i = 0; i < 64; ++i)
    {
        uint32_t S1 = Rotr32(E, 6) ^ Rotr32(E, 11) ^ Rotr32(E, 25);
        uint32_t Ch = (E & F) ^ (~E & G);
        uint32_t Temp1 = H + S1 + Ch + Sha256RoundConstants[i] + W[i];
        uint32_t S0 = Rotr32(A, 2) ^ Rotr32(A, 13) ^ Rotr32(A, 22);
        uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
        uint32_t Temp2 = S0 + Maj;

        H = G; G = F; F = E; E = D + Temp1;
        D = C; C = B; B = A; A = Temp1 + Temp2;
    }

    State[0] += A; State[1] += B; State[2] += C; State[3] += D;
    State[4] += E; State[5] += F; State[6] += G; State[7] += H;
}

/**
 * SHA-256 哈希计算
 * 标准 FIPS 180-4 实现
 */
static void Sha256Hash(const uint8* Data, int32_t DataSize, uint8 OutHash[32])
{
    uint32_t State[8];
    FMemory::Memcpy(State, Sha256InitState, sizeof(Sha256InitState));

    /* 处理完整的 64 字节块 */
    int32_t Offset = 0;
    while (Offset + 64 <= DataSize)
    {
        Sha256Transform(State, Data + Offset);
        Offset += 64;
    }

    /* 处理剩余数据 + 填充 */
    uint8 PaddingBlock[128];
    FMemory::Memzero(PaddingBlock, sizeof(PaddingBlock));

    int32_t Remaining = DataSize - Offset;
    if (Remaining > 0)
    {
        FMemory::Memcpy(PaddingBlock, Data + Offset, Remaining);
    }

    /* 添加 0x80 填充位 */
    PaddingBlock[Remaining] = 0x80;

    /* 如果剩余数据超过 56 字节，需要两个填充块 */
    bool bNeedTwoBlocks = (Remaining >= 56);
    int32_t PadBlockCount = bNeedTwoBlocks ? 2 : 1;

    /* 写入原始数据长度（位），大端序 */
    uint64_t BitLength = static_cast<uint64_t>(DataSize) * 8;
    int32_t LengthOffset = (bNeedTwoBlocks ? 128 : 64) - 8;
    PaddingBlock[LengthOffset]     = static_cast<uint8>(BitLength >> 56);
    PaddingBlock[LengthOffset + 1] = static_cast<uint8>(BitLength >> 48);
    PaddingBlock[LengthOffset + 2] = static_cast<uint8>(BitLength >> 40);
    PaddingBlock[LengthOffset + 3] = static_cast<uint8>(BitLength >> 32);
    PaddingBlock[LengthOffset + 4] = static_cast<uint8>(BitLength >> 24);
    PaddingBlock[LengthOffset + 5] = static_cast<uint8>(BitLength >> 16);
    PaddingBlock[LengthOffset + 6] = static_cast<uint8>(BitLength >> 8);
    PaddingBlock[LengthOffset + 7] = static_cast<uint8>(BitLength);

    /* 处理填充块 */
    Sha256Transform(State, PaddingBlock);
    if (bNeedTwoBlocks)
    {
        Sha256Transform(State, PaddingBlock + 64);
    }

    /* 输出哈希值，大端序 */
    for (int32_t i = 0; i < 8; ++i)
    {
        OutHash[i * 4]     = static_cast<uint8>(State[i] >> 24);
        OutHash[i * 4 + 1] = static_cast<uint8>(State[i] >> 16);
        OutHash[i * 4 + 2] = static_cast<uint8>(State[i] >> 8);
        OutHash[i * 4 + 3] = static_cast<uint8>(State[i]);
    }
}

/**
 * HMAC-SHA256 计算
 * 标准 RFC 2104 实现
 */
static void HmacSha256(const uint8* Key, int32_t KeySize,
                       const uint8* Data, int32_t DataSize,
                       uint8 OutHmac[32])
{
    uint8 NormalizedKey[64];
    FMemory::Memzero(NormalizedKey, sizeof(NormalizedKey));

    /* 如果密钥长度超过块大小(64字节)，先对密钥做 SHA256 */
    if (KeySize > 64)
    {
        Sha256Hash(Key, KeySize, NormalizedKey);
    }
    else
    {
        FMemory::Memcpy(NormalizedKey, Key, KeySize);
    }

    /* 计算内部填充数据: ipad = 0x36 XOR key */
    uint8 IpadData[64];
    for (int32_t i = 0; i < 64; ++i)
    {
        IpadData[i] = NormalizedKey[i] ^ 0x36;
    }

    /* 计算外部填充数据: opad = 0x5c XOR key */
    uint8 OpadData[64];
    for (int32_t i = 0; i < 64; ++i)
    {
        OpadData[i] = NormalizedKey[i] ^ 0x5c;
    }

    /* 内部哈希: SHA256(ipad || data) */
    TArray<uint8> InnerData;
    InnerData.SetNumUninitialized(64 + DataSize);
    FMemory::Memcpy(InnerData.GetData(), IpadData, 64);
    FMemory::Memcpy(InnerData.GetData() + 64, Data, DataSize);

    uint8 InnerHash[32];
    Sha256Hash(InnerData.GetData(), InnerData.Num(), InnerHash);

    /* 外部哈希: SHA256(opad || inner_hash) */
    uint8 OuterData[64 + 32];
    FMemory::Memcpy(OuterData, OpadData, 64);
    FMemory::Memcpy(OuterData + 64, InnerHash, 32);

    Sha256Hash(OuterData, sizeof(OuterData), OutHmac);
}

/**
 * 恒定时间内存比较
 * 防止时序攻击
 */
static bool ConstantTimeCompare(const uint8* A, const uint8* B, int32_t Size)
{
    uint8_t Diff = 0;
    for (int32_t i = 0; i < Size; ++i)
    {
        Diff |= A[i] ^ B[i];
    }
    return Diff == 0;
}

/**
 * 大数比较（大端序字节数组）
 * @param A 大数A
 * @param B 大数B
 * @param Len 比较长度（字节）
 * @return -1: A < B, 0: A == B, 1: A > B
 */
static int32_t BigNumCompare(const uint8* A, const uint8* B, int32_t Len)
{
    for (int32_t i = 0; i < Len; ++i)
    {
        if (A[i] < B[i]) return -1;
        if (A[i] > B[i]) return 1;
    }
    return 0;
}

/**
 * 大数减法: A = A - B（要求 A >= B，大端序字节数组）
 * @param A 被减数，同时存储结果
 * @param B 减数
 * @param Len 长度（字节）
 */
static void BigNumSubtract(uint8* A, const uint8* B, int32_t Len)
{
    int16_t Borrow = 0;
    for (int32_t i = Len - 1; i >= 0; --i)
    {
        int16_t Diff = static_cast<int16_t>(A[i]) - static_cast<int16_t>(B[i]) - Borrow;
        if (Diff < 0)
        {
            Diff += 256;
            Borrow = 1;
        }
        else
        {
            Borrow = 0;
        }
        A[i] = static_cast<uint8>(Diff);
    }
}

/**
 * 大数取模: Result = Num mod Mod（大端序字节数组）
 * 使用长除法，逐字节处理
 * @param Num 被除数
 * @param NumLen 被除数长度（字节）
 * @param Mod 模数
 * @param ModLen 模数长度（字节）
 * @param Result 输出余数（ModLen字节）
 */
static void BigNumMod(const uint8* Num, int32_t NumLen, const uint8* Mod, int32_t ModLen, uint8* Result)
{
    /* 初始化余数为0 */
    FMemory::Memzero(Result, ModLen);

    /* 逐字节处理被除数 */
    for (int32_t i = 0; i < NumLen; ++i)
    {
        /* 余数左移一个字节，加入新字节 */
        for (int32_t j = 0; j < ModLen - 1; ++j)
        {
            Result[j] = Result[j + 1];
        }
        Result[ModLen - 1] = Num[i];

        /* 反复减去模数直到余数小于模数 */
        while (BigNumCompare(Result, Mod, ModLen) >= 0)
        {
            BigNumSubtract(Result, Mod, ModLen);
        }
    }
}

/**
 * 大数乘法取模: Result = (A * B) mod Mod（大端序字节数组）
 * @param A 乘数A（ModLen字节）
 * @param B 乘数B（ModLen字节）
 * @param Mod 模数（ModLen字节）
 * @param ModLen 模数长度（字节）
 * @param Result 输出结果（ModLen字节）
 */
static void BigNumMulMod(const uint8* A, const uint8* B, const uint8* Mod, int32_t ModLen, uint8* Result)
{
    /* 计算完整乘积: A * B，结果最多 2*ModLen 字节 */
    TArray<uint8> Product;
    Product.SetNumZeroed(ModLen * 2);

    /* 标准大数乘法（大端序） */
    for (int32_t i = ModLen - 1; i >= 0; --i)
    {
        uint16_t Carry = 0;
        for (int32_t j = ModLen - 1; j >= 0; --j)
        {
            int32_t k = i + j + 1;
            uint16_t Prod = static_cast<uint16_t>(A[i]) * static_cast<uint16_t>(B[j])
                          + static_cast<uint16_t>(Product[k]) + Carry;
            Product[k] = static_cast<uint8>(Prod & 0xFF);
            Carry = static_cast<uint16_t>(Prod >> 8);
        }
        Product[i] = static_cast<uint8>(Carry);
    }

    /* 对乘积取模 */
    BigNumMod(Product.GetData(), ModLen * 2, Mod, ModLen, Result);
}

/**
 * 大数模幂运算（uint64指数版本）: Result = Base^Exp mod Mod
 * 使用平方-乘法算法（从低位到高位）
 * @param Base 底数（ModLen字节）
 * @param Exp 指数（uint64_t）
 * @param Mod 模数（ModLen字节）
 * @param ModLen 模数长度（字节）
 * @param Result 输出结果（ModLen字节）
 */
static void BigNumModPowU64(const uint8* Base, uint64_t Exp, const uint8* Mod, int32_t ModLen, uint8* Result)
{
    /* Result = 1 */
    FMemory::Memzero(Result, ModLen);
    Result[ModLen - 1] = 1;

    /* 先对Base取模 */
    TArray<uint8> CurrentBase;
    CurrentBase.SetNumZeroed(ModLen);
    BigNumMod(Base, ModLen, Mod, ModLen, CurrentBase.GetData());

    /* 平方-乘法算法（从低位到高位处理指数） */
    uint64_t CurrentExp = Exp;
    while (CurrentExp > 0)
    {
        if (CurrentExp & 1)
        {
            /* Result = Result * CurrentBase mod Mod */
            TArray<uint8> TempResult;
            TempResult.SetNumZeroed(ModLen);
            BigNumMulMod(Result, CurrentBase.GetData(), Mod, ModLen, TempResult.GetData());
            FMemory::Memcpy(Result, TempResult.GetData(), ModLen);
        }

        CurrentExp >>= 1;

        if (CurrentExp > 0)
        {
            /* CurrentBase = CurrentBase * CurrentBase mod Mod */
            TArray<uint8> TempBase;
            TempBase.SetNumZeroed(ModLen);
            BigNumMulMod(CurrentBase.GetData(), CurrentBase.GetData(), Mod, ModLen, TempBase.GetData());
            FMemory::Memcpy(CurrentBase.GetData(), TempBase.GetData(), ModLen);
        }
    }
}

FIrPatchVerifier::FIrPatchVerifier()
    : VerificationMode(EIrVerificationMode::None)
{
}

FIrPatchVerifier::~FIrPatchVerifier()
{
    /* 安全清除密钥数据 */
    if (HmacKey.Num() > 0)
    {
        FMemory::Memzero(HmacKey.GetData(), HmacKey.Num());
        HmacKey.Empty();
    }
    if (PublicKey.Num() > 0)
    {
        FMemory::Memzero(PublicKey.GetData(), PublicKey.Num());
        PublicKey.Empty();
    }
}

EIrVerificationResult FIrPatchVerifier::VerifySignature(const uint8* Data, int32_t DataSize,
                                                         const uint8* Signature, int32_t SignatureSize)
{
    FIrScopeLock Lock(VerifierLock);

    LastError.Empty();

    if (!Data || DataSize <= 0)
    {
        LastError = TEXT("补丁数据无效 ");
        return EIrVerificationResult::InvalidSignature;
    }

    if (!Signature || SignatureSize <= 0)
    {
        LastError = TEXT("签名数据无效 ");
        return EIrVerificationResult::InvalidSignature;
    }

    switch (VerificationMode)
    {
    case EIrVerificationMode::None:
        /* 不验证，直接通过 */
        return EIrVerificationResult::Valid;

    case EIrVerificationMode::Hmac:
        return VerifyHmacSha256(Data, DataSize, Signature, SignatureSize);

    case EIrVerificationMode::Rsa:
        return VerifyRsaSha256(Data, DataSize, Signature, SignatureSize);

    case EIrVerificationMode::HashOnly:
        /* HashOnly 模式不验证签名，由 VerifyIntegrity 处理 */
        return EIrVerificationResult::Valid;

    default:
        LastError = TEXT("未知的验证模式 ");
        return EIrVerificationResult::InvalidSignature;
    }
}

EIrVerificationResult FIrPatchVerifier::VerifyIntegrity(const uint8* Data, int32_t DataSize,
                                                         const uint8* ExpectedHash, int32_t HashSize)
{
    FIrScopeLock Lock(VerifierLock);

    LastError.Empty();

    if (!Data || DataSize <= 0)
    {
        LastError = TEXT("补丁数据无效 ");
        return EIrVerificationResult::InvalidHash;
    }

    if (!ExpectedHash || HashSize != IR2CPP_CONTENT_HASH_SIZE)
    {
        LastError = TEXT("期望哈希值无效 ");
        return EIrVerificationResult::InvalidHash;
    }

    /* 计算补丁数据的 SHA256 哈希 */
    TArray<uint8> ComputedHash;
    if (!ComputeSha256(Data, DataSize, ComputedHash))
    {
        LastError = TEXT("计算 SHA256 哈希失败 ");
        return EIrVerificationResult::InvalidHash;
    }

    /* 使用恒定时间比较，防止时序攻击 */
    if (!ConstantTimeCompare(ComputedHash.GetData(), ExpectedHash, IR2CPP_CONTENT_HASH_SIZE))
    {
        LastError = TEXT("内容哈希不匹配 ");
        return EIrVerificationResult::InvalidHash;
    }

    return EIrVerificationResult::Valid;
}

EIrVerificationResult FIrPatchVerifier::VerifyAotSignature(uint64_t PatchAotHash, uint64_t CurrentAotHash)
{
    FIrScopeLock Lock(VerifierLock);

    LastError.Empty();

    if (PatchAotHash != CurrentAotHash)
    {
        LastError = FString::Printf(TEXT("AOT 签名不匹配: 补丁 0x%016llX, 当前 0x%016llX "),
            static_cast<unsigned long long>(PatchAotHash),
            static_cast<unsigned long long>(CurrentAotHash));
        return EIrVerificationResult::AotSignatureMismatch;
    }

    return EIrVerificationResult::Valid;
}

EIrVerificationResult FIrPatchVerifier::VerifyPatchChain(uint32_t BasePatchVersion, uint32_t CurrentTopVersion)
{
    FIrScopeLock Lock(VerifierLock);

    LastError.Empty();

    if (BasePatchVersion != CurrentTopVersion)
    {
        LastError = FString::Printf(TEXT("补丁链断裂: 基补丁版本 %u, 当前栈顶版本 %u "),
            BasePatchVersion, CurrentTopVersion);
        return EIrVerificationResult::ChainBroken;
    }

    return EIrVerificationResult::Valid;
}

void FIrPatchVerifier::SetPublicKey(const TArray<uint8>& InPublicKey)
{
    FIrScopeLock Lock(VerifierLock);

    /* 清除旧密钥 */
    if (PublicKey.Num() > 0)
    {
        FMemory::Memzero(PublicKey.GetData(), PublicKey.Num());
    }
    PublicKey = InPublicKey;
}

void FIrPatchVerifier::SetHmacKey(const TArray<uint8>& InKey)
{
    FIrScopeLock Lock(VerifierLock);

    /* 清除旧密钥 */
    if (HmacKey.Num() > 0)
    {
        FMemory::Memzero(HmacKey.GetData(), HmacKey.Num());
    }
    HmacKey = InKey;
}

void FIrPatchVerifier::SetVerificationMode(EIrVerificationMode Mode)
{
    FIrScopeLock Lock(VerifierLock);

    VerificationMode = Mode;
}

EIrVerificationMode FIrPatchVerifier::GetVerificationMode() const
{
    FIrScopeLock Lock(VerifierLock);

    return VerificationMode;
}

bool FIrPatchVerifier::ComputeSha256(const uint8* Data, int32_t DataSize, TArray<uint8>& OutHash)
{
    if (!Data || DataSize <= 0)
    {
        return false;
    }

    OutHash.SetNumUninitialized(IR2CPP_CONTENT_HASH_SIZE);
    Sha256Hash(Data, DataSize, OutHash.GetData());
    return true;
}

FString FIrPatchVerifier::GetLastError() const
{
    FIrScopeLock Lock(VerifierLock);

    return LastError;
}

EIrVerificationResult FIrPatchVerifier::VerifyHmacSha256(const uint8* Data, int32_t DataSize,
                                                          const uint8* Signature, int32_t SignatureSize)
{
    if (HmacKey.Num() == 0)
    {
        LastError = TEXT("HMAC 密钥未设置 ");
        return EIrVerificationResult::KeyNotSet;
    }

    /* 计算 HMAC-SHA256 */
    uint8 ComputedHmac[32];
    HmacSha256(HmacKey.GetData(), HmacKey.Num(), Data, DataSize, ComputedHmac);

    /* HMAC-SHA256 输出 32 字节，签名数据可能被截断 */
    int32_t CompareSize = FMath::Min(SignatureSize, 32);
    if (CompareSize <= 0)
    {
        LastError = TEXT("签名数据大小无效 ");
        return EIrVerificationResult::InvalidSignature;
    }

    /* 使用恒定时间比较，防止时序攻击 */
    if (!ConstantTimeCompare(ComputedHmac, Signature, CompareSize))
    {
        LastError = TEXT("HMAC 签名验证失败 ");
        return EIrVerificationResult::InvalidSignature;
    }

    return EIrVerificationResult::Valid;
}

EIrVerificationResult FIrPatchVerifier::VerifyRsaSha256(const uint8* Data, int32_t DataSize,
                                                         const uint8* Signature, int32_t SignatureSize)
{
    if (PublicKey.Num() == 0)
    {
        LastError = TEXT("RSA 公钥未设置 ");
        return EIrVerificationResult::KeyNotSet;
    }

    /* 计算数据的 SHA256 哈希 */
    uint8 DataHash[32];
    Sha256Hash(Data, DataSize, DataHash);

    /* 使用 RSA 公钥验证签名 */
    if (!RsaVerifyWithPublicKey(DataHash, 32, Signature, SignatureSize))
    {
        LastError = TEXT("RSA 签名验证失败 ");
        return EIrVerificationResult::InvalidSignature;
    }

    return EIrVerificationResult::Valid;
}

bool FIrPatchVerifier::ComputeHmacSha256(const uint8* Key, int32_t KeySize,
                                           const uint8* Data, int32_t DataSize,
                                           TArray<uint8>& OutHmac)
{
    if (!Key || KeySize <= 0 || !Data || DataSize <= 0)
    {
        return false;
    }

    OutHmac.SetNumUninitialized(32);
    HmacSha256(Key, KeySize, Data, DataSize, OutHmac.GetData());
    return true;
}

bool FIrPatchVerifier::RsaVerifyWithPublicKey(const uint8* HashData, int32_t HashSize,
                                                const uint8* Signature, int32_t SignatureSize)
{
    /**
     * RSA-SHA256 签名验证实现
     * 使用 PKCS#1 v1.5 填充方案
     *
     * RSA 签名验证步骤：
     * 1. 使用公钥 (n, e) 对签名进行模幂运算: m = signature^e mod n
     * 2. 验证解密后的数据符合 PKCS#1 v1.5 格式
     * 3. 提取其中的哈希值并与计算得到的哈希值比较
     *
     * 公钥格式: [e_length(4字节)] [e数据] [n_length(4字节)] [n数据]
     * e: RSA 公钥指数
     * n: RSA 模数
     */

    if (PublicKey.Num() < 8)
    {
        LastError = TEXT("RSA 公钥数据过短 ");
        return false;
    }

    const uint8* KeyPtr = PublicKey.GetData();
    int32_t KeyRemaining = PublicKey.Num();

    /* 读取公钥指数 e */
    if (KeyRemaining < 4)
    {
        LastError = TEXT("RSA 公钥格式错误: 无法读取指数长度 ");
        return false;
    }
    uint32_t ExponentLen = (static_cast<uint32_t>(KeyPtr[0]) << 24)
                         | (static_cast<uint32_t>(KeyPtr[1]) << 16)
                         | (static_cast<uint32_t>(KeyPtr[2]) << 8)
                         | (static_cast<uint32_t>(KeyPtr[3]));
    KeyPtr += 4;
    KeyRemaining -= 4;

    if (KeyRemaining < static_cast<int32_t>(ExponentLen) || ExponentLen == 0 || ExponentLen > 8)
    {
        LastError = TEXT("RSA 公钥指数长度无效 ");
        return false;
    }

    /* 解析公钥指数 e */
    uint64_t Exponent = 0;
    for (uint32_t i = 0; i < ExponentLen; ++i)
    {
        Exponent = (Exponent << 8) | KeyPtr[i];
    }
    KeyPtr += ExponentLen;
    KeyRemaining -= ExponentLen;

    /* 读取模数 n */
    if (KeyRemaining < 4)
    {
        LastError = TEXT("RSA 公钥格式错误: 无法读取模数长度 ");
        return false;
    }
    uint32_t ModulusLen = (static_cast<uint32_t>(KeyPtr[0]) << 24)
                        | (static_cast<uint32_t>(KeyPtr[1]) << 16)
                        | (static_cast<uint32_t>(KeyPtr[2]) << 8)
                        | (static_cast<uint32_t>(KeyPtr[3]));
    KeyPtr += 4;
    KeyRemaining -= 4;

    if (KeyRemaining < static_cast<int32_t>(ModulusLen) || ModulusLen == 0)
    {
        LastError = TEXT("RSA 公钥模数长度无效 ");
        return false;
    }

    const uint8* ModulusData = KeyPtr;

    /* 签名长度应等于模数长度 */
    if (SignatureSize != static_cast<int32_t>(ModulusLen))
    {
        LastError = TEXT("RSA 签名长度与模数长度不匹配 ");
        return false;
    }

    /**
     * 执行 RSA 模幂运算: decrypted = signature^e mod n
     * 使用正确的大数运算辅助函数实现
     */
    TArray<uint8> DecryptedBytes;
    DecryptedBytes.SetNumZeroed(ModulusLen);
    BigNumModPowU64(Signature, Exponent, ModulusData, ModulusLen, DecryptedBytes.GetData());

    /**
     * 验证 PKCS#1 v1.5 填充格式
     * 格式: 0x00 0x01 [0xFF padding] 0x00 [DigestInfo] [Hash]
     *
     * SHA-256 的 DigestInfo:
     * 30 31 30 0d 06 09 60 86 48 01 65 03 04 02 01 05 00 04 20
     */
    static const uint8_t Sha256DigestInfo[] = {
        0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86,
        0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05,
        0x00, 0x04, 0x20
    };

    int32_t DigestInfoLen = sizeof(Sha256DigestInfo);
    int32_t ExpectedPaddingLen = static_cast<int32_t>(ModulusLen) - 3 - DigestInfoLen - HashSize;

    /* 检查最小长度 */
    if (ExpectedPaddingLen < 8)
    {
        LastError = TEXT("RSA 填充长度不足 ");
        return false;
    }

    int32_t Offset = 0;

    /* 检查 0x00 */
    if (DecryptedBytes[Offset] != 0x00)
    {
        LastError = TEXT("RSA 填充格式错误: 缺少前导 0x00 ");
        return false;
    }
    ++Offset;

    /* 检查 0x01 */
    if (DecryptedBytes[Offset] != 0x01)
    {
        LastError = TEXT("RSA 填充格式错误: 缺少块类型 0x01 ");
        return false;
    }
    ++Offset;

    /* 检查 0xFF 填充 */
    for (int32_t i = 0; i < ExpectedPaddingLen; ++i)
    {
        if (DecryptedBytes[Offset] != 0xFF)
        {
            LastError = TEXT("RSA 填充格式错误: PS 填充不正确 ");
            return false;
        }
        ++Offset;
    }

    /* 检查 0x00 分隔符 */
    if (DecryptedBytes[Offset] != 0x00)
    {
        LastError = TEXT("RSA 填充格式错误: 缺少分隔符 0x00 ");
        return false;
    }
    ++Offset;

    /* 检查 DigestInfo */
    if (Offset + DigestInfoLen > static_cast<int32_t>(ModulusLen))
    {
        LastError = TEXT("RSA 填充格式错误: DigestInfo 超出范围 ");
        return false;
    }

    for (int32_t i = 0; i < DigestInfoLen; ++i)
    {
        if (DecryptedBytes[Offset + i] != Sha256DigestInfo[i])
        {
            LastError = TEXT("RSA 填充格式错误: DigestInfo 不匹配 ");
            return false;
        }
    }
    Offset += DigestInfoLen;

    /* 比较哈希值 */
    if (Offset + HashSize > static_cast<int32_t>(ModulusLen))
    {
        LastError = TEXT("RSA 填充格式错误: 哈希值超出范围 ");
        return false;
    }

    if (!ConstantTimeCompare(DecryptedBytes.GetData() + Offset, HashData, HashSize))
    {
        LastError = TEXT("RSA 签名哈希值不匹配 ");
        return false;
    }

    return true;
}
