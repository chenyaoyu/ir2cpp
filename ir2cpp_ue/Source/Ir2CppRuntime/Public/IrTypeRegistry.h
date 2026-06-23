#pragma once

#include "CoreMinimal.h"

/**
 * 运行时类型注册表
 * 管理所有已加载的 IR 类型、方法和字段的运行时信息
 * 参考 il2cpp 的 GlobalMetadata 和 TypeManager
 */
class IR2CPPRUNTIME_API FIrTypeRegistry
{
public:
    /** 构造函数 */
    FIrTypeRegistry();
    /** 析构函数 */
    ~FIrTypeRegistry();

    /** 从反序列化数据注册所有类型、方法和字段 */
    bool RegisterFromDeserializer(class FIrDeserializer& Deserializer);

    /** 清空注册表 */
    void Reset();

    /** 通过索引获取运行时类型信息 */
    const struct FIrRuntimeTypeInfo* GetTypeInfo(int32_t TypeIndex) const;

    /** 通过类型名获取运行时类型信息 */
    const FIrRuntimeTypeInfo* FindTypeInfoByName(const FString& TypeName) const;

    /** 通过索引获取运行时方法信息 */
    const struct FIrRuntimeMethodInfo* GetMethodInfo(int32_t MethodIndex) const;

    /** 通过方法名获取运行时方法信息 */
    const FIrRuntimeMethodInfo* FindMethodInfoByName(const FString& MethodName) const;

    /** 通过索引获取运行时字段信息 */
    const struct FIrRuntimeFieldInfo* GetFieldInfo(int32_t FieldIndex) const;

    /** 获取类型定义数量 */
    int32_t GetTypeDefCount() const;

    /** 获取方法定义数量 */
    int32_t GetMethodDefCount() const;

    /** 获取字段定义数量 */
    int32_t GetFieldDefCount() const;

    /** 获取所有运行时类型信息 */
    const TArray<FIrRuntimeTypeInfo>& GetAllTypeInfos() const;

    /** 获取所有运行时方法信息 */
    const TArray<FIrRuntimeMethodInfo>& GetAllMethodInfos() const;

    /** 获取所有运行时字段信息 */
    const TArray<FIrRuntimeFieldInfo>& GetAllFieldInfos() const;

    /** 解析虚调用目标（给定类型和虚方法槽位，返回实际实现的方法索引） */
    int32_t ResolveVirtualCall(int32_t TypeIndex, int32_t SlotIndex) const;

    /** 获取注册错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 注册单个类型定义 */
    bool RegisterTypeDef(int32_t Index, class FIrDeserializer& Deserializer);

    /** 注册单个方法定义 */
    bool RegisterMethodDef(int32_t Index, class FIrDeserializer& Deserializer);

    /** 注册单个字段定义 */
    bool RegisterFieldDef(int32_t Index, class FIrDeserializer& Deserializer);

    /** 构建虚函数表 */
    bool BuildVTables();

    /** 为指定类型构建虚函数表 */
    bool BuildVTableForType(int32_t TypeIndex);

    /** 初始化静态字段存储区 */
    void InitStaticFields();

    /** 运行时类型信息数组 */
    TArray<FIrRuntimeTypeInfo> TypeInfos;
    /** 运行时方法信息数组 */
    TArray<FIrRuntimeMethodInfo> MethodInfos;
    /** 运行时字段信息数组 */
    TArray<FIrRuntimeFieldInfo> FieldInfos;
    /** 类型名到索引的映射 */
    TMap<FString, int32_t> TypeNameMap;
    /** 方法名到索引的映射 */
    TMap<FString, int32_t> MethodNameMap;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
