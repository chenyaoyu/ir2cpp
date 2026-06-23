#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

/**
 * 写屏障
 * 引用字段修改时通知 GC
 * 参考 libil2cpp WriteBarrier::GenericStore 和 IL2CPP_OBJECT_SETREF 宏
 */
class FIrWriteBarrier
{
public:
    /** 通用写屏障：存储引用值到目标位置 */
    static void GenericStore(void** Target, void* Value);

    /** 对象引用写屏障：更新 UIrObject 的引用字段 */
    static void ObjectRefStore(UIrObject* Object, int32_t FieldOffset, void* Value);

    /** 静态字段写屏障：更新静态引用字段 */
    static void StaticFieldStore(void** StaticFieldPtr, void* Value);

    /** 数组元素写屏障：更新数组引用元素 */
    static void ArrayElementStore(void** ArrayElementPtr, void* Value);

    /** 通用写屏障（带对象信息）：标记对象为脏，供 GC 增量扫描 */
    static void GenericWrite(UIrObject* Object, void** Target, void* Value);

    /** 移除引用：将引用置空时从脏集合中移除 */
    static void Remove(UIrObject* Object, void** Target);
};
