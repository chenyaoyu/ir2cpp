#include "Profiler/IrBuiltinBenchmarks.h"
#include "Profiler/IrBenchmark.h"
#include "ThreadSafety/IrSafepoint.h"
#include "Interpreter/InlineCache.h"
#include "Interpreter/InlineCacheManager.h"
#include "GC/GCIntegration.h"
#include "GC/IrCardTable.h"
#include "GC/ObjectAllocator.h"
#include "Metadata/MetadataTypes.h"
#include "Metadata/TypeRegistry.h"
#include "Metadata/MethodRegistry.h"
#include "Metadata/FieldRegistry.h"
#include "HAL/PlatformTime.h"

/**
 * Safepoint 检查点开销测试
 * 测试在正常运行状态下 CheckSafepoint 的轻量级检查开销
 */
class FSafepointCheckBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("Safepoint_Check"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试 Safepoint 检查点在正常运行状态下的轻量级检查开销");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        Manager = new FIrSafepointManager();
        Manager->Initialize();
        ThreadInfo = Manager->RegisterThread();
        return Manager != nullptr && ThreadInfo != nullptr;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 模拟解释器在循环中检查 safepoint
         * 在正常运行状态下，ShouldEnterSafepoint 返回 false，开销应极小 */
        for (int32 i = 0; i < 100; ++i)
        {
            if (Manager->ShouldEnterSafepoint())
            {
                Manager->CheckSafepoint(ThreadInfo);
            }
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (Manager && ThreadInfo)
        {
            Manager->UnregisterThread(ThreadInfo);
        }
        if (Manager)
        {
            Manager->Shutdown();
            delete Manager;
            Manager = nullptr;
        }
    }

private:
    /** Safepoint 管理器指针 */
    FIrSafepointManager* Manager;
    /** 线程信息指针 */
    FIrSafepointThreadInfo* ThreadInfo;
};

/**
 * Safepoint STW 响应时间测试
 * 测试从请求 safepoint 到所有线程进入 safepoint 的响应时间
 */
class FSafepointSTWBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("Safepoint_STW_Response"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试 Safepoint STW 机制的响应时间（单线程场景）");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 1000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        Manager = new FIrSafepointManager();
        Manager->Initialize();
        return Manager != nullptr;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 请求 safepoint（单线程场景，无活跃线程，应立即返回） */
        bool bResult = Manager->RequestSafepoint(1000);
        if (bResult)
        {
            Manager->LeaveSafepoint();
        }
        return bResult;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (Manager)
        {
            Manager->Shutdown();
            delete Manager;
            Manager = nullptr;
        }
    }

private:
    /** Safepoint 管理器指针 */
    FIrSafepointManager* Manager;
};

/**
 * 内联缓存单态查找测试
 * 测试单态内联缓存的查找性能
 */
class FInlineCacheMonomorphicBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("InlineCache_Monomorphic"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试单态内联缓存的查找性能（单一接收者类型）");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        CacheManager = new FIrInlineCacheManager();
        CacheManager->Initialize();
        CacheManager->EnableCache();

        /* 预填充缓存：单一接收者类型 */
        CacheManager->UpdateCache(1, 100, reinterpret_cast<void*>(0x1000));
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 查找缓存：单态场景，应命中 */
        for (int32 i = 0; i < 100; ++i)
        {
            FIrCacheLookupResult Result = CacheManager->LookupCache(1, 100);
            if (!Result.bHit)
            {
                return false;
            }
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (CacheManager)
        {
            CacheManager->Shutdown();
            delete CacheManager;
            CacheManager = nullptr;
        }
    }

private:
    /** 内联缓存管理器指针 */
    FIrInlineCacheManager* CacheManager;
};

/**
 * 内联缓存多态查找测试
 * 测试多态内联缓存的查找性能（2-4 个接收者类型）
 */
class FInlineCachePolymorphicBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("InlineCache_Polymorphic"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试多态内联缓存的查找性能（4 个接收者类型）");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        CacheManager = new FIrInlineCacheManager();
        CacheManager->Initialize();
        CacheManager->EnableCache();

        /* 预填充缓存：4 个接收者类型 */
        CacheManager->UpdateCache(1, 200, reinterpret_cast<void*>(0x2000));
        CacheManager->UpdateCache(1, 201, reinterpret_cast<void*>(0x2001));
        CacheManager->UpdateCache(1, 202, reinterpret_cast<void*>(0x2002));
        CacheManager->UpdateCache(1, 203, reinterpret_cast<void*>(0x2003));
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 查找缓存：多态场景，循环查找 4 个类型 */
        uint32_t TypeIds[] = { 200, 201, 202, 203 };
        for (int32 i = 0; i < 100; ++i)
        {
            FIrCacheLookupResult Result = CacheManager->LookupCache(1, TypeIds[i % 4]);
            if (!Result.bHit)
            {
                return false;
            }
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (CacheManager)
        {
            CacheManager->Shutdown();
            delete CacheManager;
            CacheManager = nullptr;
        }
    }

private:
    /** 内联缓存管理器指针 */
    FIrInlineCacheManager* CacheManager;
};

/**
 * 内联缓存未命中测试
 * 测试内联缓存未命中时的回退开销
 */
class FInlineCacheMissBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("InlineCache_Miss"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试内联缓存未命中时的回退开销");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        CacheManager = new FIrInlineCacheManager();
        CacheManager->Initialize();
        CacheManager->EnableCache();
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 查找不存在的缓存：未命中场景 */
        for (int32 i = 0; i < 100; ++i)
        {
            FIrCacheLookupResult Result = CacheManager->LookupCache(999, 999);
            /* 未命中是预期行为，不返回 false */
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (CacheManager)
        {
            CacheManager->Shutdown();
            delete CacheManager;
            CacheManager = nullptr;
        }
    }

private:
    /** 内联缓存管理器指针 */
    FIrInlineCacheManager* CacheManager;
};

/**
 * GC 写屏障性能测试
 * 测试写屏障的开销
 */
class FGCWriteBarrierBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("GC_WriteBarrier"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试 GC 写屏障的性能开销");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        /* 使用静态变量作为写屏障目标，避免栈分配影响 */
        Target = nullptr;
        Value = reinterpret_cast<void*>(0x1234);
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 直接写入，不经过 GC 写屏障（基线） */
        for (int32 i = 0; i < 100; ++i)
        {
            Target = Value;
        }
        return true;
    }

private:
    /** 写屏障目标地址 */
    void* Target;
    /** 写入的值 */
    void* Value;
};

/**
 * 卡表标记脏卡性能测试
 * 测试 FIrCardTable::MarkCardDirty 的开销
 */
class FCardTableMarkDirtyBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("CardTable_MarkDirty"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试卡表标记脏卡的开销（精确写屏障）");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        CardTable = new FIrCardTable();
        CardTable->Initialize();
        /* 使用静态数组模拟堆地址，避免栈分配影响 */
        for (int32 i = 0; i < 64; ++i)
        {
            Addresses[i] = reinterpret_cast<void*>(static_cast<uintptr_t>(0x10000000 + i * 8));
        }
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 模拟 100 次卡表标记脏卡操作 */
        for (int32 i = 0; i < 100; ++i)
        {
            CardTable->MarkCardDirty(Addresses[i % 64]);
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (CardTable)
        {
            CardTable->Shutdown();
            delete CardTable;
            CardTable = nullptr;
        }
    }

private:
    /** 卡表实例 */
    FIrCardTable* CardTable;
    /** 模拟堆地址数组 */
    void* Addresses[64];
};

/**
 * 卡表查询脏卡性能测试
 * 测试 FIrCardTable::IsCardDirty 的开销
 */
class FCardTableQueryBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("CardTable_Query"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试卡表查询脏卡状态的开销");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        CardTable = new FIrCardTable();
        CardTable->Initialize();
        /* 预先标记一些卡为脏，用于查询测试 */
        for (int32 i = 0; i < 32; ++i)
        {
            CardTable->MarkCardDirty(reinterpret_cast<void*>(static_cast<uintptr_t>(0x10000000 + i * 512)));
        }
        /* 准备查询地址数组（一半脏一半干净） */
        for (int32 i = 0; i < 64; ++i)
        {
            QueryAddresses[i] = reinterpret_cast<void*>(static_cast<uintptr_t>(0x10000000 + i * 512));
        }
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 模拟 100 次卡表查询操作 */
        bool bAnyDirty = false;
        for (int32 i = 0; i < 100; ++i)
        {
            bAnyDirty = bAnyDirty || CardTable->IsCardDirty(QueryAddresses[i % 64]);
        }
        return bAnyDirty;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        if (CardTable)
        {
            CardTable->Shutdown();
            delete CardTable;
            CardTable = nullptr;
        }
    }

private:
    /** 卡表实例 */
    FIrCardTable* CardTable;
    /** 查询地址数组 */
    void* QueryAddresses[64];
};

/**
 * 对象分配性能测试
 * 测试 FMemory::Malloc/Free 的分配开销
 */
class FObjectAllocationBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("Object_Allocation"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试对象分配和释放的性能（FMemory::Malloc/Free）");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 10000; }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 分配和释放 100 个 64 字节对象 */
        const int32_t ObjectSize = 64;
        void* Ptrs[100];

        for (int32 i = 0; i < 100; ++i)
        {
            Ptrs[i] = FMemory::Malloc(ObjectSize);
            if (!Ptrs[i])
            {
                return false;
            }
        }

        for (int32 i = 0; i < 100; ++i)
        {
            FMemory::Free(Ptrs[i]);
        }

        return true;
    }
};

/**
 * 类型注册表查找性能测试
 * 测试 TMap 查找的性能
 */
class FRegistryLookupBenchmark : public IIrBenchmark
{
public:
    /** 获取测试名称 */
    virtual FString GetName() const override { return TEXT("Registry_Lookup"); }

    /** 获取测试描述 */
    virtual FString GetDescription() const override
    {
        return TEXT("测试类型注册表 TMap 查找的性能");
    }

    /** 获取建议的迭代次数 */
    virtual int32 GetSuggestedIterations() const override { return 100000; }

    /** 测试初始化 */
    virtual bool SetUp() override
    {
        /* 预填充 TMap */
        for (int32 i = 0; i < 100; ++i)
        {
            TestMap.Add(FString::Printf(TEXT("Type_%d"), i), i);
        }
        return true;
    }

    /** 执行单次测试迭代 */
    virtual bool Run() override
    {
        /* 查找 100 个类型 */
        for (int32 i = 0; i < 100; ++i)
        {
            int32* Found = TestMap.Find(FString::Printf(TEXT("Type_%d"), i));
            if (!Found)
            {
                return false;
            }
        }
        return true;
    }

    /** 测试清理 */
    virtual void TearDown() override
    {
        TestMap.Empty();
    }

private:
    /** 测试用 TMap */
    TMap<FString, int32> TestMap;
};

/** 创建并注册所有内置基准测试套件到框架 */
void FIrBuiltinBenchmarks::RegisterAll(FIrBenchmarkFramework& Framework)
{
    Framework.RegisterSuite(CreateSafepointSuite());
    Framework.RegisterSuite(CreateInlineCacheSuite());
    Framework.RegisterSuite(CreateGCWriteBarrierSuite());
    Framework.RegisterSuite(CreateObjectAllocationSuite());
    Framework.RegisterSuite(CreateRegistryLookupSuite());
}

/** 创建 Safepoint 机制性能测试套件 */
TUniquePtr<FIrBenchmarkSuite> FIrBuiltinBenchmarks::CreateSafepointSuite()
{
    TUniquePtr<FIrBenchmarkSuite> Suite = MakeUnique<FIrBenchmarkSuite>(TEXT("Safepoint"));
    Suite->AddBenchmark(MakeUnique<FSafepointCheckBenchmark>());
    Suite->AddBenchmark(MakeUnique<FSafepointSTWBenchmark>());
    return Suite;
}

/** 创建内联缓存性能测试套件 */
TUniquePtr<FIrBenchmarkSuite> FIrBuiltinBenchmarks::CreateInlineCacheSuite()
{
    TUniquePtr<FIrBenchmarkSuite> Suite = MakeUnique<FIrBenchmarkSuite>(TEXT("InlineCache"));
    Suite->AddBenchmark(MakeUnique<FInlineCacheMonomorphicBenchmark>());
    Suite->AddBenchmark(MakeUnique<FInlineCachePolymorphicBenchmark>());
    Suite->AddBenchmark(MakeUnique<FInlineCacheMissBenchmark>());
    return Suite;
}

/** 创建 GC 写屏障性能测试套件 */
TUniquePtr<FIrBenchmarkSuite> FIrBuiltinBenchmarks::CreateGCWriteBarrierSuite()
{
    TUniquePtr<FIrBenchmarkSuite> Suite = MakeUnique<FIrBenchmarkSuite>(TEXT("GC_WriteBarrier"));
    Suite->AddBenchmark(MakeUnique<FGCWriteBarrierBenchmark>());
    Suite->AddBenchmark(MakeUnique<FCardTableMarkDirtyBenchmark>());
    Suite->AddBenchmark(MakeUnique<FCardTableQueryBenchmark>());
    return Suite;
}

/** 创建对象分配性能测试套件 */
TUniquePtr<FIrBenchmarkSuite> FIrBuiltinBenchmarks::CreateObjectAllocationSuite()
{
    TUniquePtr<FIrBenchmarkSuite> Suite = MakeUnique<FIrBenchmarkSuite>(TEXT("ObjectAllocation"));
    Suite->AddBenchmark(MakeUnique<FObjectAllocationBenchmark>());
    return Suite;
}

/** 创建类型注册表查找性能测试套件 */
TUniquePtr<FIrBenchmarkSuite> FIrBuiltinBenchmarks::CreateRegistryLookupSuite()
{
    TUniquePtr<FIrBenchmarkSuite> Suite = MakeUnique<FIrBenchmarkSuite>(TEXT("RegistryLookup"));
    Suite->AddBenchmark(MakeUnique<FRegistryLookupBenchmark>());
    return Suite;
}
