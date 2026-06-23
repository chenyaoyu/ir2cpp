#pragma once

#include "CoreMinimal.h"
#include "IrRuntimeTypes.h"

/**
 * AOT 类型注册条目 
 * 记录 AOT 编译的类型信息 
 */
struct FIrAotTypeEntry
{
    /** 类型名字符串 */
    FString TypeName;
    /** 命名空间字符串 */
    FString Namespace;
    /** 类型定义索引 */
    int32_t TypeDefIndex;
    /** 实例大小 */
    int32_t InstanceSize;
    /** AOT 类型指针（il2cpp 运行时类型指针） */
    void* AotTypePtr;

    /** 默认构造 */
    FIrAotTypeEntry()
        : TypeDefIndex(INDEX_NONE)
        , InstanceSize(0)
        , AotTypePtr(nullptr)
    {}
};

/**
 * AOT 方法注册条目 
 * 记录 AOT 编译的方法信息 
 */
struct FIrAotMethodEntry
{
    /** 方法名字符串 */
    FString MethodName;
    /** 声明类型名字符串 */
    FString DeclaringTypeName;
    /** 方法定义索引 */
    int32_t MethodDefIndex;
    /** 方法签名哈希 */
    uint64_t SignatureHash;
    /** AOT 函数指针 */
    void* AotFunctionPtr;
    /** 参数类型名字符串数组 */
    TArray<FString> ParamTypeNames;

    /** 默认构造 */
    FIrAotMethodEntry()
        : MethodDefIndex(INDEX_NONE)
        , SignatureHash(0)
        , AotFunctionPtr(nullptr)
    {}
};

/**
 * AOT 字段注册条目 
 * 记录 AOT 编译的字段信息 
 */
struct FIrAotFieldEntry
{
    /** 字段名字符串 */
    FString FieldName;
    /** 声明类型名字符串 */
    FString DeclaringTypeName;
    /** 字段定义索引 */
    int32_t FieldDefIndex;
    /** 字段偏移 */
    int32_t Offset;
    /** AOT 字段指针（静态字段的原生地址） */
    void* AotFieldPtr;

    /** 默认构造 */
    FIrAotFieldEntry()
        : FieldDefIndex(INDEX_NONE)
        , Offset(0)
        , AotFieldPtr(nullptr)
    {}
};

/**
 * AOT 类型注册器 
 * 管理 AOT 编译的类型、方法和字段的注册信息 
 * 提供运行时 AOT 与解释器之间的类型/方法查找服务 
 * 参考 il2cpp 的 icall 注册和 HybridCLR 的 ReversePInvoke
 */
class IR2CPPRUNTIME_API FIrAotTypeRegistrar
{
public:
    /** 构造函数 */
    FIrAotTypeRegistrar();
    /** 析构函数 */
    ~FIrAotTypeRegistrar();

    /**
     * 注册 AOT 类型 
     * 验证并存储类型条目 
     * @param TypeName 类型名 
     * @param Namespace 命名空间 
     * @param TypeDefIndex 类型定义索引 
     * @param InstanceSize 实例大小 
     * @param AotTypePtr AOT 类型指针 
     * @return true 表示注册成功 
     */
    bool RegisterAotType(const FString& TypeName, const FString& Namespace,
        int32_t TypeDefIndex, int32_t InstanceSize, void* AotTypePtr);

    /**
     * 注册 AOT 方法 
     * 计算签名哈希，存储方法条目 
     * @param MethodName 方法名 
     * @param DeclaringTypeName 声明类型名 
     * @param MethodDefIndex 方法定义索引 
     * @param AotFunctionPtr AOT 函数指针 
     * @param ParamTypeNames 参数类型名数组 
     * @return true 表示注册成功 
     */
    bool RegisterAotMethod(const FString& MethodName, const FString& DeclaringTypeName,
        int32_t MethodDefIndex, void* AotFunctionPtr, const TArray<FString>& ParamTypeNames);

    /**
     * 注册 AOT 字段 
     * 存储字段条目 
     * @param FieldName 字段名 
     * @param DeclaringTypeName 声明类型名 
     * @param FieldDefIndex 字段定义索引 
     * @param Offset 字段偏移 
     * @param AotFieldPtr AOT 字段指针 
     * @return true 表示注册成功 
     */
    bool RegisterAotField(const FString& FieldName, const FString& DeclaringTypeName,
        int32_t FieldDefIndex, int32_t Offset, void* AotFieldPtr);

    /**
     * 通过签名哈希查找 AOT 方法 
     * @param SignatureHash 方法签名哈希 
     * @return 方法条目指针（未找到返回 nullptr）
     */
    const FIrAotMethodEntry* GetAotMethodBySignature(uint64_t SignatureHash) const;

    /**
     * 通过方法名查找 AOT 方法 
     * @param MethodName 方法名 
     * @return 方法条目指针（未找到返回 nullptr）
     */
    const FIrAotMethodEntry* GetAotMethodByName(const FString& MethodName) const;

    /**
     * 通过类型名查找 AOT 类型 
     * @param TypeName 类型名 
     * @return 类型条目指针（未找到返回 nullptr）
     */
    const FIrAotTypeEntry* GetAotTypeByName(const FString& TypeName) const;

    /**
     * 计算方法签名哈希 
     * 哈希方法名 + 参数类型名 
     * @param MethodName 方法名 
     * @param ParamTypeNames 参数类型名数组 
     * @return 签名哈希值 
     */
    static uint64_t ComputeMethodSignatureHash(const FString& MethodName, const TArray<FString>& ParamTypeNames);

    /** 清空所有注册信息 */
    void Reset();

    /** 获取已注册的 AOT 类型数量 */
    int32_t GetAotTypeCount() const;

    /** 获取已注册的 AOT 方法数量 */
    int32_t GetAotMethodCount() const;

    /** 获取已注册的 AOT 字段数量 */
    int32_t GetAotFieldCount() const;

    /** 获取错误信息列表 */
    const TArray<FString>& GetErrors() const;

private:
    /** AOT 类型注册表（类型名→类型条目） */
    TMap<FString, FIrAotTypeEntry> AotTypes;
    /** AOT 方法注册表（方法名→方法条目） */
    TMap<FString, FIrAotMethodEntry> AotMethods;
    /** AOT 方法签名哈希映射（签名哈希→方法名） */
    TMap<uint64_t, FString> AotMethodSignatureMap;
    /** AOT 字段注册表（字段名→字段条目） */
    TMap<FString, FIrAotFieldEntry> AotFields;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 线程安全锁 */
    mutable FCriticalSection RegistrarLock;
};
