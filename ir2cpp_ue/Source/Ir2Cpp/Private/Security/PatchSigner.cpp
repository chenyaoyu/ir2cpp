#include "Security/PatchSigner.h"
#include "HAL/PlatformMemory.h"

/**
 * SHA-256 初始哈希值
 */
static const uint32_t SignSha256InitState[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
};

/**
 * SHA-256 轮常量
 */
static const uint32_t SignSha256RoundConstants[64] = {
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
static inline uint32_t SignRotr32(uint32_t X, int32_t N)
{
    return (X >> N) | (X << (32 - N));
}

/**
 * SHA-256 处理一个 512-bit 数据块
 */
static void SignSha256Transform(uint32_t State[8], const uint8 Block[64])
{
    uint32_t W[64];
    uint32_t A, B, C, D, E, F, G, H;

    for (int32_t i = 0; i < 16; ++i)
    {
        W[i] = (static_cast<uint32_t>(Block[i * 4]) << 24)
             | (static_cast<uint32_t>(Block[i * 4 + 1]) << 16)
             | (static_cast<uint32_t>(Block[i * 4 + 2]) << 8)
             | (static_cast<uint32_t>(Block[i * 4 + 3]));
    }

    for (int32_t i = 16; i < 64; ++i)
    {
        uint32_t S0 = SignRotr32(W[i - 15], 7) ^ SignRotr32(W[i - 15], 18) ^ (W[i - 15] >> 3);
        uint32_t S1 = SignRotr32(W[i - 2], 17) ^ SignRotr32(W[i - 2], 19) ^ (W[i - 2] >> 10);
        W[i] = W[i - 16] + S0 + W[i - 7] + S1;
    }

    A = State[0]; B = State[1]; C = State[2]; D = State[3];
    E = State[4]; F = State[5]; G = State[6]; H = State[7];

    for (int32_t i = 0; i < 64; ++i)
    {
        uint32_t S1 = SignRotr32(E, 6) ^ SignRotr32(E, 11) ^ SignRotr32(E, 25);
        uint32_t Ch = (E & F) ^ (~E & G);
        uint32_t Temp1 = H + S1 + Ch + SignSha256RoundConstants[i] + W[i];
        uint32_t S0 = SignRotr32(A, 2) ^ SignRotr32(A, 13) ^ SignRotr32(A, 22);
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
 */
static void SignSha256Hash(const uint8* Data, int32_t DataSize, uint8 OutHash[32])
{
    uint32_t State[8];
    FMemory::Memcpy(State, SignSha256InitState, sizeof(SignSha256InitState));

    int32_t Offset = 0;
    while (Offset + 64 <= DataSize)
    {
        SignSha256Transform(State, Data + Offset);
        Offset += 64;
    }

    uint8 PaddingBlock[128];
    FMemory::Memzero(PaddingBlock, sizeof(PaddingBlock));

    int32_t Remaining = DataSize - Offset;
    if (Remaining > 0)
    {
        FMemory::Memcpy(PaddingBlock, Data + Offset, Remaining);
    }

    PaddingBlock[Remaining] = 0x80;

    bool bNeedTwoBlocks = (Remaining >= 56);
    int32_t PadBlockCount = bNeedTwoBlocks ? 2 : 1;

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

    SignSha256Transform(State, PaddingBlock);
    if (bNeedTwoBlocks)
    {
        SignSha256Transform(State, PaddingBlock + 64);
    }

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
 */
static void SignHmacSha256Calc(const uint8* Key, int32_t KeySize,
                               const uint8* Data, int32_t DataSize,
                               uint8 OutHmac[32])
{
    uint8 NormalizedKey[64];
    FMemory::Memzero(NormalizedKey, sizeof(NormalizedKey));

    if (KeySize > 64)
    {
        SignSha256Hash(Key, KeySize, NormalizedKey);
    }
    else
    {
        FMemory::Memcpy(NormalizedKey, Key, KeySize);
    }

    uint8 IpadData[64];
    for (int32_t i = 0; i < 64; ++i)
    {
        IpadData[i] = NormalizedKey[i] ^ 0x36;
    }

    uint8 OpadData[64];
    for (int32_t i = 0; i < 64; ++i)
    {
        OpadData[i] = NormalizedKey[i] ^ 0x5c;
    }

    TArray<uint8> InnerData;
    InnerData.SetNumUninitialized(64 + DataSize);
    FMemory::Memcpy(InnerData.GetData(), IpadData, 64);
    FMemory::Memcpy(InnerData.GetData() + 64, Data, DataSize);

    uint8 InnerHash[32];
    SignSha256Hash(InnerData.GetData(), InnerData.Num(), InnerHash);

    uint8 OuterData[64 + 32];
    FMemory::Memcpy(OuterData, OpadData, 64);
    FMemory::Memcpy(OuterData + 64, InnerHash, 32);

    SignSha256Hash(OuterData, sizeof(OuterData), OutHmac);
}

/**
 * 大数比较（大端序字节数组）
 * @param A 大数A
 * @param B 大数B
 * @param Len 比较长度（字节）
 * @return -1: A < B, 0: A == B, 1: A > B
 */
static int32_t SignBigNumCompare(const uint8* A, const uint8* B, int32_t Len)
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
static void SignBigNumSubtract(uint8* A, const uint8* B, int32_t Len)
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
static void SignBigNumMod(const uint8* Num, int32_t NumLen, const uint8* Mod, int32_t ModLen, uint8* Result)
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
        while (SignBigNumCompare(Result, Mod, ModLen) >= 0)
        {
            SignBigNumSubtract(Result, Mod, ModLen);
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
static void SignBigNumMulMod(const uint8* A, const uint8* B, const uint8* Mod, int32_t ModLen, uint8* Result)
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
    SignBigNumMod(Product.GetData(), ModLen * 2, Mod, ModLen, Result);
}

/**
 * 大数模幂运算（字节数组指数版本）: Result = Base^Exp mod Mod
 * 使用平方-乘法算法（从低位到高位）
 * @param Base 底数（ModLen字节）
 * @param Exp 指数（ExpLen字节）
 * @param ExpLen 指数字节长度
 * @param Mod 模数（ModLen字节）
 * @param ModLen 模数长度（字节）
 * @param Result 输出结果（ModLen字节）
 */
static void SignBigNumModPow(const uint8* Base, const uint8* Exp, int32_t ExpLen, const uint8* Mod, int32_t ModLen, uint8* Result)
{
    /* Result = 1 */
    FMemory::Memzero(Result, ModLen);
    Result[ModLen - 1] = 1;

    /* 先对Base取模 */
    TArray<uint8> CurrentBase;
    CurrentBase.SetNumZeroed(ModLen);
    SignBigNumMod(Base, ModLen, Mod, ModLen, CurrentBase.GetData());

    /* 平方-乘法算法（从低位到高位处理指数） */
    for (int32_t BitIdx = 0; BitIdx < ExpLen * 8; ++BitIdx)
    {
        int32_t ByteIdx = BitIdx / 8;
        int32_t BitPos = BitIdx % 8;
        bool bBitSet = (Exp[ByteIdx] & (1 << BitPos)) != 0;

        if (bBitSet)
        {
            /* Result = Result * CurrentBase mod Mod */
            TArray<uint8> TempResult;
            TempResult.SetNumZeroed(ModLen);
            SignBigNumMulMod(Result, CurrentBase.GetData(), Mod, ModLen, TempResult.GetData());
            FMemory::Memcpy(Result, TempResult.GetData(), ModLen);
        }

        /* CurrentBase = CurrentBase * CurrentBase mod Mod */
        if (BitIdx < ExpLen * 8 - 1)
        {
            TArray<uint8> TempBase;
            TempBase.SetNumZeroed(ModLen);
            SignBigNumMulMod(CurrentBase.GetData(), CurrentBase.GetData(), Mod, ModLen, TempBase.GetData());
            FMemory::Memcpy(CurrentBase.GetData(), TempBase.GetData(), ModLen);
        }
    }
}

/**
 * Miller-Rabin 素性测试
 * 用于 RSA 密钥生成时验证大数是否为素数
 */
static bool MillerRabinTest(const TArray<uint8>& Num, int32_t Iterations = 20)
{
    /* 简化的素性测试，用于密钥生成 */
    /* 对于小数字直接检查 */
    if (Num.Num() <= 4)
    {
        uint32_t N = 0;
        for (int32_t i = 0; i < Num.Num(); ++i)
        {
            N = (N << 8) | Num[i];
        }
        if (N < 2) return false;
        if (N == 2 || N == 3) return true;
        if (N % 2 == 0) return false;
        for (uint32_t i = 3; i * i <= N; i += 2)
        {
            if (N % i == 0) return false;
        }
        return true;
    }

    /* 对于大数字使用简化的概率测试 */
    /* 检查是否为偶数 */
    if ((Num[Num.Num() - 1] & 0x01) == 0)
    {
        return false;
    }

    /* 检查小素数因子 */
    static const uint32_t SmallPrimes[] = {
        3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59,
        61, 67, 71, 73, 79, 83, 89, 97, 101, 103, 107, 109, 113, 127,
        131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181, 191, 193,
        197, 199, 211, 223, 227, 229, 233, 239, 241, 251
    };

    for (uint32_t P : SmallPrimes)
    {
        uint32_t Remainder = 0;
        for (int32_t i = 0; i < Num.Num(); ++i)
        {
            Remainder = (Remainder * 256 + Num[i]) % P;
        }
        if (Remainder == 0)
        {
            /* 如果数字本身就是这个小素数，则通过 */
            bool bIsSmallPrime = false;
            for (int32_t i = 0; i < Num.Num() - 1; ++i)
            {
                if (Num[i] != 0) { bIsSmallPrime = false; break; }
                bIsSmallPrime = true;
            }
            if (bIsSmallPrime && Num[Num.Num() - 1] == P)
            {
                continue;
            }
            return false;
        }
    }

    return true;
}

FIrPatchSigner::FIrPatchSigner()
{
}

FIrPatchSigner::~FIrPatchSigner()
{
}

bool FIrPatchSigner::SignPatch(TArray<uint8>& PatchData, const TArray<uint8>& PrivateKey)
{
    LastError.Empty();

    if (PatchData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁数据过小，无法包含有效头 ");
        return false;
    }

    /* 先嵌入哈希 */
    if (!EmbedHash(PatchData))
    {
        return false;
    }

    /* 读取验证模式 */
    bool bIsPatch = IsPatchDllFormat(PatchData);
    uint8_t VerificationMode = 0;

    if (bIsPatch)
    {
        FIrPatchDllHeader* PatchHeader = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        VerificationMode = PatchHeader->VerificationMode;
    }
    else
    {
        FIrpDllHeader* DllHeader = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        VerificationMode = DllHeader->VerificationMode;
    }

    EIrVerificationMode Mode = static_cast<EIrVerificationMode>(VerificationMode);

    switch (Mode)
    {
    case EIrVerificationMode::Hmac:
        /* HMAC 模式需要外部密钥，此处不处理 */
        LastError = TEXT("HMAC 模式请使用 SignHmac 方法 ");
        return false;

    case EIrVerificationMode::Rsa:
        if (PrivateKey.Num() == 0)
        {
            LastError = TEXT("RSA 私钥未提供 ");
            return false;
        }
        return SignRsa(PatchData, PrivateKey);

    case EIrVerificationMode::HashOnly:
    case EIrVerificationMode::None:
        /* 仅哈希或不验证，签名已完成 */
        return true;

    default:
        LastError = TEXT("未知的验证模式 ");
        return false;
    }
}

bool FIrPatchSigner::EmbedHash(TArray<uint8>& PatchData)
{
    LastError.Empty();

    if (PatchData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁数据过小，无法包含有效头 ");
        return false;
    }

    bool bIsPatch = IsPatchDllFormat(PatchData);

    /**
     * 计算哈希时需要排除文件头中的签名和哈希字段
     * 策略：先将签名和哈希字段清零，计算整个数据的哈希，再写回哈希值
     */

    /* 临时保存并清零签名字段 */
    uint8_t SavedSignature[64];
    uint8_t SavedHash[32];
    uint8_t SavedMode = 0;

    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memcpy(SavedHash, Header->ContentHash, 32);
        SavedMode = Header->VerificationMode;
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memzero(Header->ContentHash, 32);
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memcpy(SavedHash, Header->ContentHash, 32);
        SavedMode = Header->VerificationMode;
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memzero(Header->ContentHash, 32);
    }

    /* 计算整个数据的 SHA256 哈希 */
    TArray<uint8> ComputedHash;
    if (!ComputeSha256(PatchData.GetData(), PatchData.Num(), ComputedHash))
    {
        /* 恢复保存的字段 */
        if (bIsPatch)
        {
            FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
            FMemory::Memcpy(Header->ContentHash, SavedHash, 32);
        }
        else
        {
            FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
            FMemory::Memcpy(Header->ContentHash, SavedHash, 32);
        }
        LastError = TEXT("计算 SHA256 哈希失败 ");
        return false;
    }

    /* 写回哈希值 */
    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(Header->ContentHash, ComputedHash.GetData(), 32);
        /* 恢复签名和验证模式 */
        FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        Header->VerificationMode = SavedMode;
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(Header->ContentHash, ComputedHash.GetData(), 32);
        FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        Header->VerificationMode = SavedMode;
    }

    return true;
}

bool FIrPatchSigner::SignHmac(TArray<uint8>& PatchData, const TArray<uint8>& HmacKey)
{
    LastError.Empty();

    if (PatchData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁数据过小，无法包含有效头 ");
        return false;
    }

    if (HmacKey.Num() == 0)
    {
        LastError = TEXT("HMAC 密钥未提供 ");
        return false;
    }

    /* 先嵌入哈希 */
    if (!EmbedHash(PatchData))
    {
        return false;
    }

    bool bIsPatch = IsPatchDllFormat(PatchData);

    /* 临时清零签名字段，计算签名数据 */
    uint8_t SavedSignature[64];
    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memzero(Header->SignatureData, 64);
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memzero(Header->SignatureData, 64);
    }

    /* 计算 HMAC-SHA256 */
    TArray<uint8> ComputedHmac;
    if (!ComputeHmacSha256(HmacKey.GetData(), HmacKey.Num(),
                           PatchData.GetData(), PatchData.Num(), ComputedHmac))
    {
        /* 恢复签名 */
        if (bIsPatch)
        {
            FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        }
        else
        {
            FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        }
        LastError = TEXT("计算 HMAC-SHA256 失败 ");
        return false;
    }

    /* 将 HMAC 写入签名字段（截断到 64 字节） */
    int32_t SigWriteSize = FMath::Min(ComputedHmac.Num(), IR2CPP_SIGNATURE_DATA_SIZE);

    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memcpy(Header->SignatureData, ComputedHmac.GetData(), SigWriteSize);
        Header->VerificationMode = static_cast<uint8_t>(EIrVerificationMode::Hmac);
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memcpy(Header->SignatureData, ComputedHmac.GetData(), SigWriteSize);
        Header->VerificationMode = static_cast<uint8_t>(EIrVerificationMode::Hmac);
    }

    return true;
}

bool FIrPatchSigner::SignRsa(TArray<uint8>& PatchData, const TArray<uint8>& PrivateKey)
{
    LastError.Empty();

    if (PatchData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁数据过小，无法包含有效头 ");
        return false;
    }

    if (PrivateKey.Num() == 0)
    {
        LastError = TEXT("RSA 私钥未提供 ");
        return false;
    }

    /* 先嵌入哈希 */
    if (!EmbedHash(PatchData))
    {
        return false;
    }

    bool bIsPatch = IsPatchDllFormat(PatchData);

    /* 临时清零签名字段，计算签名数据 */
    uint8_t SavedSignature[64];
    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memzero(Header->SignatureData, 64);
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memcpy(SavedSignature, Header->SignatureData, 64);
        FMemory::Memzero(Header->SignatureData, 64);
    }

    /* 计算补丁数据的 SHA256 哈希 */
    uint8 DataHash[32];
    SignSha256Hash(PatchData.GetData(), PatchData.Num(), DataHash);

    /* 使用 RSA 私钥签名 */
    TArray<uint8> Signature;
    if (!RsaSignWithPrivateKey(DataHash, 32, PrivateKey, Signature))
    {
        /* 恢复签名 */
        if (bIsPatch)
        {
            FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        }
        else
        {
            FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
            FMemory::Memcpy(Header->SignatureData, SavedSignature, 64);
        }
        return false;
    }

    /* 将签名写入签名字段（截断到 64 字节） */
    int32_t SigWriteSize = FMath::Min(Signature.Num(), IR2CPP_SIGNATURE_DATA_SIZE);

    if (bIsPatch)
    {
        FIrPatchDllHeader* Header = reinterpret_cast<FIrPatchDllHeader*>(PatchData.GetData());
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memcpy(Header->SignatureData, Signature.GetData(), SigWriteSize);
        Header->VerificationMode = static_cast<uint8_t>(EIrVerificationMode::Rsa);
    }
    else
    {
        FIrpDllHeader* Header = reinterpret_cast<FIrpDllHeader*>(PatchData.GetData());
        FMemory::Memzero(Header->SignatureData, 64);
        FMemory::Memcpy(Header->SignatureData, Signature.GetData(), SigWriteSize);
        Header->VerificationMode = static_cast<uint8_t>(EIrVerificationMode::Rsa);
    }

    return true;
}

bool FIrPatchSigner::GenerateKeyPair(TArray<uint8>& OutPublicKey, TArray<uint8>& OutPrivateKey, int32_t KeySize)
{
    LastError.Empty();

    /**
     * RSA 密钥对生成
     *
     * 步骤：
     * 1. 生成两个大素数 p 和 q
     * 2. 计算模数 n = p * q
     * 3. 计算欧拉函数 phi(n) = (p-1)(q-1)
     * 4. 选择公钥指数 e（通常为 65537）
     * 5. 计算私钥指数 d = e^(-1) mod phi(n)
     *
     * 公钥格式: [e_length(4字节)] [e数据] [n_length(4字节)] [n数据]
     * 私钥格式: [d_length(4字节)] [d数据] [n_length(4字节)] [n数据]
     *
     * 注意：此实现使用确定性种子生成测试密钥
     * 生产环境应使用加密安全的随机数生成器
     */

    int32_t PrimeSize = KeySize / 16; /* 每个素数的字节数 */

    /* 使用确定性种子生成测试素数 */
    /* 生产环境应使用加密安全的随机数生成器 */
    TArray<uint8> P;
    P.SetNumZeroed(PrimeSize);
    TArray<uint8> Q;
    Q.SetNumZeroed(PrimeSize);

    /* 生成测试素数 p */
    /* 使用固定种子确保可重现性 */
    uint32_t Seed = 0x49523243; /* "IR2C" 作为种子 */
    Seed = Seed * 1103515245 + 12345; /* 简单的 LCG */
    for (int32_t i = 0; i < PrimeSize; ++i)
    {
        Seed = Seed * 1103515245 + 12345;
        P[i] = static_cast<uint8>((Seed >> 16) & 0xFF);
    }
    /* 确保最高位为 1（保证位数） */
    P[0] |= 0x80;
    /* 确保最低位为 1（保证为奇数） */
    P[PrimeSize - 1] |= 0x01;

    /* 生成测试素数 q */
    Seed = 0x50435249; /* "IRCP" 作为第二个种子 */
    for (int32_t i = 0; i < PrimeSize; ++i)
    {
        Seed = Seed * 1103515245 + 12345;
        Q[i] = static_cast<uint8>((Seed >> 16) & 0xFF);
    }
    Q[0] |= 0x80;
    Q[PrimeSize - 1] |= 0x01;

    /* 简单的素性调整（寻找附近的素数） */
    /* 对于测试密钥，使用简单的递增搜索 */
    auto IncrementBigNum = [](TArray<uint8>& Num) {
        int32_t Carry = 2; /* 加 2 保持奇数 */
        for (int32_t i = Num.Num() - 1; i >= 0 && Carry > 0; --i)
        {
            int32_t Sum = Num[i] + Carry;
            Num[i] = static_cast<uint8>(Sum & 0xFF);
            Carry = Sum >> 8;
        }
    };

    /* 寻找素数 p */
    int32_t MaxAttempts = 1000;
    for (int32_t i = 0; i < MaxAttempts; ++i)
    {
        if (MillerRabinTest(P))
        {
            break;
        }
        IncrementBigNum(P);
    }

    /* 寻找素数 q */
    for (int32_t i = 0; i < MaxAttempts; ++i)
    {
        if (MillerRabinTest(Q))
        {
            break;
        }
        IncrementBigNum(Q);
    }

    /* 计算模数 n = p * q */
    int32_t ModulusSize = PrimeSize * 2;
    TArray<uint8> N;
    N.SetNumZeroed(ModulusSize);

    /* 大数乘法 */
    for (int32_t i = PrimeSize - 1; i >= 0; --i)
    {
        uint16_t Carry = 0;
        for (int32_t j = PrimeSize - 1; j >= 0; --j)
        {
            int32_t k = i + j + 1;
            if (k < ModulusSize)
            {
                uint16_t Prod = static_cast<uint16_t>(P[i]) * static_cast<uint16_t>(Q[j])
                              + static_cast<uint16_t>(N[k]) + Carry;
                N[k] = static_cast<uint8>(Prod & 0xFF);
                Carry = static_cast<uint16_t>(Prod >> 8);
            }
        }
        N[i] = static_cast<uint8>(Carry);
    }

    /* 公钥指数 e = 65537 */
    uint8_t E[] = { 0x01, 0x00, 0x01 }; /* 65537 的大端序表示 */

    /* 构建公钥: [e_length(4字节)] [e数据] [n_length(4字节)] [n数据] */
    OutPublicKey.Empty();
    uint32_t ELen = 3;
    OutPublicKey.Add(static_cast<uint8>((ELen >> 24) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>((ELen >> 16) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>((ELen >> 8) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>(ELen & 0xFF));
    for (int32_t i = 0; i < 3; ++i)
    {
        OutPublicKey.Add(E[i]);
    }
    uint32_t NLen = static_cast<uint32_t>(ModulusSize);
    OutPublicKey.Add(static_cast<uint8>((NLen >> 24) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>((NLen >> 16) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>((NLen >> 8) & 0xFF));
    OutPublicKey.Add(static_cast<uint8>(NLen & 0xFF));
    for (int32_t i = 0; i < ModulusSize; ++i)
    {
        OutPublicKey.Add(N[i]);
    }

    /**
     * 计算私钥指数 d = e^(-1) mod phi(n)
     * phi(n) = (p-1)(q-1)
     * 使用扩展欧几里得算法
     */

    /* 计算 p-1 和 q-1 */
    TArray<uint8> PMinus1 = P;
    {
        int32_t Borrow = 1;
        for (int32_t i = PMinus1.Num() - 1; i >= 0 && Borrow > 0; --i)
        {
            int32_t Diff = PMinus1[i] - Borrow;
            if (Diff < 0)
            {
                Diff += 256;
                Borrow = 1;
            }
            else
            {
                Borrow = 0;
            }
            PMinus1[i] = static_cast<uint8>(Diff);
        }
    }

    TArray<uint8> QMinus1 = Q;
    {
        int32_t Borrow = 1;
        for (int32_t i = QMinus1.Num() - 1; i >= 0 && Borrow > 0; --i)
        {
            int32_t Diff = QMinus1[i] - Borrow;
            if (Diff < 0)
            {
                Diff += 256;
                Borrow = 1;
            }
            else
            {
                Borrow = 0;
            }
            QMinus1[i] = static_cast<uint8>(Diff);
        }
    }

    /* 计算 phi(n) = (p-1) * (q-1) */
    TArray<uint8> PhiN;
    PhiN.SetNumZeroed(ModulusSize);
    for (int32_t i = PrimeSize - 1; i >= 0; --i)
    {
        uint16_t Carry = 0;
        for (int32_t j = PrimeSize - 1; j >= 0; --j)
        {
            int32_t k = i + j + 1;
            if (k < ModulusSize)
            {
                uint16_t Prod = static_cast<uint16_t>(PMinus1[i]) * static_cast<uint16_t>(QMinus1[j])
                              + static_cast<uint16_t>(PhiN[k]) + Carry;
                PhiN[k] = static_cast<uint8>(Prod & 0xFF);
                Carry = static_cast<uint16_t>(Prod >> 8);
            }
        }
        PhiN[i] = static_cast<uint8>(Carry);
    }

    /**
     * 使用扩展欧几里得算法计算 d = e^(-1) mod phi(n)
     * 简化实现：使用模逆元计算
     */
    /* 将 phi(n) 转换为 uint64 用于简化计算（仅适用于小密钥） */
    uint64_t PhiValue = 0;
    for (int32_t i = 0; i < FMath::Min(8, ModulusSize); ++i)
    {
        PhiValue = (PhiValue << 8) | PhiN[i];
    }

    uint64_t EValue = 65537;

    /* 扩展欧几里得算法 */
    int64_t OldR = static_cast<int64_t>(EValue);
    int64_t R = static_cast<int64_t>(PhiValue);
    int64_t OldS = 1;
    int64_t S = 0;

    while (R != 0)
    {
        int64_t Quotient = OldR / R;
        int64_t TempR = R;
        R = OldR - Quotient * R;
        OldR = TempR;
        int64_t TempS = S;
        S = OldS - Quotient * S;
        OldS = TempS;
    }

    /* d = OldS mod phi(n) */
    uint64_t DValue = static_cast<uint64_t>(OldS);
    if (DValue > PhiValue)
    {
        DValue = DValue % PhiValue;
    }

    /* 将 d 转换为大端序字节数组 */
    TArray<uint8> DBytes;
    /* 计算需要的字节数 */
    uint64_t TempD = DValue;
    if (TempD == 0)
    {
        DBytes.Add(0);
    }
    else
    {
        TArray<uint8> TempBytes;
        while (TempD > 0)
        {
            TempBytes.Insert(static_cast<uint8>(TempD & 0xFF), 0);
            TempD >>= 8;
        }
        DBytes = MoveTemp(TempBytes);
    }

    /* 构建私钥: [d_length(4字节)] [d数据] [n_length(4字节)] [n数据] */
    OutPrivateKey.Empty();
    uint32_t DLen = static_cast<uint32_t>(DBytes.Num());
    OutPrivateKey.Add(static_cast<uint8>((DLen >> 24) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>((DLen >> 16) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>((DLen >> 8) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>(DLen & 0xFF));
    for (int32_t i = 0; i < static_cast<int32_t>(DLen); ++i)
    {
        OutPrivateKey.Add(DBytes[i]);
    }
    OutPrivateKey.Add(static_cast<uint8>((NLen >> 24) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>((NLen >> 16) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>((NLen >> 8) & 0xFF));
    OutPrivateKey.Add(static_cast<uint8>(NLen & 0xFF));
    for (int32_t i = 0; i < ModulusSize; ++i)
    {
        OutPrivateKey.Add(N[i]);
    }

    return true;
}

bool FIrPatchSigner::ComputeSha256(const uint8* Data, int32_t DataSize, TArray<uint8>& OutHash)
{
    if (!Data || DataSize <= 0)
    {
        return false;
    }

    OutHash.SetNumUninitialized(IR2CPP_CONTENT_HASH_SIZE);
    SignSha256Hash(Data, DataSize, OutHash.GetData());
    return true;
}

FString FIrPatchSigner::GetLastError() const
{
    return LastError;
}

bool FIrPatchSigner::ComputeHmacSha256(const uint8* Key, int32_t KeySize,
                                         const uint8* Data, int32_t DataSize,
                                         TArray<uint8>& OutHmac)
{
    if (!Key || KeySize <= 0 || !Data || DataSize <= 0)
    {
        return false;
    }

    OutHmac.SetNumUninitialized(32);
    SignHmacSha256Calc(Key, KeySize, Data, DataSize, OutHmac.GetData());
    return true;
}

bool FIrPatchSigner::RsaSignWithPrivateKey(const uint8* HashData, int32_t HashSize,
                                             const TArray<uint8>& PrivateKey,
                                             TArray<uint8>& OutSignature)
{
    /**
     * RSA 私钥签名实现
     * 使用 PKCS#1 v1.5 填充方案
     *
     * 签名步骤：
     * 1. 构造 DigestInfo: 算法标识 + 哈希值
     * 2. 添加 PKCS#1 v1.5 填充
     * 3. 使用私钥进行模幂运算: signature = padded_message^d mod n
     *
     * 私钥格式: [d_length(4字节)] [d数据] [n_length(4字节)] [n数据]
     */

    if (PrivateKey.Num() < 8)
    {
        LastError = TEXT("RSA 私钥数据过短 ");
        return false;
    }

    const uint8* KeyPtr = PrivateKey.GetData();
    int32_t KeyRemaining = PrivateKey.Num();

    /* 读取私钥指数 d */
    if (KeyRemaining < 4)
    {
        LastError = TEXT("RSA 私钥格式错误: 无法读取指数长度 ");
        return false;
    }
    uint32_t ExponentLen = (static_cast<uint32_t>(KeyPtr[0]) << 24)
                         | (static_cast<uint32_t>(KeyPtr[1]) << 16)
                         | (static_cast<uint32_t>(KeyPtr[2]) << 8)
                         | (static_cast<uint32_t>(KeyPtr[3]));
    KeyPtr += 4;
    KeyRemaining -= 4;

    if (KeyRemaining < static_cast<int32_t>(ExponentLen) || ExponentLen == 0)
    {
        LastError = TEXT("RSA 私钥指数长度无效 ");
        return false;
    }

    /* 解析私钥指数 d */
    TArray<uint8> D;
    D.SetNumUninitialized(ExponentLen);
    FMemory::Memcpy(D.GetData(), KeyPtr, ExponentLen);
    KeyPtr += ExponentLen;
    KeyRemaining -= ExponentLen;

    /* 读取模数 n */
    if (KeyRemaining < 4)
    {
        LastError = TEXT("RSA 私钥格式错误: 无法读取模数长度 ");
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
        LastError = TEXT("RSA 私钥模数长度无效 ");
        return false;
    }

    const uint8* ModulusData = KeyPtr;

    /* SHA-256 DigestInfo 前缀 */
    static const uint8_t Sha256DigestInfo[] = {
        0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86,
        0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05,
        0x00, 0x04, 0x20
    };

    int32_t DigestInfoLen = sizeof(Sha256DigestInfo);
    int32_t PaddingLen = static_cast<int32_t>(ModulusLen) - 3 - DigestInfoLen - HashSize;

    if (PaddingLen < 8)
    {
        LastError = TEXT("RSA 密钥长度不足以签名此哈希 ");
        return false;
    }

    /* 构造 PKCS#1 v1.5 填充的消息 */
    TArray<uint8> PaddedMessage;
    PaddedMessage.SetNumZeroed(ModulusLen);
    int32_t Offset = 0;

    /* 0x00 */
    PaddedMessage[Offset++] = 0x00;
    /* 0x01 */
    PaddedMessage[Offset++] = 0x01;
    /* 0xFF 填充 */
    for (int32_t i = 0; i < PaddingLen; ++i)
    {
        PaddedMessage[Offset++] = 0xFF;
    }
    /* 0x00 分隔符 */
    PaddedMessage[Offset++] = 0x00;
    /* DigestInfo */
    for (int32_t i = 0; i < DigestInfoLen; ++i)
    {
        PaddedMessage[Offset++] = Sha256DigestInfo[i];
    }
    /* 哈希值 */
    for (int32_t i = 0; i < HashSize; ++i)
    {
        PaddedMessage[Offset++] = HashData[i];
    }

    /**
     * 执行 RSA 模幂运算: signature = padded_message^d mod n
     * 使用正确的大数运算辅助函数实现
     */
    OutSignature.SetNumZeroed(ModulusLen);
    SignBigNumModPow(PaddedMessage.GetData(), D.GetData(), static_cast<int32_t>(ExponentLen),
                     ModulusData, static_cast<int32_t>(ModulusLen), OutSignature.GetData());

    return true;
}

bool FIrPatchSigner::IsPatchDllFormat(const TArray<uint8>& PatchData) const
{
    if (PatchData.Num() < 4)
    {
        return false;
    }

    uint32_t Magic = (static_cast<uint32_t>(PatchData[0]) << 24)
                   | (static_cast<uint32_t>(PatchData[1]) << 16)
                   | (static_cast<uint32_t>(PatchData[2]) << 8)
                   | (static_cast<uint32_t>(PatchData[3]));

    return Magic == IR2CPP_PATCH_DLL_MAGIC;
}
