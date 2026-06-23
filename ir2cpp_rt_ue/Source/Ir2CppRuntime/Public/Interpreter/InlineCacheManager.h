#pragma once

#include "CoreMinimal.h"
#include "Interpreter/InlineCache.h"

/**
 * 内联缓存管理器
 * 管理所有调用点的多态内联缓存
 * 负责缓存的创建、查找、更新、清除和统计
 * 线程安全（使用FCriticalSection）
 */
class FIrInlineCacheManager
{
public:
    /** 构造缓存管理器 */
    FIrInlineCacheManager();
    /** 析构缓存管理器 */
    ~FIrInlineCacheManager();

    /** 初始化缓存管理器 */
    void Initialize();

    /** 关闭缓存管理器，释放资源 */
    void Shutdown();

    /**
     * 获取或创建调用点的缓存
     * @param CallSiteId 调用点ID（IR指令地址）
     * @return 缓存指针（始终非空，不存在时自动创建）
     */
    FIrInlineCache* GetOrCreateCache(uint32_t CallSiteId);

    /**
     * 查找缓存
     * @param CallSiteId 调用点ID
     * @return 缓存指针（不存在返回nullptr）
     */
    FIrInlineCache* FindCache(uint32_t CallSiteId);

    /**
     * 查找缓存（只读）
     * @param CallSiteId 调用点ID
     * @return 缓存指针（不存在返回nullptr）
     */
    const FIrInlineCache* FindCache(uint32_t CallSiteId) const;

    /**
     * 查找缓存（便捷方法）
     * @param CallSiteId 调用点ID
     * @param ReceiverTypeId 接收者类型ID
     * @return 查找结果
     */
    FIrCacheLookupResult LookupCache(uint32_t CallSiteId, uint32_t ReceiverTypeId);

    /**
     * 更新缓存（便捷方法）
     * @param CallSiteId 调用点ID
     * @param ReceiverTypeId 接收者类型ID
     * @param MethodPtr 目标方法指针
     */
    void UpdateCache(uint32_t CallSiteId, uint32_t ReceiverTypeId, void* MethodPtr);

    /** 清除所有缓存 */
    void ClearAllCaches();

    /**
     * 清除指定缓存
     * @param CallSiteId 调用点ID
     */
    void ClearCache(uint32_t CallSiteId);

    /**
     * 获取所有缓存统计
     * @return 汇总统计信息
     */
    FIrCacheStats GetAllStats() const;

    /**
     * 获取缓存数量
     * @return 当前管理的缓存数量
     */
    int32_t GetCacheCount() const;

    /**
     * 设置每个缓存的最大条目数
     * @param Max 最大条目数（1-4）
     */
    void SetMaxEntriesPerCache(int32_t Max);

    /**
     * 设置最大缓存数量
     * @param Max 最大缓存数量
     */
    void SetMaxCacheCount(int32_t Max);

    /** 启用缓存 */
    void EnableCache();

    /** 禁用缓存 */
    void DisableCache();

    /**
     * 检查缓存是否启用
     * @return true 表示缓存已启用
     */
    bool IsCacheEnabled() const { return bCacheEnabled; }

    /** 压缩缓存（清除低命中率的缓存） */
    void CompactCaches();

private:
    /**
     * 生成新的缓存ID
     * @return 新的缓存ID
     */
    uint32_t GenerateCacheId();

    /** 缓存映射表（调用点ID -> 缓存对象） */
    TMap<uint32_t, FIrInlineCache> CacheMap;
    /** 管理器锁（保证线程安全） */
    mutable FCriticalSection ManagerLock;
    /** 下一个缓存ID */
    uint32_t NextCacheId;
    /** 每个缓存的最大条目数 */
    int32_t MaxEntriesPerCache;
    /** 最大缓存数量 */
    int32_t MaxCacheCount;
    /** 缓存是否启用 */
    bool bCacheEnabled;
};
