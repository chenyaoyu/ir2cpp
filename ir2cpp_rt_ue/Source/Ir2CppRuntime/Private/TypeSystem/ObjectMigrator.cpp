#include "TypeSystem/ObjectMigrator.h"
#include "TypeSystem/TypeLayoutManager.h"
#include "Profiler/UEProfilerBridge.h"
#include "GC/GCIntegration.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrObjectMigrator::FIrObjectMigrator()
    : LayoutManager(nullptr)
    , UEProfilerBridgePtr(nullptr)
    , bInitialized(false)
{
}

FIrObjectMigrator::~FIrObjectMigrator()
{
    Shutdown();
}

bool FIrObjectMigrator::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    ObjectSnapshots.Empty();
    bInitialized = true;
    return true;
}

void FIrObjectMigrator::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    /* 清理所有快照数据 */
    ObjectSnapshots.Empty();

    LayoutManager = nullptr;
    UEProfilerBridgePtr = nullptr;
    bInitialized = false;
}

void FIrObjectMigrator::SetTypeLayoutManager(FIrTypeLayoutManager* InLayoutManager)
{
    LayoutManager = InLayoutManager;
}

void FIrObjectMigrator::SetUEProfilerBridge(FIrUEProfilerBridge* InBridge)
{
    UEProfilerBridgePtr = InBridge;
}

FString FIrObjectMigrator::GetLastError() const
{
    return LastError;
}

FIrMigrationPlan FIrObjectMigrator::CreateMigrationPlan(const FIrTypeDef* OldType, const FIrTypeDef* NewType)
{
    FIrMigrationPlan Plan;

    if (!OldType || !NewType)
    {
        LastError = TEXT("创建迁移计划: 类型定义不能为空");
        return Plan;
    }

    Plan.TypeName = NewType->Name;
    Plan.OldType = const_cast<FIrTypeDef*>(OldType);
    Plan.NewType = const_cast<FIrTypeDef*>(NewType);
    Plan.OldSize = OldType->Size;
    Plan.NewSize = NewType->Size;
    Plan.OldAlignment = OldType->Alignment;
    Plan.NewAlignment = NewType->Alignment;

    /* 构建旧字段名到字段定义的映射 */
    TMap<FString, const FIrFieldDef*> OldFieldMap;
    for (const FIrFieldDef* Field : OldType->Fields)
    {
        if (Field && !Field->bIsStatic)
        {
            OldFieldMap.Add(Field->Name, Field);
        }
    }

    /* 构建新字段名到字段定义的映射 */
    TMap<FString, const FIrFieldDef*> NewFieldMap;
    for (const FIrFieldDef* Field : NewType->Fields)
    {
        if (Field && !Field->bIsStatic)
        {
            NewFieldMap.Add(Field->Name, Field);
        }
    }

    /* 遍历新字段，与旧字段按名称匹配 */
    for (const FIrFieldDef* NewField : NewType->Fields)
    {
        if (!NewField || NewField->bIsStatic)
        {
            continue;
        }

        const FIrFieldDef** OldFieldPtr = OldFieldMap.Find(NewField->Name);
        if (OldFieldPtr && *OldFieldPtr)
        {
            /* 同名字段：创建偏移映射 */
            const FIrFieldDef* OldField = *OldFieldPtr;

            /* 计算字段大小：通过新旧偏移差值和类型信息推断 */
            int32_t FieldSize = 0;
            if (OldField->Offset >= 0 && NewField->Offset >= 0)
            {
                /* 根据字段类型索引估算大小 */
                FieldSize = CalculateFieldSize(NewField->FieldTypeIndex, nullptr);
                if (FieldSize <= 0)
                {
                    /* 无法确定大小时，使用指针大小作为最小估计 */
                    FieldSize = sizeof(void*);
                }
            }

            FIrFieldOffsetMapping Mapping;
            Mapping.FieldName = NewField->Name;
            Mapping.OldOffset = OldField->Offset;
            Mapping.NewOffset = NewField->Offset;
            Mapping.FieldSize = FieldSize;
            Mapping.FieldTypeIndex = NewField->FieldTypeIndex;
            Mapping.bIsReference = NewField->bIsReference;
            Plan.FieldMappings.Add(Mapping);
        }
        else
        {
            /* 新增字段 */
            int32_t FieldSize = CalculateFieldSize(NewField->FieldTypeIndex, nullptr);
            if (FieldSize <= 0)
            {
                FieldSize = sizeof(void*);
            }

            FIrAddedFieldInfo AddedField;
            AddedField.FieldName = NewField->Name;
            AddedField.NewOffset = NewField->Offset;
            AddedField.FieldSize = FieldSize;
            AddedField.FieldTypeIndex = NewField->FieldTypeIndex;
            AddedField.bIsReference = NewField->bIsReference;
            AddedField.bIsValueType = IsFieldValueType(NewField->FieldTypeIndex, nullptr);
            Plan.AddedFields.Add(AddedField);
        }
    }

    /* 遍历旧字段，找出在新类型中被删除的字段 */
    for (const FIrFieldDef* OldField : OldType->Fields)
    {
        if (!OldField || OldField->bIsStatic)
        {
            continue;
        }

        if (!NewFieldMap.Contains(OldField->Name))
        {
            int32_t FieldSize = CalculateFieldSize(OldField->FieldTypeIndex, nullptr);
            if (FieldSize <= 0)
            {
                FieldSize = sizeof(void*);
            }

            FIrDeletedFieldInfo DeletedField;
            DeletedField.FieldName = OldField->Name;
            DeletedField.OldOffset = OldField->Offset;
            DeletedField.FieldSize = FieldSize;
            Plan.DeletedFields.Add(DeletedField);
        }
    }

    /* 判断是否需要迁移：大小变化、偏移变化、字段增删均需要迁移 */
    Plan.bNeedsMigration = (Plan.OldSize != Plan.NewSize)
        || (Plan.AddedFields.Num() > 0)
        || (Plan.DeletedFields.Num() > 0)
        || Plan.FieldMappings.ContainsByPredicate([](const FIrFieldOffsetMapping& M)
            {
                return M.OldOffset != M.NewOffset;
            });

    return Plan;
}

bool FIrObjectMigrator::MigrateObject(UIrObject* Object, const FIrMigrationPlan& Plan)
{
    if (!Object)
    {
        LastError = TEXT("迁移对象: 对象指针为空");
        return false;
    }

    if (!Plan.bNeedsMigration)
    {
        /* 无需迁移 */
        return true;
    }

    if (!Plan.NewType)
    {
        LastError = TEXT("迁移对象: 新类型定义为空");
        return false;
    }

    FIrScopeLock Lock(MigratorLock);

    bool bResult = MigrateObjectInternal(Object, Plan);

    /* 通过 UE Profiler 桥接器记录单个对象迁移事件 */
    if (bResult && UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordTypeMigrationEvent(Plan.TypeName, 1);
    }

    return bResult;
}

bool FIrObjectMigrator::MigrateObjectInternal(UIrObject* Object, const FIrMigrationPlan& Plan)
{    /* 保存迁移前快照（用于回滚） */
    if (!SaveObjectSnapshot(Object, Plan))
    {
        LastError = TEXT("迁移对象: 保存对象快照失败");
        return false;
    }

    /* 分配新的实例内存 */
    uint32_t NewSize = Plan.NewSize;
    uint8* NewFieldsData = static_cast<uint8*>(FMemory::Malloc(NewSize, Plan.NewAlignment));
    if (!NewFieldsData)
    {
        LastError = TEXT("迁移对象: 分配新实例内存失败");
        return false;
    }

    /* 初始化新内存为零 */
    FMemory::Memzero(NewFieldsData, NewSize);

    /* 获取旧实例数据 */
    uint8* OldFieldsData = Object->FieldsData;
    uint32_t OldSize = Plan.OldSize;

    /* 按迁移计划复制同名字段数据 */
    for (const FIrFieldOffsetMapping& Mapping : Plan.FieldMappings)
    {
        if (Mapping.OldOffset < 0 || Mapping.NewOffset < 0)
        {
            continue;
        }

        /* 检查偏移范围有效性 */
        if (Mapping.OldOffset + Mapping.FieldSize > static_cast<int32_t>(OldSize))
        {
            continue;
        }

        if (Mapping.NewOffset + Mapping.FieldSize > static_cast<int32_t>(NewSize))
        {
            continue;
        }

        /* 复制字段数据从旧偏移到新偏移 */
        FMemory::Memcpy(
            NewFieldsData + Mapping.NewOffset,
            OldFieldsData + Mapping.OldOffset,
            Mapping.FieldSize);
    }

    /* 初始化新增字段为默认值 */
    for (const FIrAddedFieldInfo& AddedField : Plan.AddedFields)
    {
        InitializeFieldDefault(NewFieldsData, AddedField.NewOffset, AddedField);
    }

    /* 释放旧的实例内存 */
    if (OldFieldsData)
    {
        FMemory::Free(OldFieldsData);
    }

    /* 更新对象的字段数据指针 */
    Object->FieldsData = NewFieldsData;

    /* 更新对象的TypeId和VTable指针 */
    Object->TypeId = Plan.NewType->TypeId;
    Object->VTable = &(Plan.NewType->VTable);

    /* 通知GC更新引用关系 */
    FIrGCIntegration& GC = FIrGCIntegration::Get();
    GC.MarkDirty(Object);

    return true;
}

int32_t FIrObjectMigrator::MigrateAllInstances(const FString& TypeName, const FIrMigrationPlan& Plan)
{
    if (!Plan.bNeedsMigration)
    {
        return 0;
    }

    FIrScopeLock Lock(MigratorLock);

    /* 通过GC追踪系统获取该类型的所有实例 */
    FIrGCIntegration& GC = FIrGCIntegration::Get();

    /* 获取目标类型的TypeId */
    int32_t TargetTypeId = -1;
    if (Plan.OldType)
    {
        TargetTypeId = Plan.OldType->TypeId;
    }

    if (TargetTypeId < 0)
    {
        LastError = TEXT("批量迁移: 无效的目标类型ID");
        return -1;
    }

    /* 通过GC系统遍历追踪对象集合，收集匹配类型的对象 */
    TArray<UIrObject*> ObjectsToMigrate;
    GC.ForEachTrackedObject([&](UIrObject* Object) -> bool
    {
        if (Object && Object->TypeId == TargetTypeId)
        {
            ObjectsToMigrate.Add(Object);
        }
        return true; /* 继续遍历 */
    });

    /* 逐个执行迁移（调用不加锁的内部方法，因为外层已持有锁） */
    int32_t MigratedCount = 0;
    for (UIrObject* Object : ObjectsToMigrate)
    {
        if (MigrateObjectInternal(Object, Plan))
        {
            ++MigratedCount;
        }
    }

    /* 通过 UE Profiler 桥接器记录类型迁移事件 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordTypeMigrationEvent(TypeName, MigratedCount);
    }

    return MigratedCount;
}

bool FIrObjectMigrator::RollbackMigration(const FIrMigrationPlan& Plan)
{
    FIrScopeLock Lock(MigratorLock);

    if (ObjectSnapshots.Num() == 0)
    {
        LastError = TEXT("回滚迁移: 没有可回滚的对象快照");
        return false;
    }

    /* 遍历所有快照，逐个恢复 */
    bool bAllSuccess = true;
    TArray<UIrObject*> ObjectsToRestore;
    ObjectSnapshots.GetKeys(ObjectsToRestore);

    for (UIrObject* Object : ObjectsToRestore)
    {
        FIrObjectSnapshot* Snapshot = ObjectSnapshots.Find(Object);
        if (!Snapshot)
        {
            bAllSuccess = false;
            continue;
        }

        if (!RestoreObjectSnapshot(*Snapshot))
        {
            bAllSuccess = false;
        }
    }

    /* 清理快照 */
    ObjectSnapshots.Empty();

    return bAllSuccess;
}

void FIrObjectMigrator::InitializeFieldDefault(uint8* Data, int32_t Offset, const FIrAddedFieldInfo& FieldInfo)
{
    if (!Data || Offset < 0)
    {
        return;
    }

    uint8* FieldPtr = Data + Offset;

    if (FieldInfo.bIsReference)
    {
        /* 指针/引用类型：初始化为nullptr */
        FMemory::Memzero(FieldPtr, sizeof(void*));
    }
    else if (FieldInfo.bIsValueType)
    {
        /* 值类型：递归初始化为零 */
        FMemory::Memzero(FieldPtr, FieldInfo.FieldSize);
    }
    else
    {
        /* 数值类型和布尔类型：初始化为零（false = 0） */
        FMemory::Memzero(FieldPtr, FieldInfo.FieldSize);
    }
}

bool FIrObjectMigrator::SaveObjectSnapshot(UIrObject* Object, const FIrMigrationPlan& Plan)
{
    if (!Object)
    {
        return false;
    }

    /* 检查是否已有快照（避免重复保存） */
    if (ObjectSnapshots.Contains(Object))
    {
        return true;
    }

    FIrObjectSnapshot Snapshot;
    Snapshot.Object = Object;
    Snapshot.OldTypeId = Object->TypeId;
    Snapshot.OldVTable = Object->VTable;
    Snapshot.OldFieldsDataPtr = Object->FieldsData;
    Snapshot.OldSize = Plan.OldSize;

    /* 复制旧的实例数据 */
    if (Object->FieldsData && Plan.OldSize > 0)
    {
        Snapshot.OldFieldsData.SetNumUninitialized(Plan.OldSize);
        FMemory::Memcpy(Snapshot.OldFieldsData.GetData(), Object->FieldsData, Plan.OldSize);
    }

    ObjectSnapshots.Add(Object, MoveTemp(Snapshot));
    return true;
}

bool FIrObjectMigrator::RestoreObjectSnapshot(const FIrObjectSnapshot& Snapshot)
{
    UIrObject* Object = Snapshot.Object;
    if (!Object)
    {
        return false;
    }

    /* 释放当前（迁移后）的实例内存 */
    if (Object->FieldsData)
    {
        FMemory::Free(Object->FieldsData);
    }

    /* 分配与旧布局相同大小的内存 */
    uint8* RestoredFieldsData = nullptr;
    if (Snapshot.OldSize > 0)
    {
        RestoredFieldsData = static_cast<uint8*>(FMemory::Malloc(Snapshot.OldSize));
        if (!RestoredFieldsData)
        {
            return false;
        }

        /* 恢复旧的实例数据 */
        if (Snapshot.OldFieldsData.Num() > 0)
        {
            FMemory::Memcpy(RestoredFieldsData, Snapshot.OldFieldsData.GetData(), Snapshot.OldSize);
        }
        else
        {
            FMemory::Memzero(RestoredFieldsData, Snapshot.OldSize);
        }
    }

    /* 恢复对象状态 */
    Object->FieldsData = RestoredFieldsData;
    Object->TypeId = Snapshot.OldTypeId;
    Object->VTable = Snapshot.OldVTable;

    /* 通知GC更新引用关系 */
    FIrGCIntegration& GC = FIrGCIntegration::Get();
    GC.MarkDirty(Object);

    return true;
}

int32_t FIrObjectMigrator::CalculateFieldSize(int32_t FieldTypeIndex, FIrMetadataContext* Context)
{
    /* 根据EIrTypeKind计算字段大小 */
    /* FieldTypeIndex在运行时对应FIrTypeInfo中的类型信息
     * 这里提供基于常见类型的大小映射 */

    /* 基本类型大小映射（参考EIrTypeKind枚举） */
    switch (static_cast<EIrTypeKind>(FieldTypeIndex))
    {
    case EIrTypeKind::Void:
        return 0;
    case EIrTypeKind::I4:
        return 4;   /* 32位整数 */
    case EIrTypeKind::I8:
        return 8;   /* 64位整数 */
    case EIrTypeKind::R4:
        return 4;   /* 32位浮点 */
    case EIrTypeKind::R8:
        return 8;   /* 64位浮点 */
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::FnPtr:
        return sizeof(void*);   /* 指针大小 */
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
        return sizeof(void*);   /* 引用类型为指针大小 */
    case EIrTypeKind::ValueType:
    case EIrTypeKind::ByRef:
        /* 值类型和按引用传递需要查询类型定义获取实际大小 */
        if (Context)
        {
            if (FieldTypeIndex >= 0 && FieldTypeIndex < Context->TypeDefs.Num())
            {
                FIrTypeDef* TypeDef = Context->TypeDefs[FieldTypeIndex];
                if (TypeDef)
                {
                    return static_cast<int32_t>(TypeDef->Size);
                }
            }
        }
        /* 无法确定大小时返回指针大小作为默认值 */
        return sizeof(void*);
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return sizeof(void*);   /* 泛型参数默认指针大小 */
    default:
        return sizeof(void*);   /* 未知类型默认指针大小 */
    }
}

bool FIrObjectMigrator::IsFieldReferenceType(int32_t FieldTypeIndex, FIrMetadataContext* Context)
{
    switch (static_cast<EIrTypeKind>(FieldTypeIndex))
    {
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::FnPtr:
        return true;
    default:
        return false;
    }
}

bool FIrObjectMigrator::IsFieldValueType(int32_t FieldTypeIndex, FIrMetadataContext* Context)
{
    switch (static_cast<EIrTypeKind>(FieldTypeIndex))
    {
    case EIrTypeKind::ValueType:
        return true;
    case EIrTypeKind::GenericInst:
        /* 泛型实例化可能是值类型，需要查询 */
        if (Context)
        {
            if (FieldTypeIndex >= 0 && FieldTypeIndex < Context->TypeDefs.Num())
            {
                FIrTypeDef* TypeDef = Context->TypeDefs[FieldTypeIndex];
                if (TypeDef)
                {
                    return TypeDef->bIsValueType;
                }
            }
        }
        return false;
    default:
        return false;
    }
}
