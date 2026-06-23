#include "Interpreter/InlineCache.h"

/** 全局时间计数器初始化（单调递增，用于LRU淘汰） */
uint64_t FIrInlineCache::GlobalTimeCounter = 0;

FIrInlineCache::FIrInlineCache()
    : CacheId(0)
    , CallSiteId(0)
    , State(EIrCacheState::Uninitialized)
    , MaxEntries(4)
    , EntryCount(0)
    , MissCount(0)
    , HitCount(0)
    , LookupCount(0)
{
    /* 初始化所有条目为无效状态 */
    for (int32_t i = 0; i < 4; ++i)
    {
        Entries[i].Reset();
    }
}

FIrInlineCache::FIrInlineCache(uint32_t InCacheId, uint32_t InCallSiteId, int32_t InMaxEntries)
    : CacheId(InCacheId)
    , CallSiteId(InCallSiteId)
    , State(EIrCacheState::Uninitialized)
    , MaxEntries(InMaxEntries > 4 ? 4 : (InMaxEntries < 1 ? 1 : InMaxEntries))
    , EntryCount(0)
    , MissCount(0)
    , HitCount(0)
    , LookupCount(0)
{
    /* 初始化所有条目为无效状态 */
    for (int32_t i = 0; i < 4; ++i)
    {
        Entries[i].Reset();
    }
}

FIrInlineCache::~FIrInlineCache()
{
    /* 清除缓存 */
    Clear();
}

FIrCacheLookupResult FIrInlineCache::Lookup(uint32_t ReceiverTypeId)
{
    ++LookupCount;

    /* 超态：直接返回未命中，回退到vtable查找 */
    if (State == EIrCacheState::Megamorphic)
    {
        ++MissCount;
        return FIrCacheLookupResult();
    }

    /* 查找匹配的条目 */
    int32_t Index = FindEntryIndex(ReceiverTypeId);
    if (Index >= 0)
    {
        /* 命中：更新命中信息 */
        ++HitCount;
        TouchEntry(Index);
        return FIrCacheLookupResult(Entries[Index].MethodPtr, Index);
    }

    /* 未命中 */
    ++MissCount;
    return FIrCacheLookupResult();
}

void FIrInlineCache::Update(uint32_t ReceiverTypeId, void* MethodPtr)
{
    /* 超态：不再更新缓存，直接回退到vtable */
    if (State == EIrCacheState::Megamorphic)
    {
        return;
    }

    /* 检查是否已存在该接收者类型的条目 */
    int32_t Index = FindEntryIndex(ReceiverTypeId);
    if (Index >= 0)
    {
        /* 已存在：更新方法指针和命中信息 */
        Entries[Index].MethodPtr = MethodPtr;
        TouchEntry(Index);
        return;
    }

    /* 新的接收者类型，根据当前状态决定如何处理 */
    switch (State)
    {
    case EIrCacheState::Uninitialized:
        /* 首次调用：升级为单态 */
        AddEntry(ReceiverTypeId, MethodPtr);
        State = EIrCacheState::Monomorphic;
        break;

    case EIrCacheState::Monomorphic:
        /* 单态升级到多态 */
        PromoteToPolymorphic(ReceiverTypeId, MethodPtr);
        break;

    case EIrCacheState::Polymorphic:
        /* 多态：检查是否还有空位 */
        if (EntryCount < MaxEntries)
        {
            AddEntry(ReceiverTypeId, MethodPtr);
        }
        else
        {
            /* 缓存已满：淘汰最久未使用的条目，添加新条目 */
            EvictLRU();
            AddEntry(ReceiverTypeId, MethodPtr);
        }
        /* 如果达到最大条目数，保持多态状态 */
        break;

    case EIrCacheState::Megamorphic:
        /* 超态：不再更新缓存 */
        break;
    }
}

double FIrInlineCache::GetHitRate() const
{
    if (LookupCount == 0)
    {
        return 0.0;
    }
    return static_cast<double>(HitCount) / static_cast<double>(LookupCount);
}

void FIrInlineCache::Clear()
{
    /* 重置所有条目 */
    for (int32_t i = 0; i < 4; ++i)
    {
        Entries[i].Reset();
    }
    State = EIrCacheState::Uninitialized;
    EntryCount = 0;
    MissCount = 0;
    HitCount = 0;
    LookupCount = 0;
}

FIrCacheStats FIrInlineCache::GetStats() const
{
    FIrCacheStats Stats;
    Stats.TotalCaches = 1;
    switch (State)
    {
    case EIrCacheState::Uninitialized:
        Stats.MonomorphicCount = 0;
        Stats.PolymorphicCount = 0;
        Stats.MegamorphicCount = 0;
        break;
    case EIrCacheState::Monomorphic:
        Stats.MonomorphicCount = 1;
        break;
    case EIrCacheState::Polymorphic:
        Stats.PolymorphicCount = 1;
        break;
    case EIrCacheState::Megamorphic:
        Stats.MegamorphicCount = 1;
        break;
    }
    Stats.TotalHitCount = HitCount;
    Stats.TotalMissCount = MissCount;
    Stats.AverageHitRate = GetHitRate();
    return Stats;
}

void FIrInlineCache::PromoteToPolymorphic(uint32_t ReceiverTypeId, void* MethodPtr)
{
    /* 从单态升级到多态：保留原有条目，添加新条目 */
    if (State != EIrCacheState::Monomorphic && State != EIrCacheState::Uninitialized)
    {
        /* 非单态状态，不执行升级 */
        return;
    }

    /* 添加新条目 */
    AddEntry(ReceiverTypeId, MethodPtr);

    /* 检查是否需要进一步升级到超态 */
    if (EntryCount > MaxEntries)
    {
        PromoteToMegamorphic();
    }
    else
    {
        State = EIrCacheState::Polymorphic;
    }
}

void FIrInlineCache::PromoteToMegamorphic()
{
    /* 从多态升级到超态：清空缓存条目，后续调用直接走vtable */
    State = EIrCacheState::Megamorphic;
    /* 超态下保留条目数据但不使用，便于调试和统计 */
}

void FIrInlineCache::EvictLRU()
{
    if (EntryCount == 0)
    {
        return;
    }

    /* 查找最久未使用的条目（LastAccessTime 最小） */
    int32_t LruIndex = 0;
    uint64_t MinTime = Entries[0].LastAccessTime;
    for (int32_t i = 1; i < EntryCount; ++i)
    {
        if (Entries[i].LastAccessTime < MinTime)
        {
            MinTime = Entries[i].LastAccessTime;
            LruIndex = i;
        }
    }

    /* 将被淘汰条目之后的所有条目前移，覆盖被淘汰的条目 */
    for (int32_t i = LruIndex; i < EntryCount - 1; ++i)
    {
        Entries[i] = Entries[i + 1];
    }

    /* 重置最后一个条目 */
    Entries[EntryCount - 1].Reset();
    --EntryCount;
}

uint64_t FIrInlineCache::GetGlobalTimeCounter()
{
    return GlobalTimeCounter;
}

int32_t FIrInlineCache::FindEntryIndex(uint32_t ReceiverTypeId) const
{
    for (int32_t i = 0; i < EntryCount; ++i)
    {
        if (Entries[i].bIsValid && Entries[i].ReceiverTypeId == ReceiverTypeId)
        {
            return i;
        }
    }
    return -1;
}

int32_t FIrInlineCache::AddEntry(uint32_t ReceiverTypeId, void* MethodPtr)
{
    if (EntryCount >= MaxEntries || EntryCount >= 4)
    {
        /* 缓存已满，返回-1表示添加失败 */
        return -1;
    }

    int32_t NewIndex = EntryCount;
    Entries[NewIndex].ReceiverTypeId = ReceiverTypeId;
    Entries[NewIndex].MethodPtr = MethodPtr;
    Entries[NewIndex].HitCount = 1;
    ++GlobalTimeCounter;
    Entries[NewIndex].LastAccessTime = GlobalTimeCounter;
    Entries[NewIndex].bIsValid = true;
    ++EntryCount;

    return NewIndex;
}

void FIrInlineCache::TouchEntry(int32_t Index)
{
    if (Index < 0 || Index >= EntryCount)
    {
        return;
    }
    ++Entries[Index].HitCount;
    ++GlobalTimeCounter;
    Entries[Index].LastAccessTime = GlobalTimeCounter;
}
