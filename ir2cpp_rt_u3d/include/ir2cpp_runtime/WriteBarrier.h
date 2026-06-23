#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"

namespace ir2cpp_runtime
{

    /**
     * 写屏障类
     * 实现GC写屏障，用于通知GC引用更新
     * 当托管堆上的引用字段被修改时，必须通过写屏障通知GC
     * 无il2cpp GC时退化为简单指针赋值
     * 所有方法为静态方法，无需实例化
     */
    class FIrWriteBarrier
    {
    public:
        /**
         * 通用引用存储（带写屏障）
         * 适用于所有引用更新场景
         * @param Dest 目标地址（指向引用指针的位置）
         * @param Value 新的引用值
         */
        static void GenericStore(void* Dest, void* Value);

        /**
         * 对象引用存储（带写屏障）
         * 用于对象实例字段的引用更新
         * @param Dest 目标地址（指向对象引用指针的位置）
         * @param Value 新的对象引用值
         */
        static void ObjectRefStore(void** Dest, void* Value);

        /**
         * 静态字段存储（带写屏障）
         * 用于静态字段的引用更新
         * 静态字段位于GC堆外，需要显式通知GC
         * @param Dest 目标地址（指向静态字段引用的位置）
         * @param Value 新的引用值
         */
        static void StaticFieldStore(void** Dest, void* Value);

        /**
         * 数组元素存储（带写屏障）
         * 用于数组元素的引用更新
         * @param Dest 目标地址（指向数组元素引用的位置）
         * @param Value 新的引用值
         * @param ElementTypeIndex 元素类型定义索引（用于优化屏障策略）
         */
        static void ArrayElementStore(void** Dest, void* Value, int32_t ElementTypeIndex);

    private:
        /**
         * 执行写屏障通知
         * 当il2cpp GC可用时调用il2cpp_gc_write_barrier
         * @param Dest 目标地址
         * @param Value 新的引用值
         */
        static void PerformWriteBarrier(void** Dest, void* Value);
    };

} // namespace ir2cpp_runtime
