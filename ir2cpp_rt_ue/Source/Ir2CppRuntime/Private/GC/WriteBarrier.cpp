#include "GC/WriteBarrier.h"
#include "GC/GCIntegration.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

void FIrWriteBarrier::GenericStore(void** Target, void* Value)
{
    if (!Target)
    {
        return;
    }

    /* 参考 libil2cpp WriteBarrier::GenericStore：
     * 1. 先写入新值
     * 2. 标记目标对象为脏，供 GC 下次扫描使用
     *
     * 不再调用 FGCObject::StaticAddReferencedObject(nullptr)，
     * 改用 DirtyObjects 集合标记引用变更 */

    *Target = Value;

    /* 标记引用变更：将目标对象加入脏集合 */
    if (Value)
    {
        FIrGCIntegration::Get().WriteBarrier(Target, Value);
    }
}

void FIrWriteBarrier::ObjectRefStore(UIrObject* Object, int32_t FieldOffset, void* Value)
{
    if (!Object)
    {
        return;
    }

    /* 计算字段地址：UIrObject 头部之后 + 字段偏移 */
    void** FieldPtr = reinterpret_cast<void**>(
        reinterpret_cast<uint8*>(Object) + sizeof(UIrObject) + FieldOffset
    );

    /* 参考 IL2CPP_OBJECT_SETREF 宏：
     * 先写入值，再标记脏对象 */
    *FieldPtr = Value;

    /* Phase 6：卡表精确写屏障
     * 标记字段地址所在的卡为脏，GC 只扫描脏卡中的引用字段 */
    FIrGCIntegration::Get().CardTableWriteBarrier(FieldPtr);

    /* 标记对象为脏，确保 GC 可达性分析正确 */
    FIrGCIntegration::Get().MarkDirty(Object);
}

void FIrWriteBarrier::StaticFieldStore(void** StaticFieldPtr, void* Value)
{
    if (!StaticFieldPtr)
    {
        return;
    }

    /* 静态字段写屏障：
     * 静态字段存储在 FIrTypeDef::StaticFields 中，
     * 修改引用类型的静态字段时标记脏 */

    *StaticFieldPtr = Value;

    /* 静态字段的引用变更通过 GenericWriteBarrier 标记 */
    if (Value)
    {
        FIrGCIntegration::Get().WriteBarrier(StaticFieldPtr, Value);
    }
}

void FIrWriteBarrier::ArrayElementStore(void** ArrayElementPtr, void* Value)
{
    if (!ArrayElementPtr)
    {
        return;
    }

    /* 数组元素写屏障：
     * 参考 il2cpp_array_setref 宏，
     * 修改数组中的引用元素时标记脏 */

    *ArrayElementPtr = Value;

    /* 数组元素的引用变更通过 GenericWriteBarrier 标记 */
    if (Value)
    {
        FIrGCIntegration::Get().WriteBarrier(ArrayElementPtr, Value);
    }
}

void FIrWriteBarrier::GenericWrite(UIrObject* Object, void** Target, void* Value)
{
    if (!Target)
    {
        return;
    }

    /* 通用写屏障（带对象信息）：先写入值，再标记对象为脏 */
    *Target = Value;

    /* Phase 6：卡表精确写屏障
     * 标记目标地址所在的卡为脏，GC 只扫描脏卡中的引用字段 */
    FIrGCIntegration::Get().CardTableWriteBarrier(Target);

    if (Object)
    {
        FIrGCIntegration::Get().MarkDirty(Object);
    }
}

void FIrWriteBarrier::Remove(UIrObject* Object, void** Target)
{
    if (!Target)
    {
        return;
    }

    /* 移除引用：将目标位置置空，对象仍标记为脏（因为引用关系发生了变更） */
    *Target = nullptr;

    /* Phase 6：卡表精确写屏障
     * 即使是移除引用，也需要标记卡为脏，确保 GC 扫描时能感知引用关系变更 */
    FIrGCIntegration::Get().CardTableWriteBarrier(Target);

    if (Object)
    {
        FIrGCIntegration::Get().MarkDirty(Object);
    }
}
