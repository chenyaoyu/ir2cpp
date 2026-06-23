#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * il2cpp GC 分配函数指针类型
     * 对应 il2cpp_gc_alloc，分配指定大小的GC托管内存
     */
    using FnIl2cppGcAlloc = void* (*)(size_t Size);

    /**
     * il2cpp GC 带描述分配函数指针类型
     * 对应 il2cpp_gc_alloc_descr，分配带引用描述的GC托管内存
     */
    using FnIl2cppGcAllocDescr = void* (*)(size_t Size, void* Descriptor);

    /**
     * il2cpp GC 释放函数指针类型
     * 对应 il2cpp_gc_free，释放GC托管内存
     */
    using FnIl2cppGcFree = void (*)(void* Ptr);

    /**
     * il2cpp GC 收集函数指针类型
     * 对应 il2cpp_gc_collect，触发GC回收
     */
    using FnIl2cppGcCollect = void (*)();

    /**
     * il2cpp GC 写屏障函数指针类型
     * 对应 il2cpp_gc_write_barrier，通知GC引用更新
     */
    using FnIl2cppGcWriteBarrier = void (*)(void** Dest, void* Value);

    /**
     * il2cpp GC 初始化函数指针类型
     * 对应 il2cpp_gc_init，初始化GC子系统
     */
    using FnIl2cppGcInit = void (*)();

    /**
     * il2cpp GC 关闭函数指针类型
     * 对应 il2cpp_gc_shutdown，关闭GC子系统
     */
    using FnIl2cppGcShutdown = void (*)();

    /**
     * GC集成类
     * 与Unity的Boehm GC / IL2CPP GC集成，提供托管对象的GC跟踪和回收
     * 当il2cpp GC不可用时，回退到标准malloc/free并手动引用跟踪
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrGCIntegration
    {
    public:
        /**
         * 获取GC集成单例
         * @return GC集成实例引用
         */
        static FIrGCIntegration& Get();

        /**
         * 初始化GC集成
         * 尝试加载il2cpp GC API，若不可用则回退到malloc/free模式
         * @return true表示初始化成功
         */
        bool Initialize();

        /**
         * 关闭GC集成
         * 释放所有跟踪对象，清理资源
         */
        void Shutdown();

        /**
         * 开始跟踪一个IR对象
         * @param ObjPtr 对象数据指针（FIrRuntimeObjectHeader之后的地址）
         * @param TypeDefIndex 类型定义索引
         */
        void TrackObject(void* ObjPtr, int32_t TypeDefIndex);

        /**
         * 停止跟踪一个对象
         * @param ObjPtr 对象数据指针
         */
        void UntrackObject(void* ObjPtr);

        /**
         * 检查对象是否正在被跟踪
         * @param ObjPtr 对象数据指针
         * @return true表示对象正在被跟踪
         */
        bool IsTracked(void* ObjPtr) const;

        /**
         * 分配一个托管对象（带GC跟踪）
         * 内存布局: [FIrRuntimeObjectHeader][InstanceSize字节数据]
         * 返回数据区域指针（Header之后）
         * @param TypeDefIndex 类型定义索引
         * @param Size 实例数据大小（不含Header）
         * @return 对象数据指针，分配失败返回nullptr
         */
        void* AllocateObject(int32_t TypeDefIndex, int32_t Size);

        /**
         * 释放一个托管对象
         * @param ObjPtr 对象数据指针
         */
        void FreeObject(void* ObjPtr);

        /**
         * 获取所有被引用的对象（用于GC标记阶段）
         * @param OutObjects 输出对象指针数组
         */
        void AddReferencedObjects(TArray<void*>& OutObjects) const;

        /**
         * 标记对象为脏（写屏障通知）
         * @param ObjPtr 对象数据指针
         */
        void MarkDirty(void* ObjPtr);

        /**
         * 检查对象是否为脏
         * @param ObjPtr 对象数据指针
         * @return true表示对象被标记为脏
         */
        bool IsDirty(void* ObjPtr) const;

        /**
         * 获取被跟踪对象的数量
         * @return 被跟踪对象数量
         */
        int32_t GetTrackedObjectCount() const;

        /**
         * 检查il2cpp GC是否可用
         * @return true表示il2cpp GC API已加载
         */
        bool IsIl2cppGcAvailable() const;

        /**
         * 触发GC回收
         * 仅在il2cpp GC可用时有效
         */
        void Collect();

    private:
        /**
         * 默认构造函数（单例模式，私有）
         */
        FIrGCIntegration();

        /**
         * 析构函数
         */
        ~FIrGCIntegration();

        /**
         * 禁止拷贝构造
         */
        FIrGCIntegration(const FIrGCIntegration&) = delete;

        /**
         * 禁止赋值
         */
        FIrGCIntegration& operator=(const FIrGCIntegration&) = delete;

        /**
         * 尝试加载il2cpp GC API函数指针
         * 通过动态链接方式查找il2cpp GC符号
         */
        void TryLoadIl2cppGcApis();

        /**
         * 从对象数据指针获取原始分配指针
         * RawPtr = ObjPtr - sizeof(FIrRuntimeObjectHeader)
         * @param ObjPtr 对象数据指针
         * @return 原始分配指针
         */
        static void* DataPtrToRawPtr(void* ObjPtr);

        /**
         * 从原始分配指针获取对象数据指针
         * DataPtr = RawPtr + sizeof(FIrRuntimeObjectHeader)
         * @param RawPtr 原始分配指针
         * @return 对象数据指针
         */
        static void* RawPtrToDataPtr(void* RawPtr);

        /** 被跟踪对象集合：ObjPtr -> TypeDefIndex */
        TMap<void*, int32_t> TrackedObjects_;

        /** 脏对象集合（写屏障标记） */
        TSet<void*> DirtyObjects_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;

        /** il2cpp GC是否可用 */
        bool bIl2cppGcAvailable_;

        /** 是否已初始化 */
        bool bInitialized_;

        /** il2cpp GC 分配函数指针 */
        FnIl2cppGcAlloc GcAllocFn_;

        /** il2cpp GC 带描述分配函数指针 */
        FnIl2cppGcAllocDescr GcAllocDescrFn_;

        /** il2cpp GC 释放函数指针 */
        FnIl2cppGcFree GcFreeFn_;

        /** il2cpp GC 收集函数指针 */
        FnIl2cppGcCollect GcCollectFn_;

        /** il2cpp GC 写屏障函数指针 */
        FnIl2cppGcWriteBarrier GcWriteBarrierFn_;

        /** il2cpp GC 初始化函数指针 */
        FnIl2cppGcInit GcInitFn_;

        /** il2cpp GC 关闭函数指针 */
        FnIl2cppGcShutdown GcShutdownFn_;
    };

} // namespace ir2cpp_runtime
