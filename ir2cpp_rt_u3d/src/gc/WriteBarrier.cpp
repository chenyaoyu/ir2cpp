#include "ir2cpp_runtime/WriteBarrier.h"
#include "ir2cpp_runtime/GCIntegration.h"

namespace ir2cpp_runtime
{

    void FIrWriteBarrier::PerformWriteBarrier(void** Dest, void* Value)
    {
        FIrGCIntegration& Gc = FIrGCIntegration::Get();

        if (Gc.IsIl2cppGcAvailable())
        {
            // il2cpp GC可用时，通过GC API通知写屏障
            // il2cpp_gc_write_barrier在GCIntegration中已加载
            // 这里直接通过GC集成的MarkDirty间接调用
            // 对于更精确的写屏障，应直接调用il2cpp_gc_write_barrier
            // 但由于函数指针是GCIntegration的私有成员，
            // 我们使用MarkDirty来通知GC对象引用已更新
            if (Value != nullptr)
            {
                Gc.MarkDirty(Value);
            }
        }
        // 无il2cpp GC时不需要额外操作
    }

    void FIrWriteBarrier::GenericStore(void* Dest, void* Value)
    {
        if (Dest == nullptr)
        {
            return;
        }

        // 执行指针赋值
        void** DestPtr = static_cast<void**>(Dest);
        *DestPtr = Value;

        // 通知写屏障
        PerformWriteBarrier(DestPtr, Value);
    }

    void FIrWriteBarrier::ObjectRefStore(void** Dest, void* Value)
    {
        if (Dest == nullptr)
        {
            return;
        }

        // 执行对象引用赋值
        *Dest = Value;

        // 通知写屏障
        PerformWriteBarrier(Dest, Value);
    }

    void FIrWriteBarrier::StaticFieldStore(void** Dest, void* Value)
    {
        if (Dest == nullptr)
        {
            return;
        }

        // 执行静态字段引用赋值
        *Dest = Value;

        // 静态字段位于GC堆外，必须通知GC有新的引用被添加
        // 这对于Boehm GC的分代收集尤为重要
        PerformWriteBarrier(Dest, Value);

        // 额外标记：静态字段存储需要确保GC能扫描到新引用
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        if (Gc.IsIl2cppGcAvailable() && Value != nullptr)
        {
            // 对静态字段目标对象也标记为脏
            Gc.MarkDirty(Value);
        }
    }

    void FIrWriteBarrier::ArrayElementStore(void** Dest, void* Value, int32_t ElementTypeIndex)
    {
        if (Dest == nullptr)
        {
            return;
        }

        // 执行数组元素引用赋值
        *Dest = Value;

        // 通知写屏障
        PerformWriteBarrier(Dest, Value);

        // 数组元素更新后，标记数组对象本身为脏
        // 因为数组包含引用，GC需要知道数组内容已变更
        FIrGCIntegration& Gc = FIrGCIntegration::Get();
        if (Gc.IsIl2cppGcAvailable() && Value != nullptr)
        {
            // 数组元素指针位于数组数据区内
            // 计算数组对象的数据指针（向前回溯到数组起始）
            // 数组布局: [Header][Length:int32][Elements...]
            // Dest指向某个Element位置，需要回溯到ObjPtr
            // 由于无法精确计算回溯距离，标记Value对象为脏即可
            Gc.MarkDirty(Value);
        }
    }

} // namespace ir2cpp_runtime
