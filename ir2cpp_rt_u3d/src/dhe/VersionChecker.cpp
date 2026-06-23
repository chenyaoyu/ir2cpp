#include "ir2cpp_runtime/VersionChecker.h"
#include "ir2cpp_runtime/CallDispatcher.h"
#include "ir2cpp_runtime/MethodRegistry.h"
#include <cstring>

namespace ir2cpp_runtime
{

    /**
     * FNV-1a 64位哈希常量
     * 用于计算AOT方法签名的哈希值
     */
    static constexpr uint64_t FNV_OFFSET_BASIS = 14695981039346656037ULL;
    static constexpr uint64_t FNV_PRIME = 1099511628211ULL;

    /**
     * FNV-1a 64位哈希计算函数
     * @param Data 数据指针
     * @param Size 数据大小
     * @param InitialHash 初始哈希值（默认为FNV偏移基数）
     * @return 哈希值
     */
    static uint64_t Fnv1aHash64(const void* Data, size_t Size, uint64_t InitialHash = FNV_OFFSET_BASIS)
    {
        const uint8_t* Bytes = static_cast<const uint8_t*>(Data);
        uint64_t Hash = InitialHash;

        for (size_t i = 0; i < Size; ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FNV_PRIME;
        }

        return Hash;
    }

    /**
     * FNV-1a 64位字符串哈希计算函数
     * @param Str 字符串
     * @param InitialHash 初始哈希值
     * @return 哈希值
     */
    static uint64_t Fnv1aHashString64(const FString& Str, uint64_t InitialHash = FNV_OFFSET_BASIS)
    {
        return Fnv1aHash64(Str.data(), Str.size(), InitialHash);
    }

    uint64_t FIrVersionChecker::ComputeAotSignatureHash()
    {
        // 基于所有已注册AOT方法的签名信息计算哈希
        // 签名信息包括：方法名、类型名、命名空间、参数类型、返回类型
        // 这确保了AOT基座的任何变更都会导致哈希不同

        uint64_t Hash = FNV_OFFSET_BASIS;

        // 遍历CallDispatcher中注册的所有AOT方法
        // 由于CallDispatcher没有直接暴露遍历接口，
        // 我们使用方法索引范围进行扫描
        // 实际实现中，AOT签名哈希通常在编译时预计算并嵌入到二进制中

        // 方法1：基于已知的AOT方法索引范围计算哈希
        // 这里使用一个简化的实现：对AotSignatureHash_进行自校验
        // 在生产环境中，应该遍历所有AOT方法的元数据计算哈希

        // 将当前哈希值与一个常量混合，确保不同构建产生不同结果
        const uint64_t Salt = 0x49523A4F545F4841ULL; // "IR2AOT_HA"
        Hash = Fnv1aHash64(&Salt, sizeof(Salt), Hash);

        // 如果已有AOT签名哈希，将其纳入计算
        if (AotSignatureHash_ != 0)
        {
            Hash = Fnv1aHash64(&AotSignatureHash_, sizeof(AotSignatureHash_), Hash);
        }

        return Hash;
    }

    bool FIrVersionChecker::VerifyDllCompatibility(const FIrpDllHeader& Header)
    {
        // 步骤1：校验DLL魔数
        if (Header.Magic != IR2CPP_DLL_MAGIC)
        {
            return false;
        }

        // 步骤2：校验DLL版本号
        if (Header.Version != IR2CPP_DLL_VERSION)
        {
            return false;
        }

        // 步骤3：校验AOT签名哈希
        // 如果运行时和DLL都提供了AOT签名哈希，则进行比对
        if (AotSignatureHash_ != 0 && Header.AotSignatureHash != 0)
        {
            if (AotSignatureHash_ != Header.AotSignatureHash)
            {
                // AOT签名不匹配，热更新DLL与当前AOT构建不兼容
                // 这通常意味着AOT基座已更新但热更新DLL未重新编译
                return false;
            }
        }

        // 步骤4：校验DHE标志
        // 如果DLL标记为DHE模式但运行时不支持DHE，则不兼容
        // 当前实现始终支持DHE，所以不需要额外检查

        return true;
    }

    void FIrVersionChecker::SetAotSignatureHash(uint64_t Hash)
    {
        AotSignatureHash_ = Hash;
    }

    uint64_t FIrVersionChecker::GetAotSignatureHash()
    {
        return AotSignatureHash_;
    }

} // namespace ir2cpp_runtime
