#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeDef;
class FIrMethodDef;
class FIrVTable;

/**
 * 虚函数表管理器 
 * 虚函数表构建与虚调用分派 
 * 采用数组索引 O(1) 分发，参考 libil2cpp VirtualInvokeData[] 
 */
class FIrVTableManager
{
public:
    /** 构造函数 */
    FIrVTableManager();
    /** 析构函数 */
    ~FIrVTableManager();

    /** 为类型构建虚函数表 */
    bool BuildVTable(FIrTypeDef* Type);

    /** 解析虚调用（给定类型和虚方法名，返回实际实现的方法定义） */
    FIrMethodDef* ResolveVirtualCall(FIrTypeDef* Type, const FString& MethodName);

    /** 解析虚调用（给定类型和槽位索引） */
    FIrMethodDef* ResolveVirtualCallBySlot(FIrTypeDef* Type, int32_t SlotIndex);

    /** 获取虚函数表槽位数量 */
    int32_t GetVTableSlotCount(FIrTypeDef* Type) const;

    /** 获取构建错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 收集基类虚函数表槽位 */
    void CollectBaseVTableSlots(FIrTypeDef* Type, FIrVTable& OutVTable);
    /** 处理方法重写 */
    void ProcessOverrides(FIrTypeDef* Type, FIrVTable& OutVTable);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
