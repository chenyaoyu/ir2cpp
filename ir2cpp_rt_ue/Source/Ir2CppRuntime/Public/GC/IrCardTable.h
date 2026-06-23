#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

/**
 * 卡表写屏障（Card Table Write Barrier）
 * 参考 libil2cpp card_table 和 BoehmGC 的卡表机制
 *
 * 核心思想：
 *  1. 将堆内存划分为固定大小的卡（Card，默认 512 字节）
 *  2. 每个卡在卡表中对应一个脏标记位
 *  3. 写屏障在写入引用时，标记目标地址所在的卡为脏
 *  4. GC 只扫描脏卡中的对象引用字段，减少扫描范围
 *
 * 优势：
 *  - 相比 DirtyObjects 对象级标记，卡表是卡级（512 字节）细粒度标记
 *  - 大对象（如数组）只有发生写入的卡需要扫描，而非整个对象
 *  - 批量清理效率高，O(脏卡数) 而非 O(对象数)
 *
 * 实现说明：
 *  - 使用 TMap<uintptr_t, uint8> 存储脏卡，键是卡起始地址，值是脏标记
 *  - 只有发生写入的卡才在 TMap 中，内存开销小
 *  - 与现有 DirtyObjects 机制共存，互不冲突
 */
class FIrCardTable
{
public:
    /** 卡大小（字节），参考 BoehmGC 默认值 512 */
    static constexpr int32 CARD_SIZE = 512;
    /** 卡大小掩码，用于地址对齐到卡起始地址 */
    static constexpr uintptr_t CARD_MASK = ~(static_cast<uintptr_t>(CARD_SIZE - 1));

    /** 构造函数 */
    FIrCardTable();
    /** 析构函数 */
    ~FIrCardTable();

    /** 初始化卡表 */
    bool Initialize();
    /** 关闭卡表，释放资源 */
    void Shutdown();

    /**
     * 标记指定地址所在的卡为脏（精确写屏障）
     * @param Address 发生引用写入的目标地址
     */
    void MarkCardDirty(void* Address);

    /**
     * 检查指定地址所在的卡是否为脏
     * @param Address 待检查的地址
     * @return true 表示卡为脏，false 表示卡为干净
     */
    bool IsCardDirty(void* Address) const;

    /**
     * 标记对象覆盖的所有卡为脏
     * 用于对象整体引用变更场景（如对象迁移）
     * @param Object 热更新对象指针
     * @param ObjectSize 对象总大小（含 UIrObject 头部）
     */
    void MarkObjectDirty(UIrObject* Object, int32 ObjectSize);

    /**
     * 获取所有脏卡地址列表
     * @return 脏卡起始地址数组
     */
    TArray<uintptr_t> GetDirtyCards() const;

    /**
     * 清除所有脏卡标记（GC 扫描完成后调用）
     * @return 本次清理的脏卡数量
     */
    int32 ClearAllDirtyCards();

    /**
     * 清除指定地址所在的卡标记
     * @param Address 待清除的卡地址
     */
    void ClearCard(void* Address);

    /**
     * 获取脏卡数量
     * @return 当前脏卡总数
     */
    int32 GetDirtyCardCount() const;

    /**
     * 获取卡表统计报告
     * @return 统计信息字符串
     */
    FString GetStatsReport() const;

    /**
     * 检查指定地址范围是否有脏卡
     * @param StartAddr 起始地址
     * @param EndAddr 结束地址（不含）
     * @return true 表示范围内有脏卡
     */
    bool HasDirtyCardInRange(void* StartAddr, void* EndAddr) const;

    /**
     * 获取卡起始地址
     * @param Address 任意堆地址
     * @return 该地址所在卡的起始地址
     */
    static uintptr_t GetCardStart(void* Address);

    /**
     * 计算指定地址范围覆盖的卡数量
     * @param StartAddr 起始地址
     * @param EndAddr 结束地址（不含）
     * @return 覆盖的卡数量
     */
    static int32 CalcCardCount(void* StartAddr, void* EndAddr);

private:
    /** 卡表：键是卡起始地址，值是脏标记（0=干净，1=脏） */
    TMap<uintptr_t, uint8> CardTable;
    /** 卡表锁，保护 CardTable 并发访问 */
    mutable FCriticalSection CardTableLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 统计：累计标记脏卡次数 */
    int64 MarkDirtyCount;
    /** 统计：累计清理脏卡次数 */
    int64 ClearDirtyCount;
    /** 统计：累计查询脏卡次数 */
    mutable int64 QueryCount;
};
