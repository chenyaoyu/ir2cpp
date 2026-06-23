#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"
#include "Metadata/MetadataTypes.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrCardTable;
class FIrPlatformAdapter;

/**
 * GC 触发级别枚举
 * 描述 GC 触发的紧急程度，用于选择增量 GC 或全量 GC
 */
enum class EIrGCTriggerLevel : uint8
{
    Incremental = 0,    // 增量 GC，只扫描脏对象和脏卡
    Full = 1,           // 全量 GC，扫描所有追踪对象
    Emergency = 2,      // 紧急 GC，全量 GC 并释放缓存
};

/**
 * GC 集成模块
 * 与 Unreal GC 的 AddReferencedObjects 集成
 * 参考 libil2cpp GarbageCollector 抽象接口 + BoehmGC 实现
 */
class FIrGCIntegration : public FGCObject
{
public:
    /** 初始化 GC 集成 */
    bool Initialize();
    /** 关闭 GC 集成 */
    void Shutdown();

    /** 注册热更新对象到 GC 追踪系统 */
    void TrackObject(UIrObject* Object);
    /** 从 GC 追踪系统移除对象 */
    void UntrackObject(UIrObject* Object);

    /** 通过 FMemory::Malloc 分配热更新对象（参考 libil2cpp il2cpp_codegen_object_new） */
    UIrObject* AllocateObject(int32_t Size, FIrTypeDef* Type);

    /** 写屏障：引用字段修改时通知 GC（参考 libil2cpp WriteBarrier::GenericStore） */
    void WriteBarrier(void** Target, void* Value);

    /** 为热更新类型生成 GC 描述符（参考 libil2cpp gc_desc 字段） */
    void* GenerateGCDesc(FIrTypeDef* Type);

    /** 标记对象为脏（引用字段发生变更），供下次 GC 扫描使用 */
    void MarkDirty(UIrObject* Object);
    /** 检查对象是否为脏 */
    bool IsDirty(UIrObject* Object) const;
    /** 清除所有脏标记（GC 扫描完成后调用） */
    void ClearDirty();
    /** 获取全局 GC 集成单例（供写屏障使用） */
    static FIrGCIntegration& Get();

    /**
     * 遍历所有追踪的对象
     * @param Callback 回调函数，返回false时停止遍历
     */
    void ForEachTrackedObject(TFunctionRef<bool(UIrObject*)> Callback) const;

    // FGCObject 接口
    /** 收集引用对象（GC 回调） */
    virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
    /** 获取引用者名称 */
    virtual FString GetReferencerName() const override;

    /**
     * 获取卡表指针（Phase 6：精确写屏障）
     * @return 卡表实例指针，未初始化时返回 nullptr
     */
    FIrCardTable* GetCardTable() const;

    /**
     * 设置卡表指针（由 HotUpdateManager 在初始化时设置）
     * @param InCardTable 卡表实例指针
     */
    void SetCardTable(FIrCardTable* InCardTable);

    /**
     * 卡表写屏障：标记目标地址所在的卡为脏（精确写屏障）
     * @param Target 发生引用写入的目标地址
     */
    void CardTableWriteBarrier(void** Target);

    /**
     * 获取卡表脏卡数量
     * @return 脏卡总数
     */
    int32 GetDirtyCardCount() const;

    /**
     * 清除所有脏卡标记（GC 扫描完成后调用）
     * @return 清理的脏卡数量
     */
    int32 ClearDirtyCards();

    /**
     * 获取卡表统计报告
     * @return 统计信息字符串
     */
    FString GetCardTableStatsReport() const;

    /**
     * 设置平台适配器（Phase 7：iOS 内存压力适配）
     * 设置后 GC 会注册内存压力回调，iOS 内存警告时自动触发 GC
     * @param InPlatformAdapter 平台适配器指针
     */
    void SetPlatformAdapter(FIrPlatformAdapter* InPlatformAdapter);

    /**
     * 处理内存压力通知（Phase 7：iOS 内存压力适配）
     * 根据内存压力级别触发不同级别的 GC
     * @param PressureLevel 内存压力级别
     */
    void HandleMemoryPressure(uint8 PressureLevel);

    /**
     * 主动触发 GC（Phase 7：iOS 内存压力适配）
     * @param TriggerLevel GC 触发级别
     * @return 回收的对象数量
     */
    int32 TriggerGC(EIrGCTriggerLevel TriggerLevel);

    /**
     * 获取追踪对象数量
     * @return 当前追踪的对象总数
     */
    int32 GetTrackedObjectCount() const;

private:
    /** 所有活跃的热更新对象 */
    TSet<UIrObject*> TrackedObjects;
    /** 类型到GC描述符映射 */
    TMap<FIrTypeDef*, void*> GCDescMap;
    /** 引用字段发生变更的对象集合（脏对象），供 GC 增量扫描使用 */
    TSet<UIrObject*> DirtyObjects;
    /** 全局单例指针 */
    static FIrGCIntegration* Singleton;
    /** GC 锁（mutable 允许 const 方法加锁） */
    mutable FCriticalSection GCLock;
    /** 卡表指针（Phase 6：精确写屏障，由 HotUpdateManager 拥有并设置） */
    FIrCardTable* CardTablePtr = nullptr;
    /** 平台适配器指针（Phase 7：iOS 内存压力适配，由 HotUpdateManager 拥有并设置） */
    FIrPlatformAdapter* PlatformAdapterPtr = nullptr;
    /** 是否已注册内存压力回调 */
    bool bMemoryPressureCallbackRegistered = false;
    /** 上次 GC 触发时间戳（Phase 7：频率控制，避免频繁 GC 影响性能） */
    double LastGCTimestamp = 0.0;
    /** GC 最小触发间隔（秒，Phase 7：频率控制） */
    static constexpr double MIN_GC_INTERVAL_SECONDS = 1.0;
};
