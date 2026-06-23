#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeDef;

/**
 * 对象分配器 
 * 通过 FMemory::Malloc 分配热更新对象 
 * 参考 libil2cpp il2cpp_codegen_object_new 
 */
class FIrObjectAllocator
{
public:
    /** 构造函数 */
    FIrObjectAllocator();
    /** 析构函数 */
    ~FIrObjectAllocator();

    /** 分配热更新对象实例 */
    UIrObject* Allocate(FIrTypeDef* Type);

    /** 释放热更新对象实例 */
    void Deallocate(UIrObject* Object);

    /** 获取已分配的对象数量 */
    int32_t GetAllocatedCount() const;

    /** 获取已分配的总内存大小 */
    int64_t GetAllocatedSize() const;

private:
    /** 已分配的对象集合 */
    TSet<UIrObject*> AllocatedObjects;
    /** 已分配的总内存大小 */
    int64_t TotalAllocatedSize;
};
