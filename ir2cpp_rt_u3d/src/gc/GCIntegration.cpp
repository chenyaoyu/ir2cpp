#include "ir2cpp_runtime/GCIntegration.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ir2cpp_runtime
{

    FIrGCIntegration::FIrGCIntegration()
        : bIl2cppGcAvailable_(false)
        , bInitialized_(false)
        , GcAllocFn_(nullptr)
        , GcAllocDescrFn_(nullptr)
        , GcFreeFn_(nullptr)
        , GcCollectFn_(nullptr)
        , GcWriteBarrierFn_(nullptr)
        , GcInitFn_(nullptr)
        , GcShutdownFn_(nullptr)
    {
    }

    FIrGCIntegration::~FIrGCIntegration()
    {
        if (bInitialized_)
        {
            Shutdown();
        }
    }

    FIrGCIntegration& FIrGCIntegration::Get()
    {
        static FIrGCIntegration Instance;
        return Instance;
    }

    void FIrGCIntegration::TryLoadIl2cppGcApis()
    {
        // 尝试通过动态链接加载il2cpp GC API符号
        // Windows使用GetProcAddress，Linux/macOS使用dlsym
#ifdef _WIN32
        // 尝试从UnityPlayer.dll或GameAssembly.dll加载
        const char* ModuleNames[] = { "GameAssembly.dll", "UnityPlayer.dll" };
        HMODULE hModule = nullptr;

        for (const char* ModName : ModuleNames)
        {
            hModule = GetModuleHandleA(ModName);
            if (hModule != nullptr)
            {
                break;
            }
        }

        if (hModule == nullptr)
        {
            // 模块未加载，il2cpp GC不可用
            bIl2cppGcAvailable_ = false;
            return;
        }

        // 加载各GC API函数指针
        GcAllocFn_ = reinterpret_cast<FnIl2cppGcAlloc>(
            GetProcAddress(hModule, "il2cpp_gc_alloc"));
        GcAllocDescrFn_ = reinterpret_cast<FnIl2cppGcAllocDescr>(
            GetProcAddress(hModule, "il2cpp_gc_alloc_descr"));
        GcFreeFn_ = reinterpret_cast<FnIl2cppGcFree>(
            GetProcAddress(hModule, "il2cpp_gc_free"));
        GcCollectFn_ = reinterpret_cast<FnIl2cppGcCollect>(
            GetProcAddress(hModule, "il2cpp_gc_collect"));
        GcWriteBarrierFn_ = reinterpret_cast<FnIl2cppGcWriteBarrier>(
            GetProcAddress(hModule, "il2cpp_gc_write_barrier"));
        GcInitFn_ = reinterpret_cast<FnIl2cppGcInit>(
            GetProcAddress(hModule, "il2cpp_gc_init"));
        GcShutdownFn_ = reinterpret_cast<FnIl2cppGcShutdown>(
            GetProcAddress(hModule, "il2cpp_gc_shutdown"));
#else
        // Linux/macOS: 使用dlsym从主程序符号表查找
        void* Handle = dlopen(nullptr, RTLD_LAZY);
        if (Handle == nullptr)
        {
            bIl2cppGcAvailable_ = false;
            return;
        }

        GcAllocFn_ = reinterpret_cast<FnIl2cppGcAlloc>(
            dlsym(Handle, "il2cpp_gc_alloc"));
        GcAllocDescrFn_ = reinterpret_cast<FnIl2cppGcAllocDescr>(
            dlsym(Handle, "il2cpp_gc_alloc_descr"));
        GcFreeFn_ = reinterpret_cast<FnIl2cppGcFree>(
            dlsym(Handle, "il2cpp_gc_free"));
        GcCollectFn_ = reinterpret_cast<FnIl2cppGcCollect>(
            dlsym(Handle, "il2cpp_gc_collect"));
        GcWriteBarrierFn_ = reinterpret_cast<FnIl2cppGcWriteBarrier>(
            dlsym(Handle, "il2cpp_gc_write_barrier"));
        GcInitFn_ = reinterpret_cast<FnIl2cppGcInit>(
            dlsym(Handle, "il2cpp_gc_init"));
        GcShutdownFn_ = reinterpret_cast<FnIl2cppGcShutdown>(
            dlsym(Handle, "il2cpp_gc_shutdown"));

        dlclose(Handle);
#endif

        // 至少需要分配和释放函数才算GC可用
        bIl2cppGcAvailable_ = (GcAllocFn_ != nullptr && GcFreeFn_ != nullptr);
    }

    bool FIrGCIntegration::Initialize()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (bInitialized_)
        {
            return true;
        }

        // 尝试加载il2cpp GC API
        TryLoadIl2cppGcApis();

        if (bIl2cppGcAvailable_)
        {
            // 调用il2cpp GC初始化
            if (GcInitFn_ != nullptr)
            {
                GcInitFn_();
            }
        }

        // 清空跟踪集合
        TrackedObjects_.clear();
        DirtyObjects_.clear();

        bInitialized_ = true;
        return true;
    }

    void FIrGCIntegration::Shutdown()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (!bInitialized_)
        {
            return;
        }

        if (bIl2cppGcAvailable_)
        {
            // 调用il2cpp GC关闭
            if (GcShutdownFn_ != nullptr)
            {
                GcShutdownFn_();
            }
        }
        else
        {
            // 回退模式：手动释放所有跟踪对象
            for (auto& Pair : TrackedObjects_)
            {
                void* RawPtr = DataPtrToRawPtr(Pair.first);
                std::free(RawPtr);
            }
        }

        TrackedObjects_.clear();
        DirtyObjects_.clear();

        // 重置函数指针
        GcAllocFn_ = nullptr;
        GcAllocDescrFn_ = nullptr;
        GcFreeFn_ = nullptr;
        GcCollectFn_ = nullptr;
        GcWriteBarrierFn_ = nullptr;
        GcInitFn_ = nullptr;
        GcShutdownFn_ = nullptr;
        bIl2cppGcAvailable_ = false;
        bInitialized_ = false;
    }

    void FIrGCIntegration::TrackObject(void* ObjPtr, int32_t TypeDefIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (ObjPtr == nullptr)
        {
            return;
        }

        TrackedObjects_[ObjPtr] = TypeDefIndex;
    }

    void FIrGCIntegration::UntrackObject(void* ObjPtr)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (ObjPtr == nullptr)
        {
            return;
        }

        TrackedObjects_.erase(ObjPtr);
        DirtyObjects_.erase(ObjPtr);
    }

    bool FIrGCIntegration::IsTracked(void* ObjPtr) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (ObjPtr == nullptr)
        {
            return false;
        }

        return TrackedObjects_.find(ObjPtr) != TrackedObjects_.end();
    }

    void* FIrGCIntegration::AllocateObject(int32_t TypeDefIndex, int32_t Size)
    {
        // 计算总分配大小：Header + 实例数据
        size_t TotalSize = sizeof(FIrRuntimeObjectHeader) + static_cast<size_t>(Size);

        void* RawPtr = nullptr;

        if (bIl2cppGcAvailable_ && GcAllocFn_ != nullptr)
        {
            // 使用il2cpp GC分配
            RawPtr = GcAllocFn_(TotalSize);
        }
        else
        {
            // 回退到标准malloc
            RawPtr = std::malloc(TotalSize);
        }

        if (RawPtr == nullptr)
        {
            return nullptr;
        }

        // 初始化对象头部
        FIrRuntimeObjectHeader* Header = static_cast<FIrRuntimeObjectHeader*>(RawPtr);
        Header->TypeDefIndex = TypeDefIndex;
        Header->VTablePtr = nullptr;
        Header->MonitorLock = 0;
        Header->RefCount = 1;

        // 初始化实例数据区域为零
        void* DataPtr = RawPtrToDataPtr(RawPtr);
        std::memset(DataPtr, 0, static_cast<size_t>(Size));

        // 添加到跟踪集合
        TrackObject(DataPtr, TypeDefIndex);

        return DataPtr;
    }

    void FIrGCIntegration::FreeObject(void* ObjPtr)
    {
        if (ObjPtr == nullptr)
        {
            return;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 先从跟踪集合中移除
        TrackedObjects_.erase(ObjPtr);
        DirtyObjects_.erase(ObjPtr);

        void* RawPtr = DataPtrToRawPtr(ObjPtr);

        if (bIl2cppGcAvailable_ && GcFreeFn_ != nullptr)
        {
            // 使用il2cpp GC释放
            GcFreeFn_(RawPtr);
        }
        else
        {
            // 回退到标准free
            std::free(RawPtr);
        }
    }

    void FIrGCIntegration::AddReferencedObjects(TArray<void*>& OutObjects) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        OutObjects.reserve(OutObjects.size() + TrackedObjects_.size());

        for (const auto& Pair : TrackedObjects_)
        {
            OutObjects.push_back(Pair.first);
        }
    }

    void FIrGCIntegration::MarkDirty(void* ObjPtr)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (ObjPtr == nullptr)
        {
            return;
        }

        // 仅跟踪已注册的对象
        if (TrackedObjects_.find(ObjPtr) != TrackedObjects_.end())
        {
            DirtyObjects_.insert(ObjPtr);

            // 如果il2cpp GC可用，通知写屏障
            if (bIl2cppGcAvailable_ && GcWriteBarrierFn_ != nullptr)
            {
                // 写屏障的目标地址是对象数据起始位置
                void** DestPtr = static_cast<void**>(ObjPtr);
                GcWriteBarrierFn_(DestPtr, *DestPtr);
            }
        }
    }

    bool FIrGCIntegration::IsDirty(void* ObjPtr) const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (ObjPtr == nullptr)
        {
            return false;
        }

        return DirtyObjects_.find(ObjPtr) != DirtyObjects_.end();
    }

    int32_t FIrGCIntegration::GetTrackedObjectCount() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return static_cast<int32_t>(TrackedObjects_.size());
    }

    bool FIrGCIntegration::IsIl2cppGcAvailable() const
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        return bIl2cppGcAvailable_;
    }

    void FIrGCIntegration::Collect()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (bIl2cppGcAvailable_ && GcCollectFn_ != nullptr)
        {
            GcCollectFn_();
        }
    }

    void* FIrGCIntegration::DataPtrToRawPtr(void* ObjPtr)
    {
        // 数据指针向前偏移一个Header大小即为原始分配指针
        return static_cast<uint8_t*>(ObjPtr) - sizeof(FIrRuntimeObjectHeader);
    }

    void* FIrGCIntegration::RawPtrToDataPtr(void* RawPtr)
    {
        // 原始分配指针向后偏移一个Header大小即为数据指针
        return static_cast<uint8_t*>(RawPtr) + sizeof(FIrRuntimeObjectHeader);
    }

} // namespace ir2cpp_runtime
