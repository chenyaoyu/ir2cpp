#pragma once

#include "CoreMinimal.h"

/**
 * 多态内联缓存（Polymorphic Inline Cache, PIC）
 * 从单态IC升级到多态IC，缓存多个目标方法（通常3-4个），按命中率排序
 * 当调用目标的接收者类型在缓存中时直接跳转，否则回退到vtable查找并更新缓存
 * 参考 V8、JSC 等现代虚拟机的多态内联缓存实现
 */

/**
 * 内联缓存状态枚举
 * 描述缓存从单态到多态再到超态的演进过程
 */
enum class EIrCacheState : uint8_t
{
    Uninitialized = 0,  // 未初始化（首次调用）
    Monomorphic = 1,    // 单态（只有一个目标）
    Polymorphic = 2,    // 多态（2-4个目标）
    Megamorphic = 3,    // 超态（超过4个目标，回退到vtable）
};

/**
 * 内联缓存条目
 * 缓存单个接收者类型到目标方法的映射
 */
struct FIrCacheEntry
{
    /** 接收者类型ID */
    uint32_t ReceiverTypeId;
    /** 目标方法指针（原生函数指针或方法索引） */
    void* MethodPtr;
    /** 命中次数 */
    uint32_t HitCount;
    /** 最后访问时间（用于LRU淘汰，单调递增计数器值） */
    uint64_t LastAccessTime;
    /** 条目是否有效 */
    bool bIsValid;

    /** 默认构造 */
    FIrCacheEntry()
        : ReceiverTypeId(0)
        , MethodPtr(nullptr)
        , HitCount(0)
        , LastAccessTime(0)
        , bIsValid(false)
    {
    }

    /**
     * 重置缓存条目
     * @param InTime 当前时间计数器，用于重置访问时间
     */
    void Reset(uint64_t InTime = 0)
    {
        ReceiverTypeId = 0;
        MethodPtr = nullptr;
        HitCount = 0;
        LastAccessTime = InTime;
        bIsValid = false;
    }
};

/**
 * 内联缓存查找结果
 */
struct FIrCacheLookupResult
{
    /** 是否命中 */
    bool bHit;
    /** 命中时返回的方法指针 */
    void* MethodPtr;
    /** 命中的条目索引（未命中时为-1） */
    int32_t EntryIndex;

    /** 默认构造（未命中） */
    FIrCacheLookupResult()
        : bHit(false)
        , MethodPtr(nullptr)
        , EntryIndex(-1)
    {
    }

    /**
     * 命中构造
     * @param InMethodPtr 命中的方法指针
     * @param InEntryIndex 命中的条目索引
     */
    FIrCacheLookupResult(void* InMethodPtr, int32_t InEntryIndex)
        : bHit(true)
        , MethodPtr(InMethodPtr)
        , EntryIndex(InEntryIndex)
    {
    }
};

/**
 * 内联缓存统计信息
 */
struct FIrCacheStats
{
    /** 总缓存数 */
    uint32_t TotalCaches;
    /** 单态缓存数 */
    uint32_t MonomorphicCount;
    /** 多态缓存数 */
    uint32_t PolymorphicCount;
    /** 超态缓存数 */
    uint32_t MegamorphicCount;
    /** 总命中次数 */
    uint64_t TotalHitCount;
    /** 总未命中次数 */
    uint64_t TotalMissCount;
    /** 平均命中率（0.0~1.0） */
    double AverageHitRate;

    /** 默认构造 */
    FIrCacheStats()
        : TotalCaches(0)
        , MonomorphicCount(0)
        , PolymorphicCount(0)
        , MegamorphicCount(0)
        , TotalHitCount(0)
        , TotalMissCount(0)
        , AverageHitRate(0.0)
    {
    }
};

/**
 * 单个调用点的内联缓存
 * 管理一个虚方法调用点的多态缓存条目
 */
class FIrInlineCache
{
public:
    /** 默认构造 */
    FIrInlineCache();
    /**
     * 带参数构造
     * @param InCacheId 缓存ID
     * @param InCallSiteId 调用点ID（IR指令地址）
     * @param InMaxEntries 最大条目数
     */
    FIrInlineCache(uint32_t InCacheId, uint32_t InCallSiteId, int32_t InMaxEntries = 4);
    /** 析构 */
    ~FIrInlineCache();

    /**
     * 查找缓存
     * @param ReceiverTypeId 接收者类型ID
     * @return 查找结果（包含是否命中及方法指针）
     */
    FIrCacheLookupResult Lookup(uint32_t ReceiverTypeId);

    /**
     * 更新缓存
     * @param ReceiverTypeId 接收者类型ID
     * @param MethodPtr 目标方法指针
     */
    void Update(uint32_t ReceiverTypeId, void* MethodPtr);

    /** 获取当前缓存状态 */
    EIrCacheState GetState() const { return State; }

    /**
     * 获取命中率
     * @return 命中率（0.0~1.0）
     */
    double GetHitRate() const;

    /** 清除缓存 */
    void Clear();

    /**
     * 获取统计信息
     * @return 当前缓存的统计信息
     */
    FIrCacheStats GetStats() const;

    /**
     * 从单态升级到多态
     * @param ReceiverTypeId 新的接收者类型ID
     * @param MethodPtr 新的目标方法指针
     */
    void PromoteToPolymorphic(uint32_t ReceiverTypeId, void* MethodPtr);

    /** 从多态升级到超态 */
    void PromoteToMegamorphic();

    /** 淘汰最久未使用的条目 */
    void EvictLRU();

    /** 获取缓存ID */
    uint32_t GetCacheId() const { return CacheId; }
    /** 获取调用点ID */
    uint32_t GetCallSiteId() const { return CallSiteId; }
    /** 获取最大条目数 */
    int32_t GetMaxEntries() const { return MaxEntries; }
    /**
     * 设置最大条目数
     * @param InMaxEntries 新的最大条目数
     */
    void SetMaxEntries(int32_t InMaxEntries) { MaxEntries = InMaxEntries; }
    /** 获取未命中次数 */
    uint32_t GetMissCount() const { return MissCount; }
    /** 获取总命中次数 */
    uint32_t GetHitCount() const { return HitCount; }
    /** 获取总查找次数 */
    uint32_t GetLookupCount() const { return LookupCount; }
    /** 获取当前有效条目数 */
    int32_t GetEntryCount() const { return EntryCount; }

    /**
     * 获取全局时间计数器（单调递增，用于LRU）
     * @return 当前时间计数器值
     */
    static uint64_t GetGlobalTimeCounter();

private:
    /**
     * 查找条目索引
     * @param ReceiverTypeId 接收者类型ID
     * @return 条目索引（未找到返回-1）
     */
    int32_t FindEntryIndex(uint32_t ReceiverTypeId) const;

    /**
     * 添加新条目
     * @param ReceiverTypeId 接收者类型ID
     * @param MethodPtr 目标方法指针
     * @return 新条目的索引
     */
    int32_t AddEntry(uint32_t ReceiverTypeId, void* MethodPtr);

    /**
     * 更新已有条目的命中信息
     * @param Index 条目索引
     */
    void TouchEntry(int32_t Index);

    /** 缓存ID */
    uint32_t CacheId;
    /** 调用点ID（IR指令地址） */
    uint32_t CallSiteId;
    /** 缓存状态 */
    EIrCacheState State;
    /** 缓存条目数组（最多4个） */
    FIrCacheEntry Entries[4];
    /** 最大条目数（默认4） */
    int32_t MaxEntries;
    /** 当前有效条目数 */
    int32_t EntryCount;
    /** 未命中次数 */
    uint32_t MissCount;
    /** 总命中次数 */
    uint32_t HitCount;
    /** 总查找次数 */
    uint32_t LookupCount;
    /** 全局时间计数器（用于LRU淘汰，单调递增） */
    static uint64_t GlobalTimeCounter;
};
