#pragma once

#include "CoreMinimal.h"

/**
 * 版本签名器 
 * 生成 AOT 签名哈希用于运行时兼容性校验 
 */
class IR2CPP_API FIrVersionSigner
{
public:
    /** 构造函数 */
    FIrVersionSigner();
    /** 析构函数 */
    ~FIrVersionSigner();

    /** 为类型定义列表生成 AOT 签名哈希（基于字符串索引的原始实现，保留向后兼容） */
    uint64_t GenerateAotSignature(const TArray<struct FIrpTypeDefinition>& TypeDefs);

    /**
     * 为类型定义列表生成 AOT 签名哈希（基于实际字符串的语义对齐实现）
     * 使用字符串表将 NameStringRef 解析为实际类型名后计算哈希
     * 确保编译器端与运行时端（基于 FIrTypeDef::Name）的签名算法一致
     * @param TypeDefs 类型定义数组
     * @param StringTable 字符串表（索引到实际字符串的映射）
     * @return AOT 签名哈希值
     */
    uint64_t GenerateAotSignature(const TArray<struct FIrpTypeDefinition>& TypeDefs, const TArray<FString>& StringTable);

    /** 为方法定义生成方法签名哈希 */
    uint64_t GenerateMethodSignature(const struct FIrpMethodDefinition& MethodDef);

    /** 校验两个签名是否兼容 */
    bool IsSignatureCompatible(uint64_t OldSignature, uint64_t NewSignature) const;

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /** 计算数据的 FNV-1a 哈希 */
    uint64_t Fnv1aHash(const void* Data, int32_t Size, uint64_t Seed = 0xcbf29ce484222325ULL) const;

    /** 最后的错误信息 */
    FString LastError;
};
