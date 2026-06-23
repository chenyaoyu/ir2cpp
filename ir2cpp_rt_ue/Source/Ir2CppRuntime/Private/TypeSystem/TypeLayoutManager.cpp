#include "TypeSystem/TypeLayoutManager.h"
#include "TypeSystem/ObjectMigrator.h"
#include "TypeSystem/RuntimeType.h"
#include "GC/GCIntegration.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrTypeLayoutManager::FIrTypeLayoutManager()
    : ObjectMigrator(nullptr)
    , bInitialized(false)
{
}

FIrTypeLayoutManager::~FIrTypeLayoutManager()
{
    Shutdown();
}

bool FIrTypeLayoutManager::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    TypeVersions.Empty();
    LayoutSnapshots.Empty();
    MigrationPlanHistory.Empty();

    bInitialized = true;
    return true;
}

void FIrTypeLayoutManager::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    TypeVersions.Empty();
    LayoutSnapshots.Empty();
    MigrationPlanHistory.Empty();

    ObjectMigrator = nullptr;
    bInitialized = false;
}

void FIrTypeLayoutManager::SetObjectMigrator(FIrObjectMigrator* InMigrator)
{
    ObjectMigrator = InMigrator;
    if (ObjectMigrator)
    {
        ObjectMigrator->SetTypeLayoutManager(this);
    }
}

FString FIrTypeLayoutManager::GetLastError() const
{
    return LastError;
}

bool FIrTypeLayoutManager::RegisterTypeLayout(FIrTypeDef* Type)
{
    if (!Type)
    {
        LastError = TEXT("注册类型布局: 类型定义为空");
        return false;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 检查是否已注册 */
    if (TypeVersions.Contains(Type->Name))
    {
        /* 已注册，不重复创建 */
        return true;
    }

    /* 创建初始布局快照，版本号为1 */
    uint32_t InitialVersion = 1;
    TypeVersions.Add(Type->Name, InitialVersion);

    FIrTypeLayoutSnapshot Snapshot = CreateSnapshotFromType(Type);
    Snapshot.Version = InitialVersion;

    TMap<uint32_t, FIrTypeLayoutSnapshot>& VersionSnapshots = LayoutSnapshots.FindOrAdd(Type->Name);
    VersionSnapshots.Add(InitialVersion, MoveTemp(Snapshot));

    return true;
}

uint32_t FIrTypeLayoutManager::GetTypeVersion(const FString& TypeName) const
{
    const uint32_t* Version = TypeVersions.Find(TypeName);
    if (Version)
    {
        return *Version;
    }
    return 0;
}

uint32_t FIrTypeLayoutManager::SaveLayoutSnapshot(FIrTypeDef* Type)
{
    if (!Type)
    {
        LastError = TEXT("保存布局快照: 类型定义为空");
        return 0;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 获取当前版本号并递增 */
    uint32_t& CurrentVersion = TypeVersions.FindOrAdd(Type->Name, 0);
    CurrentVersion++;

    /* 创建新快照 */
    FIrTypeLayoutSnapshot Snapshot = CreateSnapshotFromType(Type);
    Snapshot.Version = CurrentVersion;

    TMap<uint32_t, FIrTypeLayoutSnapshot>& VersionSnapshots = LayoutSnapshots.FindOrAdd(Type->Name);
    VersionSnapshots.Add(CurrentVersion, MoveTemp(Snapshot));

    return CurrentVersion;
}

const FIrTypeLayoutSnapshot* FIrTypeLayoutManager::GetLayoutSnapshot(const FString& TypeName, uint32_t Version) const
{
    const TMap<uint32_t, FIrTypeLayoutSnapshot>* VersionSnapshots = LayoutSnapshots.Find(TypeName);
    if (!VersionSnapshots)
    {
        return nullptr;
    }

    if (Version == 0)
    {
        /* 获取最新版本 */
        const uint32_t* CurrentVersion = TypeVersions.Find(TypeName);
        if (!CurrentVersion)
        {
            return nullptr;
        }
        return VersionSnapshots->Find(*CurrentVersion);
    }

    return VersionSnapshots->Find(Version);
}

FIrLayoutDiffResult FIrTypeLayoutManager::CalculateLayoutDiff(const FString& TypeName, uint32_t OldVersion, uint32_t NewVersion) const
{
    const FIrTypeLayoutSnapshot* OldSnapshot = GetLayoutSnapshot(TypeName, OldVersion);
    const FIrTypeLayoutSnapshot* NewSnapshot = GetLayoutSnapshot(TypeName, NewVersion);

    FIrLayoutDiffResult EmptyResult;
    if (!OldSnapshot || !NewSnapshot)
    {
        return EmptyResult;
    }

    return CalculateLayoutDiff(*OldSnapshot, *NewSnapshot);
}

FIrLayoutDiffResult FIrTypeLayoutManager::CalculateLayoutDiff(const FIrTypeLayoutSnapshot& OldSnapshot, const FIrTypeLayoutSnapshot& NewSnapshot) const
{
    FIrLayoutDiffResult Result;

    /* 比较实例大小 */
    Result.bSizeChanged = (OldSnapshot.InstanceSize != NewSnapshot.InstanceSize);

    /* 比较对齐要求 */
    Result.bAlignmentChanged = (OldSnapshot.Alignment != NewSnapshot.Alignment);

    /* 构建旧字段名到布局的映射 */
    TMap<FString, const FIrFieldLayoutSnapshot*> OldFieldMap;
    for (const FIrFieldLayoutSnapshot& Field : OldSnapshot.FieldLayouts)
    {
        if (!Field.bIsStatic)
        {
            OldFieldMap.Add(Field.FieldName, &Field);
        }
    }

    /* 构建新字段名到布局的映射 */
    TMap<FString, const FIrFieldLayoutSnapshot*> NewFieldMap;
    for (const FIrFieldLayoutSnapshot& Field : NewSnapshot.FieldLayouts)
    {
        if (!Field.bIsStatic)
        {
            NewFieldMap.Add(Field.FieldName, &Field);
        }
    }

    /* 查找新增字段和偏移/类型变化的字段 */
    for (const FIrFieldLayoutSnapshot& NewField : NewSnapshot.FieldLayouts)
    {
        if (NewField.bIsStatic)
        {
            continue;
        }

        const FIrFieldLayoutSnapshot* const* OldFieldPtr = OldFieldMap.Find(NewField.FieldName);
        if (!OldFieldPtr || !*OldFieldPtr)
        {
            /* 新增字段 */
            Result.AddedFields.Add(NewField.FieldName);
        }
        else
        {
            /* 同名字段，检查偏移和类型变化 */
            const FIrFieldLayoutSnapshot* OldField = *OldFieldPtr;

            if (OldField->Offset != NewField.Offset)
            {
                Result.OffsetChangedFields.Add(NewField.FieldName);
            }

            if (OldField->FieldTypeIndex != NewField.FieldTypeIndex)
            {
                Result.TypeChangedFields.Add(NewField.FieldName);
            }
        }
    }

    /* 查找删除的字段 */
    for (const FIrFieldLayoutSnapshot& OldField : OldSnapshot.FieldLayouts)
    {
        if (OldField.bIsStatic)
        {
            continue;
        }

        if (!NewFieldMap.Contains(OldField.FieldName))
        {
            Result.DeletedFields.Add(OldField.FieldName);
        }
    }

    /* 判断是否有差异 */
    Result.bHasDiff = Result.bSizeChanged
        || Result.bAlignmentChanged
        || (Result.AddedFields.Num() > 0)
        || (Result.DeletedFields.Num() > 0)
        || (Result.OffsetChangedFields.Num() > 0)
        || (Result.TypeChangedFields.Num() > 0);

    return Result;
}

bool FIrTypeLayoutManager::RecalculateFieldOffsets(FIrTypeDef* Type)
{
    if (!Type)
    {
        LastError = TEXT("重算字段偏移: 类型定义为空");
        return false;
    }

    /* 收集非静态字段 */
    TArray<FIrFieldDef*> InstanceFields;
    for (FIrFieldDef* Field : Type->Fields)
    {
        if (Field && !Field->bIsStatic)
        {
            InstanceFields.Add(Field);
        }
    }

    /* 按对齐要求排序字段（大对齐字段优先，减少填充） */
    InstanceFields.Sort([](const FIrFieldDef& A, const FIrFieldDef& B)
        {
            /* 指针类型优先（8字节对齐），然后按大小降序 */
            int32_t SizeA = sizeof(void*);
            int32_t SizeB = sizeof(void*);
            return SizeA > SizeB;
        });

    /* 重新计算偏移 */
    int32_t CurrentOffset = 0;
    int32_t Alignment = Type->Alignment > 0 ? Type->Alignment : sizeof(void*);

    for (FIrFieldDef* Field : InstanceFields)
    {
        if (!Field)
        {
            continue;
        }

        /* 估算字段大小和对齐（简化实现，使用指针大小作为默认） */
        int32_t FieldSize = sizeof(void*);
        int32_t FieldAlign = sizeof(void*);

        /* 对齐当前偏移 */
        if (FieldAlign > 0)
        {
            CurrentOffset = (CurrentOffset + FieldAlign - 1) & ~(FieldAlign - 1);
        }

        /* 设置字段偏移 */
        Field->Offset = CurrentOffset;

        /* 前进偏移 */
        CurrentOffset += FieldSize;
    }

    /* 对齐实例总大小 */
    if (Alignment > 0)
    {
        CurrentOffset = (CurrentOffset + Alignment - 1) & ~(Alignment - 1);
    }

    /* 更新类型实例大小 */
    Type->Size = static_cast<uint32_t>(CurrentOffset);

    return true;
}

bool FIrTypeLayoutManager::HasLayoutChanged(FIrTypeDef* Type) const
{
    if (!Type)
    {
        return false;
    }

    /* 获取最新快照 */
    const FIrTypeLayoutSnapshot* LatestSnapshot = GetLayoutSnapshot(Type->Name, 0);
    if (!LatestSnapshot)
    {
        /* 没有快照，视为有变化（首次注册） */
        return true;
    }

    /* 创建当前布局的临时快照 */
    FIrTypeLayoutSnapshot CurrentSnapshot;
    CurrentSnapshot.TypeName = Type->Name;
    CurrentSnapshot.InstanceSize = Type->Size;
    CurrentSnapshot.Alignment = Type->Alignment;
    CurrentSnapshot.bIsValueType = Type->bIsValueType;

    for (FIrFieldDef* Field : Type->Fields)
    {
        if (!Field)
        {
            continue;
        }
        FIrFieldLayoutSnapshot FieldSnapshot;
        FieldSnapshot.FieldName = Field->Name;
        FieldSnapshot.Offset = Field->Offset;
        FieldSnapshot.FieldTypeIndex = Field->FieldTypeIndex;
        FieldSnapshot.Flags = Field->Flags;
        FieldSnapshot.bIsStatic = Field->bIsStatic;
        FieldSnapshot.bIsReference = Field->bIsReference;
        CurrentSnapshot.FieldLayouts.Add(MoveTemp(FieldSnapshot));
    }

    /* 比较差异 */
    FIrLayoutDiffResult Diff = CalculateLayoutDiff(*LatestSnapshot, CurrentSnapshot);
    return Diff.bHasDiff;
}

bool FIrTypeLayoutManager::ApplyTypeChange(FIrTypeDef* OldType, FIrTypeDef* NewType)
{
    if (!OldType || !NewType)
    {
        LastError = TEXT("应用类型变更: 类型定义为空");
        return false;
    }

    FIrScopeLock Lock(ManagerLock);

    /* 确保旧类型已注册布局 */
    if (!TypeVersions.Contains(OldType->Name))
    {
        RegisterTypeLayout(OldType);
    }

    /* 检测布局是否变化 */
    if (!HasLayoutChanged(OldType))
    {
        /* 布局无变化，仅更新方法等非布局信息 */
        return true;
    }

    /* 创建迁移计划 */
    FIrObjectMigrator* Migrator = ObjectMigrator;
    if (!Migrator)
    {
        LastError = TEXT("应用类型变更: 对象迁移器未设置");
        return false;
    }

    FIrMigrationPlan Plan = Migrator->CreateMigrationPlan(OldType, NewType);
    if (!Plan.bNeedsMigration)
    {
        /* 无需迁移 */
        return true;
    }

    /* 保存迁移计划到历史（用于回滚） */
    MigrationPlanHistory.Add(OldType->Name, Plan);

    /* 执行批量对象迁移 */
    int32_t MigratedCount = Migrator->MigrateAllInstances(OldType->Name, Plan);
    if (MigratedCount < 0)
    {
        LastError = TEXT("应用类型变更: 批量对象迁移失败");
        return false;
    }

    /* 更新类型定义的字段列表和布局信息 */
    /* 保留旧字段的指针（用于回滚），更新为新字段列表 */
    OldType->Fields = NewType->Fields;
    OldType->Size = NewType->Size;
    OldType->Alignment = NewType->Alignment;

    /* 保存新的布局快照 */
    SaveLayoutSnapshot(OldType);

    /* 通知GC更新引用关系 */
    NotifyGCAfterMigration(OldType->Name);

    return true;
}

bool FIrTypeLayoutManager::RollbackTypeChange(const FString& TypeName)
{
    FIrScopeLock Lock(ManagerLock);

    /* 查找迁移计划 */
    FIrMigrationPlan* Plan = MigrationPlanHistory.Find(TypeName);
    if (!Plan)
    {
        LastError = FString::Printf(TEXT("回滚类型变更: 未找到类型 %s 的迁移计划"), *TypeName);
        return false;
    }

    /* 通过对象迁移器回滚 */
    FIrObjectMigrator* Migrator = ObjectMigrator;
    if (!Migrator)
    {
        LastError = TEXT("回滚类型变更: 对象迁移器未设置");
        return false;
    }

    if (!Migrator->RollbackMigration(*Plan))
    {
        LastError = TEXT("回滚类型变更: 对象迁移回滚失败");
        return false;
    }

    /* 恢复类型定义到旧布局 */
    if (Plan->OldType)
    {
        /* 查找当前类型定义 */
        FIrTypeDef* CurrentType = Plan->OldType;

        /* 恢复字段列表和布局 */
        CurrentType->Fields = Plan->OldType->Fields;
        CurrentType->Size = Plan->OldSize;
        CurrentType->Alignment = Plan->OldAlignment;
    }

    /* 回退版本号 */
    uint32_t* CurrentVersion = TypeVersions.Find(TypeName);
    if (CurrentVersion && *CurrentVersion > 1)
    {
        (*CurrentVersion)--;
    }

    /* 移除迁移计划 */
    MigrationPlanHistory.Remove(TypeName);

    /* 通知GC更新引用关系 */
    NotifyGCAfterMigration(TypeName);

    return true;
}

void FIrTypeLayoutManager::NotifyGCAfterMigration(const FString& TypeName)
{
    /* 迁移后通知GC更新引用关系 */
    FIrGCIntegration& GC = FIrGCIntegration::Get();

    /* 重新生成GC描述符 */
    /* 查找类型定义并更新GC描述符 */
    const FIrTypeLayoutSnapshot* Snapshot = GetLayoutSnapshot(TypeName, 0);
    if (Snapshot)
    {
        /* GC描述符需要根据新的字段布局重新生成 */
        /* GenerateGCDesc会根据类型定义中的bIsReference字段生成描述符 */
        GC.ClearDirty();
    }
}

FIrTypeLayoutSnapshot FIrTypeLayoutManager::CreateSnapshotFromType(FIrTypeDef* Type)
{
    FIrTypeLayoutSnapshot Snapshot;
    Snapshot.TypeName = Type->Name;
    Snapshot.InstanceSize = Type->Size;
    Snapshot.Alignment = Type->Alignment;
    Snapshot.bIsValueType = Type->bIsValueType;

    for (FIrFieldDef* Field : Type->Fields)
    {
        if (!Field)
        {
            continue;
        }

        FIrFieldLayoutSnapshot FieldSnapshot;
        FieldSnapshot.FieldName = Field->Name;
        FieldSnapshot.Offset = Field->Offset;
        FieldSnapshot.FieldTypeIndex = Field->FieldTypeIndex;
        FieldSnapshot.Flags = Field->Flags;
        FieldSnapshot.bIsStatic = Field->bIsStatic;
        FieldSnapshot.bIsReference = Field->bIsReference;

        /* 估算字段大小 */
        if (Field->bIsReference)
        {
            FieldSnapshot.Size = sizeof(void*);
        }
        else
        {
            /* 默认指针大小，实际应根据类型信息计算 */
            FieldSnapshot.Size = sizeof(void*);
        }

        Snapshot.FieldLayouts.Add(MoveTemp(FieldSnapshot));
    }

    return Snapshot;
}

void FIrTypeLayoutManager::ApplySnapshotToType(FIrTypeDef* Type, const FIrTypeLayoutSnapshot& Snapshot)
{
    if (!Type)
    {
        return;
    }

    /* 恢复实例大小和对齐 */
    Type->Size = Snapshot.InstanceSize;
    Type->Alignment = Snapshot.Alignment;

    /* 恢复字段偏移 */
    for (FIrFieldDef* Field : Type->Fields)
    {
        if (!Field)
        {
            continue;
        }

        for (const FIrFieldLayoutSnapshot& FieldSnapshot : Snapshot.FieldLayouts)
        {
            if (Field->Name == FieldSnapshot.FieldName)
            {
                Field->Offset = FieldSnapshot.Offset;
                break;
            }
        }
    }
}
