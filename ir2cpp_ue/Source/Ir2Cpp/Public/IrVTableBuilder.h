#pragma once

#include "CoreMinimal.h"
#include "IrMetadata.h"

/**
 * 虚函数表槽位信息（编译期） 
 */
struct FIrVTableSlotInfo
{
    /** 方法索引 */
    int32_t MethodIndex;
    /** 槽位索引 */
    int32_t SlotIndex;
    /** 是否为 NewSlot（显式重写而非隐式重写） */
    bool bIsNewSlot = false;
    /** 是否为接口方法 */
    bool bIsInterfaceMethod = false;
    /** 被重写的方法索引（-1 表示无重写） */
    int32_t OverriddenMethodIndex = -1;
};

/**
 * 虚函数表构建结果 
 */
struct FIrVTableBuildResult
{
    /** 虚函数表槽位列表 */
    TArray<FIrVTableSlotInfo> Slots;
    /** 接口方法映射（接口类型索引→接口方法槽位列表） */
    TMap<int32_t, TArray<int32_t>> InterfaceMethodMap;
    /** 方法名→槽位索引映射（参考 il2cpp 的 EntryMap） */
    TMap<FString, int32> EntryMap;
};

/**
 * 虚函数表构建器
 * 构建虚函数表，处理隐式/显式重写、NewSlot、接口方法分发
 * 参考 il2cpp MethodTable.ResolveTable 
 */
class IR2CPP_API FIrVTableBuilder
{
public:
    FIrVTableBuilder();
    ~FIrVTableBuilder();

    /** 设置全局类型定义表 */
    void SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs);
    /** 设置全局方法定义表 */
    void SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs);
    /** 设置全局字符串表（用于解析 NameStringRef 为实际方法名） */
    void SetStringTable(const TArray<FString>& InStringTable);

    /** 为指定类型构建虚函数表 */
    bool BuildVTable(int32_t TypeIndex, FIrVTableBuildResult& OutResult);

    /** 解析虚调用目标（给定类型和虚方法槽位，返回实际实现的方法索引） */
    int32_t ResolveVirtualCall(int32_t TypeIndex, int32_t SlotIndex) const;

    /** 获取构建错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 收集基类的虚函数表槽位 */
    void CollectBaseVTableSlots(int32_t BaseIndex, FIrVTableBuildResult& OutResult);
    /** 处理方法重写（隐式重写和显式重写） */
    void ProcessMethodOverrides(int32_t TypeIndex, FIrVTableBuildResult& OutResult);
    /** 处理接口方法映射 */
    void ProcessInterfaceMethods(int32_t TypeIndex, FIrVTableBuildResult& OutResult);

    /** 通过字符串表索引解析实际字符串（NameStringRef 为 -1 时返回空串） */
    FString ResolveStringRef(int32_t NameStringRef) const;

    /** 类型定义表 */
    const TArray<FIrpTypeDefinition>* TypeDefs = nullptr;
    /** 方法定义表 */
    const TArray<FIrpMethodDefinition>* MethodDefs = nullptr;
    /** 全局字符串表引用（用于解析 NameStringRef 为实际名称） */
    const TArray<FString>* StringTable = nullptr;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
