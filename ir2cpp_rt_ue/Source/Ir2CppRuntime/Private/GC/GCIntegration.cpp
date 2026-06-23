#include "GC/GCIntegration.h"
#include "GC/IrCardTable.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/UObjectIterator.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Platform/PlatformAdapter.h"

/** 全局单例指针 */
FIrGCIntegration* FIrGCIntegration::Singleton = nullptr;

FIrGCIntegration::FIrGCIntegration() = default;

FIrGCIntegration::~FIrGCIntegration()
{
    Shutdown();
}

bool FIrGCIntegration::Initialize()
{
    /* 初始化追踪集合和描述符映射 */
    TrackedObjects.Empty();
    GCDescMap.Empty();
    DirtyObjects.Empty();
    CardTablePtr = nullptr;
    Singleton = this;
    return true;
}

void FIrGCIntegration::Shutdown()
{
    /* 清理 GC 描述符 */
    for (auto& Pair : GCDescMap)
    {
        if (Pair.Value)
        {
            FMemory::Free(Pair.Value);
            Pair.Value = nullptr;
        }
    }
    GCDescMap.Empty();

    /* 清理追踪集合（不释放对象本身，由分配器管理） */
    TrackedObjects.Empty();
    DirtyObjects.Empty();

    /* 卡表由 HotUpdateManager 拥有，这里只置空指针 */
    CardTablePtr = nullptr;

    if (Singleton == this)
    {
        Singleton = nullptr;
    }
}

void FIrGCIntegration::TrackObject(UIrObject* Object)
{
    FIrScopeLock Lock(GCLock);
    if (!Object)
    {
        return;
    }

    TrackedObjects.Add(Object);
}

void FIrGCIntegration::UntrackObject(UIrObject* Object)
{
    FIrScopeLock Lock(GCLock);
    if (!Object)
    {
        return;
    }

    TrackedObjects.Remove(Object);
    DirtyObjects.Remove(Object);
}

UIrObject* FIrGCIntegration::AllocateObject(int32_t Size, FIrTypeDef* Type)
{
    FIrScopeLock Lock(GCLock);
    if (Size <= 0)
    {
        return nullptr;
    }

    /* 参考 libil2cpp il2cpp_codegen_object_new：
     * 分配 UIrObject 头部 + 实例字段数据 */
    int32_t TotalSize = sizeof(UIrObject) + Size;

    /* 对齐到指针大小 */
    TotalSize = Align(TotalSize, sizeof(void*));

    /* 使用 FMemory::Malloc 分配内存 */
    UIrObject* Object = static_cast<UIrObject*>(FMemory::Malloc(TotalSize, sizeof(void*)));
    if (!Object)
    {
        return nullptr;
    }

    /* 零初始化 */
    FMemory::Memzero(Object, TotalSize);

    /* 设置类型 ID 和虚表指针 */
    if (Type)
    {
        Object->TypeId = Type->TypeId;
        Object->VTable = &(Type->VTable);
    }

    /* 设置字段数据起始指针（紧接 UIrObject 头部之后） */
    Object->FieldsData = reinterpret_cast<uint8*>(Object) + sizeof(UIrObject);

    /* 注册到 GC 追踪系统 */
    TrackObject(Object);

    return Object;
}

void FIrGCIntegration::WriteBarrier(void** Target, void* Value)
{
    FIrScopeLock Lock(GCLock);
    if (!Target)
    {
        return;
    }

    /* 参考 libil2cpp WriteBarrier::GenericStore：
     * 先写入值，再标记脏对象供 GC 扫描使用 */
    *Target = Value;

    /* Phase 6：卡表精确写屏障
     * 标记目标地址所在的卡为脏，GC 只扫描脏卡中的引用字段
     * 相比 DirtyObjects 对象级标记，卡表是卡级（512 字节）细粒度标记
     * 大对象（如数组）只有发生写入的卡需要扫描 */
    if (CardTablePtr)
    {
        CardTablePtr->MarkCardDirty(Target);
    }

    /* 将目标对象标记为脏，确保 GC 可达性分析正确 */
    /* 尝试从 Target 地址反推所属的 UIrObject */
    UIrObject* OwnerObj = nullptr;
    for (UIrObject* Obj : TrackedObjects)
    {
        if (Obj && Obj->FieldsData)
        {
            uint8* FieldsStart = Obj->FieldsData;
            /* 修复 P0-3：使用对象实际大小计算字段区域范围，替代硬编码 1024 字节
             * 通过 GCDescMap 查找类型定义获取实际大小，避免大对象写屏障失效 */
            int32 FieldRegionSize = 0;
            for (auto& Pair : GCDescMap)
            {
                if (Pair.Key && Pair.Key->TypeId == Obj->TypeId)
                {
                    FieldRegionSize = Pair.Key->Size;
                    break;
                }
            }
            /* 若未找到类型定义，回退到最小 1024 字节保证兼容性 */
            if (FieldRegionSize <= 0)
            {
                FieldRegionSize = 1024;
            }
            uint8* FieldsEnd = FieldsStart + FieldRegionSize;
            uint8* TargetAddr = reinterpret_cast<uint8*>(Target);
            if (TargetAddr >= FieldsStart && TargetAddr < FieldsEnd)
            {
                OwnerObj = Obj;
                break;
            }
        }
    }

    if (OwnerObj)
    {
        /* 修复 P1-5：直接操作 DirtyObjects，避免调用 MarkDirty 导致 GCLock 递归加锁 */
        DirtyObjects.Add(OwnerObj);
    }
}

void FIrGCIntegration::MarkDirty(UIrObject* Object)
{
    FIrScopeLock Lock(GCLock);
    if (!Object)
    {
        return;
    }
    DirtyObjects.Add(Object);
}

bool FIrGCIntegration::IsDirty(UIrObject* Object) const
{
    /* 修复 P1-2：const 方法访问共享数据需加锁，避免数据竞争 */
    FIrScopeLock Lock(GCLock);
    return DirtyObjects.Contains(Object);
}

void FIrGCIntegration::ClearDirty()
{
    FIrScopeLock Lock(GCLock);
    DirtyObjects.Empty();
}

FIrGCIntegration& FIrGCIntegration::Get()
{
    check(Singleton != nullptr);
    return *Singleton;
}

void FIrGCIntegration::ForEachTrackedObject(TFunctionRef<bool(UIrObject*)> Callback) const
{
    FIrScopeLock Lock(GCLock);
    for (UIrObject* Object : TrackedObjects)
    {
        if (!Callback(Object))
        {
            break;
        }
    }
}

void* FIrGCIntegration::GenerateGCDesc(FIrTypeDef* Type)
{
    if (!Type)
    {
        return nullptr;
    }

    /* 检查是否已生成 */
    void** Found = GCDescMap.Find(Type);
    if (Found && *Found)
    {
        return *Found;
    }

    /* 收集引用字段的偏移列表 */
    TArray<FIrFieldDef*> RefFields;
    Type->GetGCReferenceFields(RefFields);

    if (RefFields.Num() == 0)
    {
        /* 无引用字段，描述符为空 */
        GCDescMap.Add(Type, nullptr);
        return nullptr;
    }

    /* GC 描述符格式：
     * [引用字段数量:int32] [偏移1:int32] [偏移2:int32] ...
     * 参考 libil2cpp Il2CppClass.gc_desc 的位图方式 */
    int32_t DescSize = sizeof(int32_t) + RefFields.Num() * sizeof(int32_t);
    void* Desc = FMemory::Malloc(DescSize, sizeof(void*));
    if (!Desc)
    {
        return nullptr;
    }

    int32_t* DescPtr = static_cast<int32_t*>(Desc);
    DescPtr[0] = RefFields.Num();

    for (int32_t i = 0; i < RefFields.Num(); ++i)
    {
        /* 偏移相对于 UIrObject 头部之后 */
        DescPtr[i + 1] = sizeof(UIrObject) + RefFields[i]->Offset;
    }

    /* 缓存描述符 */
    GCDescMap.Add(Type, Desc);

    /* 在类型定义上记录 GC 描述符 */
    Type->GCDesc = Desc;

    return Desc;
}

void FIrGCIntegration::AddReferencedObjects(FReferenceCollector& Collector)
{
    FIrScopeLock Lock(GCLock);
    /* 遍历所有追踪的热更新对象，收集引用字段 */
    for (UIrObject* Object : TrackedObjects)
    {
        if (!Object || !Object->VTable)
        {
            continue;
        }

        /* 查找类型定义以获取 GC 描述符 */
        FIrTypeDef* Type = nullptr;
        for (auto& Pair : GCDescMap)
        {
            if (Pair.Key && Pair.Key->TypeId == Object->TypeId)
            {
                Type = Pair.Key;
                break;
            }
        }

        if (!Type)
        {
            continue;
        }

        /* 收集引用字段 */
        TArray<FIrFieldDef*> RefFields;
        Type->GetGCReferenceFields(RefFields);

        for (FIrFieldDef* Field : RefFields)
        {
            if (!Field)
            {
                continue;
            }

            /* 计算字段在对象中的地址 */
            int32_t FieldAddr = sizeof(UIrObject) + Field->Offset;
            void** FieldPtr = reinterpret_cast<void**>(reinterpret_cast<uint8*>(Object) + FieldAddr);

            /* 通知 GC 引用关系 */
            UObject* RefObj = *reinterpret_cast<UObject**>(FieldPtr);
            Collector.AddReferencedObject(RefObj);
            *FieldPtr = RefObj;
        }

        /* 同时收集关联的 UeObject */
        if (Object->UeObject)
        {
            Collector.AddReferencedObject(Object->UeObject);
        }
    }

    /* 对脏对象做额外引用扫描：确保写屏障修改的引用被 GC 正确追踪 */
    for (UIrObject* Object : DirtyObjects)
    {
        if (!Object || !TrackedObjects.Contains(Object))
        {
            continue;
        }

        /* 查找类型定义 */
        FIrTypeDef* Type = nullptr;
        for (auto& Pair : GCDescMap)
        {
            if (Pair.Key && Pair.Key->TypeId == Object->TypeId)
            {
                Type = Pair.Key;
                break;
            }
        }

        if (!Type)
        {
            continue;
        }

        /* 重新扫描脏对象的所有引用字段 */
        TArray<FIrFieldDef*> RefFields;
        Type->GetGCReferenceFields(RefFields);

        for (FIrFieldDef* Field : RefFields)
        {
            if (!Field)
            {
                continue;
            }

            int32_t FieldAddr = sizeof(UIrObject) + Field->Offset;
            void** FieldPtr = reinterpret_cast<void**>(reinterpret_cast<uint8*>(Object) + FieldAddr);

            UObject* RefObj = *reinterpret_cast<UObject**>(FieldPtr);
            Collector.AddReferencedObject(RefObj);
            *FieldPtr = RefObj;
        }
    }

    /* GC 扫描完成后清除脏标记 */
    ClearDirty();

    /* Phase 6：GC 扫描完成后清除卡表脏卡标记
     * 卡表脏卡与 DirtyObjects 配合使用，两者需同步清理 */
    if (CardTablePtr)
    {
        CardTablePtr->ClearAllDirtyCards();
    }
}

FString FIrGCIntegration::GetReferencerName() const
{
    return TEXT("Ir2CppRuntime_GC");
}

FIrCardTable* FIrGCIntegration::GetCardTable() const
{
    return CardTablePtr;
}

void FIrGCIntegration::SetCardTable(FIrCardTable* InCardTable)
{
    FIrScopeLock Lock(GCLock);
    CardTablePtr = InCardTable;
}

void FIrGCIntegration::CardTableWriteBarrier(void** Target)
{
    if (!Target || !CardTablePtr)
    {
        return;
    }

    /* 卡表精确写屏障：标记目标地址所在的卡为脏
     * 相比 DirtyObjects 对象级标记，卡表是卡级（512 字节）细粒度标记
     * 适用于大对象（如数组）的引用写入场景 */
    CardTablePtr->MarkCardDirty(Target);
}

int32 FIrGCIntegration::GetDirtyCardCount() const
{
    if (!CardTablePtr)
    {
        return 0;
    }
    return CardTablePtr->GetDirtyCardCount();
}

int32 FIrGCIntegration::ClearDirtyCards()
{
    if (!CardTablePtr)
    {
        return 0;
    }
    return CardTablePtr->ClearAllDirtyCards();
}

FString FIrGCIntegration::GetCardTableStatsReport() const
{
    if (!CardTablePtr)
    {
        return TEXT("CardTable not initialized");
    }
    return CardTablePtr->GetStatsReport();
}

void FIrGCIntegration::SetPlatformAdapter(FIrPlatformAdapter* InPlatformAdapter)
{
    /* Phase 7 第二轮审查 P1 修复：先从旧 PlatformAdapter 注销回调，避免悬空回调
     *  原实现只置空 PlatformAdapterPtr，旧适配器的 PressureCallbacks 中仍保留 lambda
     *  lambda 捕获了 this 指针，若旧适配器仍触发回调，会访问已解绑的 GCIntegration
     *  修复方案：若存在旧 PlatformAdapter，先调用 ClearMemoryPressureCallbacks 注销回调 */
    FIrPlatformAdapter* OldAdapter = nullptr;
    {
        FIrScopeLock Lock(GCLock);
        OldAdapter = PlatformAdapterPtr;
        PlatformAdapterPtr = InPlatformAdapter;
        bMemoryPressureCallbackRegistered = false;
    }

    /* 在锁外从旧适配器注销回调（ClearMemoryPressureCallbacks 内部会获取 AdapterLock，
     *  避免与 GCLock 形成锁顺序问题） */
    if (OldAdapter && OldAdapter != InPlatformAdapter)
    {
        OldAdapter->ClearMemoryPressureCallbacks();
    }

    /* 注册内存压力回调：iOS 内存警告时触发 GC */
    if (InPlatformAdapter)
    {
        FIrScopeLock Lock(GCLock);
        /* 使用 this 指针捕获，回调时调用 HandleMemoryPressure
         *  注意：回调在 PlatformAdapter 锁外触发，避免死锁
         *  Shutdown 时必须先置空 PlatformAdapterPtr，避免悬空回调 */
        InPlatformAdapter->RegisterMemoryPressureCallback(
            [this](EIrMemoryPressureLevel Level)
            {
                /* 安全检查：确保 GC 集成仍然有效
                 *  注意：此处存在 TOCTOU 竞态，但 ClearMemoryPressureCallbacks
                 *  已在 SetPlatformAdapter(nullptr) 时注销回调，实际风险较低 */
                if (Singleton)
                {
                    HandleMemoryPressure(static_cast<uint8>(Level));
                }
            });
        bMemoryPressureCallbackRegistered = true;
    }
}

void FIrGCIntegration::HandleMemoryPressure(uint8 PressureLevel)
{
    /* Phase 7：iOS 内存压力适配
     *  根据内存压力级别选择 GC 策略：
     *  - None：不触发 GC
     *  - Low：增量 GC（只扫描脏对象和脏卡）
     *  - High：全量 GC（扫描所有追踪对象）
     *  - Critical：紧急 GC（全量 GC 并释放缓存）
     *  频率控制：非 Critical 级别限制 GC 触发频率，避免频繁 GC 影响性能
     *  线程安全：频率控制检查在 GCLock 保护下执行，避免 LastGCTimestamp 竞态 */

    EIrMemoryPressureLevel Level = static_cast<EIrMemoryPressureLevel>(PressureLevel);

    /* Critical 级别不受频率控制，必须立即处理 */
    if (Level != EIrMemoryPressureLevel::Critical && Level != EIrMemoryPressureLevel::None)
    {
        /* 频率控制：在 GCLock 保护下检查和更新时间戳，避免竞态 */
        bool bShouldTrigger = false;
        {
            FIrScopeLock Lock(GCLock);
            double CurrentTime = FPlatformTime::Seconds();
            if (CurrentTime - LastGCTimestamp >= MIN_GC_INTERVAL_SECONDS)
            {
                LastGCTimestamp = CurrentTime;
                bShouldTrigger = true;
            }
        }
        if (!bShouldTrigger)
        {
            /* 距上次 GC 不足最小间隔，跳过本次 GC 触发 */
            return;
        }
    }

    /* 根据级别触发 GC（TriggerGC 内部会获取 GCLock） */
    switch (Level)
    {
    case EIrMemoryPressureLevel::None:
        /* 无内存压力，不触发 GC */
        break;
    case EIrMemoryPressureLevel::Low:
        /* 低内存压力，触发增量 GC */
        TriggerGC(EIrGCTriggerLevel::Incremental);
        break;
    case EIrMemoryPressureLevel::High:
        /* 高内存压力，触发全量 GC */
        TriggerGC(EIrGCTriggerLevel::Full);
        break;
    case EIrMemoryPressureLevel::Critical:
        /* 临界内存压力，触发紧急 GC（不受频率控制） */
        {
            FIrScopeLock Lock(GCLock);
            LastGCTimestamp = FPlatformTime::Seconds();
        }
        TriggerGC(EIrGCTriggerLevel::Emergency);
        break;
    default:
        break;
    }
}

int32 FIrGCIntegration::TriggerGC(EIrGCTriggerLevel TriggerLevel)
{
    /* Phase 7：主动触发 GC
     *  增量 GC：只清除脏标记，让 UE GC 在下次扫描时处理脏对象
     *  全量 GC：清除脏标记并请求 UE GC 立即扫描
     *  紧急 GC：全量 GC 并清除缓存，应对内存危机
     *  注意：UIrObject 通过 FMemory::Malloc 分配，不是通过 NewObject 创建，
     *  不能调用 UObject::IsValid()，对象有效性由 UE GC 通过 AddReferencedObjects 管理
     *
     * Phase 7 第二轮审查修复：
     *  P0：原实现调用 ClearDirty() 导致 GCLock 递归加锁（FCriticalSection 不可重入）
     *      修复：直接操作 DirtyObjects.Empty()，与 WriteBarrier 的 P1-5 修复保持一致
     *  P1：原实现 Emergency 级别直接 GCDescMap.Empty() 导致内存泄漏
     *      修复：先释放所有 GC 描述符内存再 Empty()
     *  P1：原实现 Full/Emergency 级别未真正触发 UE GC，iOS 内存警告时内存不会被回收
     *      修复：在锁外调用 CollectGarbage 触发 UE GC，避免在持有 GCLock 时触发 GC 导致死锁 */

    int32 CollectedCount = 0;
    bool bNeedFullGC = false;
    bool bNeedEmergencyGC = false;

    {
        FIrScopeLock Lock(GCLock);

        switch (TriggerLevel)
        {
        case EIrGCTriggerLevel::Incremental:
            {
                /* 增量 GC：清除脏标记，让 UE GC 在下次扫描时处理
                 *  脏对象数量作为回收预估量 */
                CollectedCount = DirtyObjects.Num();
                /* P0 修复：直接操作 DirtyObjects，避免调用 ClearDirty 导致 GCLock 递归加锁 */
                DirtyObjects.Empty();

                /* 清除脏卡标记（ClearDirtyCards 不获取 GCLock，调用安全） */
                if (CardTablePtr)
                {
                    ClearDirtyCards();
                }
                break;
            }
        case EIrGCTriggerLevel::Full:
            {
                /* 全量 GC：清除脏标记并统计追踪对象数量
                 *  UE GC 会在下次 AddReferencedObjects 回调时扫描所有追踪对象 */
                CollectedCount = DirtyObjects.Num();
                /* P0 修复：直接操作 DirtyObjects，避免调用 ClearDirty 导致 GCLock 递归加锁 */
                DirtyObjects.Empty();
                if (CardTablePtr)
                {
                    ClearDirtyCards();
                }

                /* 请求 UE GC 尽快执行一次回收
                 *  UE 的 CollectGarbage 是全量 GC，会扫描所有 FGCObject
                 *  P1 修复：原实现 if-else 都是空的，未真正触发 UE GC
                 *  修复方案：标记需要在锁外触发 UE GC，避免在持有 GCLock 时调用 CollectGarbage 导致死锁 */
                if (!IsGarbageCollecting())
                {
                    bNeedFullGC = true;
                }
                break;
            }
        case EIrGCTriggerLevel::Emergency:
            {
                /* 紧急 GC：全量 GC 并释放缓存
                 *  在全量 GC 基础上，额外清除 GC 描述符缓存
                 *  释放所有非必要内存，应对内存危机 */
                CollectedCount = DirtyObjects.Num();
                /* P0 修复：直接操作 DirtyObjects，避免调用 ClearDirty 导致 GCLock 递归加锁 */
                DirtyObjects.Empty();
                if (CardTablePtr)
                {
                    ClearDirtyCards();
                }
                /* P1 修复：原实现直接 GCDescMap.Empty() 导致内存泄漏
                 *  GC 描述符通过 FMemory::Malloc 分配，必须先释放内存再 Empty()
                 *  下次需要时会重新生成 */
                for (auto& Pair : GCDescMap)
                {
                    if (Pair.Value)
                    {
                        FMemory::Free(Pair.Value);
                        Pair.Value = nullptr;
                    }
                }
                GCDescMap.Empty();

                /* P1 修复：紧急 GC 必须真正触发 UE GC，回收内存 */
                if (!IsGarbageCollecting())
                {
                    bNeedEmergencyGC = true;
                }
                break;
            }
        default:
            break;
        }
    }

    /* P1 修复：在 GCLock 作用域外触发 UE GC，避免在持有 GCLock 时触发 GC 导致死锁
     *  CollectGarbage 会同步执行 UE GC，扫描所有 FGCObject 的 AddReferencedObjects
     *  由于 AddReferencedObjects 会获取 GCLock，必须在锁外调用 */
    if (bNeedEmergencyGC || bNeedFullGC)
    {
        /* UE 的 CollectGarbage 是全量 GC，会扫描所有 FGCObject
         *  第二个参数 true 表示强制全量 GC（不使用增量 GC）
         *  GARBAGE_COLLECTION_KEEPFLAGS 是默认的保留标志 */
        CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
    }

    return CollectedCount;
}

int32 FIrGCIntegration::GetTrackedObjectCount() const
{
    FIrScopeLock Lock(GCLock);
    return TrackedObjects.Num();
}
