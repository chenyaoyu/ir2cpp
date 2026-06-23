#include "GC/ObjectAllocator.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrObjectAllocator::FIrObjectAllocator()
    : TotalAllocatedSize(0)
{
}

FIrObjectAllocator::~FIrObjectAllocator()
{
    /* 释放所有已分配的对象 */
    for (UIrObject* Object : AllocatedObjects)
    {
        if (Object)
        {
            FMemory::Free(Object);
        }
    }
    AllocatedObjects.Empty();
    TotalAllocatedSize = 0;
}

UIrObject* FIrObjectAllocator::Allocate(FIrTypeDef* Type)
{
    if (!Type)
    {
        return nullptr;
    }

    /* 参考 libil2cpp il2cpp_codegen_object_new：
     * 分配 UIrObject 头部 + 实例字段数据 */
    int32_t InstanceSize = Type->Size > 0 ? Type->Size : sizeof(UIrObject);
    int32_t TotalSize = sizeof(UIrObject) + InstanceSize;

    /* 对齐到指针大小 */
    TotalSize = Align(TotalSize, sizeof(void*));

    /* 使用 FMemory::Malloc 分配内存 */
    UIrObject* Object = static_cast<UIrObject*>(FMemory::Malloc(TotalSize, sizeof(void*)));
    if (!Object)
    {
        return nullptr;
    }

    /* 零初始化 */
    FMemory::Memzero(Object, TotalSize);

    /* 设置类型 ID */
    Object->TypeId = Type->TypeId;

    /* 设置虚表指针 */
    Object->VTable = &(Type->VTable);

    /* 设置字段数据起始指针（紧接 UIrObject 头部之后） */
    Object->FieldsData = reinterpret_cast<uint8*>(Object) + sizeof(UIrObject);

    /* 记录分配信息 */
    AllocatedObjects.Add(Object);
    TotalAllocatedSize += TotalSize;

    return Object;
}

void FIrObjectAllocator::Deallocate(UIrObject* Object)
{
    if (!Object)
    {
        return;
    }

    /* 从已分配集合中移除 */
    if (AllocatedObjects.Contains(Object))
    {
        /* 计算对象大小用于统计更新 */
        int32_t InstanceSize = 0;
        if (Object->VTable)
        {
            /* 从虚表反推类型大小（简化处理） */
            InstanceSize = sizeof(UIrObject);
        }

        AllocatedObjects.Remove(Object);
        TotalAllocatedSize -= (sizeof(UIrObject) + InstanceSize);

        /* 释放内存 */
        FMemory::Free(Object);
    }
}

int32_t FIrObjectAllocator::GetAllocatedCount() const
{
    return AllocatedObjects.Num();
}

int64_t FIrObjectAllocator::GetAllocatedSize() const
{
    return TotalAllocatedSize;
}
