#include "Interpreter/InlineCacheManager.h"
#include "ThreadSafety/IrCriticalSection.h"

FIrInlineCacheManager::FIrInlineCacheManager()
    : NextCacheId(1)
    , MaxEntriesPerCache(4)
    , MaxCacheCount(4096)
    , bCacheEnabled(true)
{
}

FIrInlineCacheManager::~FIrInlineCacheManager()
{
    /* 清除所有缓存 */
    ClearAllCaches();
}

void FIrInlineCacheManager::Initialize()
{
    /* 初始化缓存管理器：重置状态，启用缓存 */
    FIrScopeLock Lock(ManagerLock);
    CacheMap.Empty();
    NextCacheId = 1;
    MaxEntriesPerCache = 4;
    MaxCacheCount = 4096;
    bCacheEnabled = true;
}

void FIrInlineCacheManager::Shutdown()
{
    /* 关闭缓存管理器：清除所有缓存数据 */
    FIrScopeLock Lock(ManagerLock);
    CacheMap.Empty();
    bCacheEnabled = false;
}

FIrInlineCache* FIrInlineCacheManager::GetOrCreateCache(uint32_t CallSiteId)
{
    if (!bCacheEnabled)
    {
        return nullptr;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 查找现有缓存 */
    FIrInlineCache* ExistingCache = CacheMap.Find(CallSiteId);
    if (ExistingCache)
    {
        return ExistingCache;
    }

    /* 检查缓存数量是否达到上限 */
    if (CacheMap.Num() >= MaxCacheCount)
    {
        /* 压缩缓存，腾出空间 */
        CompactCaches();
    }

    /* 创建新缓存 */
    uint32_t NewCacheId = GenerateCacheId();
    FIrInlineCache NewCache(NewCacheId, CallSiteId, MaxEntriesPerCache);
    FIrInlineCache* AddedCache = &CacheMap.Add(CallSiteId, MoveTemp(NewCache));
    return AddedCache;
}

FIrInlineCache* FIrInlineCacheManager::FindCache(uint32_t CallSiteId)
{
    if (!bCacheEnabled)
    {
        return nullptr;
    }

    FIrScopeLock Lock(ManagerLock);
    return CacheMap.Find(CallSiteId);
}

const FIrInlineCache* FIrInlineCacheManager::FindCache(uint32_t CallSiteId) const
{
    if (!bCacheEnabled)
    {
        return nullptr;
    }

    FIrScopeLock Lock(ManagerLock);
    return CacheMap.Find(CallSiteId);
}

FIrCacheLookupResult FIrInlineCacheManager::LookupCache(uint32_t CallSiteId, uint32_t ReceiverTypeId)
{
    if (!bCacheEnabled)
    {
        return FIrCacheLookupResult();
    }

    FIrScopeLock Lock(ManagerLock);
    FIrInlineCache* Cache = CacheMap.Find(CallSiteId);
    if (!Cache)
    {
        return FIrCacheLookupResult();
    }
    return Cache->Lookup(ReceiverTypeId);
}

void FIrInlineCacheManager::UpdateCache(uint32_t CallSiteId, uint32_t ReceiverTypeId, void* MethodPtr)
{
    if (!bCacheEnabled)
    {
        return;
    }

    FIrScopeLock Lock(ManagerLock);
    FIrInlineCache* Cache = CacheMap.Find(CallSiteId);
    if (!Cache)
    {
        /* 缓存不存在，创建新缓存 */
        uint32_t NewCacheId = GenerateCacheId();
        FIrInlineCache NewCache(NewCacheId, CallSiteId, MaxEntriesPerCache);
        Cache = &CacheMap.Add(CallSiteId, MoveTemp(NewCache));
    }
    Cache->Update(ReceiverTypeId, MethodPtr);
}

void FIrInlineCacheManager::ClearAllCaches()
{
    FIrScopeLock Lock(ManagerLock);
    CacheMap.Empty();
}

void FIrInlineCacheManager::ClearCache(uint32_t CallSiteId)
{
    FIrScopeLock Lock(ManagerLock);
    FIrInlineCache* Cache = CacheMap.Find(CallSiteId);
    if (Cache)
    {
        Cache->Clear();
    }
}

FIrCacheStats FIrInlineCacheManager::GetAllStats() const
{
    FIrScopeLock Lock(ManagerLock);

    FIrCacheStats TotalStats;
    TotalStats.TotalCaches = static_cast<uint32_t>(CacheMap.Num());

    uint64_t TotalHits = 0;
    uint64_t TotalMisses = 0;
    uint64_t TotalLookups = 0;

    for (const auto& Pair : CacheMap)
    {
        const FIrInlineCache& Cache = Pair.Value;
        switch (Cache.GetState())
        {
        case EIrCacheState::Uninitialized:
            break;
        case EIrCacheState::Monomorphic:
            ++TotalStats.MonomorphicCount;
            break;
        case EIrCacheState::Polymorphic:
            ++TotalStats.PolymorphicCount;
            break;
        case EIrCacheState::Megamorphic:
            ++TotalStats.MegamorphicCount;
            break;
        }
        TotalHits += Cache.GetHitCount();
        TotalMisses += Cache.GetMissCount();
        TotalLookups += Cache.GetLookupCount();
    }

    TotalStats.TotalHitCount = TotalHits;
    TotalStats.TotalMissCount = TotalMisses;

    if (TotalLookups > 0)
    {
        TotalStats.AverageHitRate = static_cast<double>(TotalHits) / static_cast<double>(TotalLookups);
    }
    else
    {
        TotalStats.AverageHitRate = 0.0;
    }

    return TotalStats;
}

int32_t FIrInlineCacheManager::GetCacheCount() const
{
    FIrScopeLock Lock(ManagerLock);
    return CacheMap.Num();
}

void FIrInlineCacheManager::SetMaxEntriesPerCache(int32_t Max)
{
    FIrScopeLock Lock(ManagerLock);
    /* 限制最大条目数在1-4之间 */
    MaxEntriesPerCache = (Max < 1) ? 1 : ((Max > 4) ? 4 : Max);

    /* 更新所有现有缓存的最大条目数 */
    for (auto& Pair : CacheMap)
    {
        Pair.Value.SetMaxEntries(MaxEntriesPerCache);
    }
}

void FIrInlineCacheManager::SetMaxCacheCount(int32_t Max)
{
    FIrScopeLock Lock(ManagerLock);
    MaxCacheCount = (Max < 1) ? 1 : Max;
}

void FIrInlineCacheManager::EnableCache()
{
    FIrScopeLock Lock(ManagerLock);
    bCacheEnabled = true;
}

void FIrInlineCacheManager::DisableCache()
{
    FIrScopeLock Lock(ManagerLock);
    bCacheEnabled = false;
    /* 禁用缓存时清除所有缓存数据 */
    CacheMap.Empty();
}

void FIrInlineCacheManager::CompactCaches()
{
    /* 注意：调用方应已持有 ManagerLock */
    if (CacheMap.Num() == 0)
    {
        return;
    }

    /* 收集所有缓存的命中率和调用点ID */
    struct FCacheHitInfo
    {
        uint32_t CallSiteId;
        double HitRate;
        uint32_t LookupCount;
    };

    TArray<FCacheHitInfo> CacheInfos;
    CacheInfos.Reserve(CacheMap.Num());

    for (const auto& Pair : CacheMap)
    {
        FCacheHitInfo Info;
        Info.CallSiteId = Pair.Key;
        Info.HitRate = Pair.Value.GetHitRate();
        Info.LookupCount = Pair.Value.GetLookupCount();
        CacheInfos.Add(Info);
    }

    /* 按命中率升序排序（命中率低的排在前面，优先淘汰） */
    CacheInfos.Sort([](const FCacheHitInfo& A, const FCacheHitInfo& B)
    {
        if (A.HitRate != B.HitRate)
        {
            return A.HitRate < B.HitRate;
        }
        /* 命中率相同时，查找次数少的优先淘汰 */
        return A.LookupCount < B.LookupCount;
    });

    /* 淘汰命中率最低的一半缓存（但保留至少一半） */
    int32_t TargetCount = CacheMap.Num() / 2;
    if (TargetCount < 1)
    {
        TargetCount = 1;
    }

    int32_t ToRemove = CacheMap.Num() - TargetCount;
    for (int32_t i = 0; i < ToRemove && i < CacheInfos.Num(); ++i)
    {
        CacheMap.Remove(CacheInfos[i].CallSiteId);
    }
}

uint32_t FIrInlineCacheManager::GenerateCacheId()
{
    /* 注意：调用方应已持有 ManagerLock */
    return NextCacheId++;
}
