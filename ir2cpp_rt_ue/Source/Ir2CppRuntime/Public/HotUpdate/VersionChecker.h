#pragma once

#include "CoreMinimal.h"

/* 前向声明：类型注册表，用于遍历已注册类型计算 AOT 签名 */
class FIrTypeRegistry;

/**
 * 版本校验器
 * 校验 AOT 签名哈希，确保热更新 DLL 与当前 AOT 代码兼容
 */
class FIrVersionChecker
{
public:
    /** 构造函数 */
    FIrVersionChecker();
    /** 析构函数 */
    ~FIrVersionChecker();

    /** 校验 DLL 的 AOT 签名哈希 */
    bool VerifySignature(const FString& DllPath, uint64_t ExpectedHash);

    /** 从 DLL 文件读取 AOT 签名哈希 */
    bool ReadSignatureFromDll(const FString& DllPath, uint64_t& OutHash);

    /** 计算当前 AOT 代码的签名哈希（原始实现，使用固定种子，保留向后兼容） */
    uint64_t ComputeCurrentAotHash();

    /**
     * 计算当前 AOT 代码的签名哈希（基于 TypeRegistry 的语义对齐实现）
     * 遍历 TypeRegistry 中所有已注册类型，基于 FIrTypeDef 计算哈希
     * 确保运行时端与编译器端 VersionSigner::GenerateAotSignature(TypeDefs, StringTable) 的算法一致
     * 字段序列化顺序：类型名、父类型名、实例大小、对齐、标志、虚方法数、布尔标志、字段数、方法数、接口数
     * @param TypeRegistry 类型注册表指针，为空时回退到固定种子实现
     * @return AOT 签名哈希值
     */
    uint64_t ComputeCurrentAotHash(const FIrTypeRegistry* TypeRegistry);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /** FNV-1a 哈希计算 */
    uint64_t Fnv1aHash(const void* Data, int32_t Size, uint64_t Seed = 0xcbf29ce484222325ULL) const;

    /** 最后的错误信息 */
    FString LastError;
};
