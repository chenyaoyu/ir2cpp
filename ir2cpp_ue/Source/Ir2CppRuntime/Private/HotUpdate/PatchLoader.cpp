#include "HotUpdate/PatchLoader.h"
#include "IrTypeRegistry.h"
#include "IrDeserializer.h"
#include "IrDllFormat.h"
#include "HAL/PlatformFileManager.h"

// ========================================================================
// FIrPatchLoader 实现
// ========================================================================

/** 构造函数 */
FIrPatchLoader::FIrPatchLoader()
    : TypeRegistry(nullptr)
    , Deserializer(nullptr)
{
}

/** 析构函数 */
FIrPatchLoader::~FIrPatchLoader()
{
    /* 卸载所有已加载的补丁 */
    FScopeLock Lock(&LoaderLock);
    for (auto& Pair : LoadedPatches)
    {
        if (Pair.Value.bIsLoaded)
        {
            RollbackTypeChanges(Pair.Value);
            RollbackMethodChanges(Pair.Value);
            Pair.Value.bIsLoaded = false;
        }
    }
    LoadedPatches.Empty();
    Errors.Empty();
    TypeRegistry = nullptr;
    Deserializer = nullptr;
}

/** 设置类型注册表引用 */
void FIrPatchLoader::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

/** 设置反序列化器引用 */
void FIrPatchLoader::SetDeserializer(FIrDeserializer* InDeserializer)
{
    Deserializer = InDeserializer;
}

/**
 * 加载补丁 DLL
 * 反序列化补丁 DLL，应用类型/方法/字段变更，备份原始数据
 */
bool FIrPatchLoader::LoadPatch(const FString& PatchDllPath, uint64_t BaselineVersion)
{
    FScopeLock Lock(&LoaderLock);
    Errors.Reset();

    /* 检查是否已加载同名补丁 */
    if (LoadedPatches.Contains(PatchDllPath))
    {
        Errors.Add(FString::Printf(TEXT("LoadPatch: 补丁已加载，路径=%s"), *PatchDllPath));
        return false;
    }

    /* 检查类型注册表 */
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("LoadPatch: 类型注册表未设置"));
        return false;
    }

    /* 检查反序列化器 */
    if (Deserializer == nullptr)
    {
        Errors.Add(TEXT("LoadPatch: 反序列化器未设置"));
        return false;
    }

    /* 第 1 步：反序列化补丁 DLL 文件 */
    if (!Deserializer->LoadFromFile(PatchDllPath))
    {
        const TArray<FString>& LoadErrors = Deserializer->GetErrors();
        for (const FString& Err : LoadErrors)
        {
            Errors.Add(FString::Printf(TEXT("[Deserializer] %s"), *Err));
        }
        return false;
    }

    /* 第 2 步：验证补丁 DLL 类型 */
    const FIrpDllHeader& Header = Deserializer->GetHeader();
    if (Header.PatchType != EIrDllPatchType::PatchDll)
    {
        Errors.Add(FString::Printf(TEXT("LoadPatch: 非 PatchDll 类型，PatchType=%d"),
            static_cast<int32_t>(Header.PatchType)));
        Deserializer->Reset();
        return false;
    }

    /* 第 3 步：创建补丁记录 */
    FIrLoadedPatch Patch;
    Patch.PatchDllPath = PatchDllPath;
    Patch.PatchVersion = Header.AotSignatureHash;
    Patch.BaselineVersion = BaselineVersion;
    Patch.bIsLoaded = false;

    /* 收集新增方法名，用于注册后查找指针 */
    TArray<FString> AddedMethodNames;

    /* 第 4 步：解析方法变更列表并应用变更 */
    int32_t MethodDefCount = Deserializer->GetMethodDefCount();
    for (int32_t i = 0; i < MethodDefCount; ++i)
    {
        FIrpSerializedMethodDef SerMethodDef;
        if (!Deserializer->GetSerializedMethodDef(i, SerMethodDef))
        {
            Errors.Add(FString::Printf(TEXT("LoadPatch: 获取方法定义 %d 失败"), i));
            continue;
        }

        /* 从方法变更条目中获取变更类型 */
        FString MethodName = Deserializer->GetString(SerMethodDef.NameStringRef);

        /* 根据方法在注册表中的存在性判断变更类型 */
        const FIrRuntimeMethodInfo* ExistingMethod = TypeRegistry->FindMethodInfoByName(MethodName);
        if (ExistingMethod == nullptr)
        {
            /* 新增方法 */
            int32_t NewMethodIndex = TypeRegistry->GetMethodDefCount() + i;
            TArray<uint8> NewIrCodeData;
            if (SerMethodDef.IrCodeSize > 0)
            {
                Deserializer->GetIrMethodBody(SerMethodDef.IrCodeOffset, SerMethodDef.IrCodeSize, NewIrCodeData);
            }
            ApplyMethodAdded(Patch, NewMethodIndex,
                SerMethodDef.IrCodeOffset, SerMethodDef.IrCodeSize, NewIrCodeData);
            AddedMethodNames.Add(MethodName);
        }
        else
        {
            /* 修改方法 */
            TArray<uint8> NewIrCodeData;
            if (SerMethodDef.IrCodeSize > 0)
            {
                Deserializer->GetIrMethodBody(SerMethodDef.IrCodeOffset, SerMethodDef.IrCodeSize, NewIrCodeData);
            }
            ApplyMethodModified(Patch, ExistingMethod->MethodDefIndex,
                SerMethodDef.IrCodeOffset, SerMethodDef.IrCodeSize, NewIrCodeData);
        }
    }

    /* 收集新增类型名，用于注册后查找指针 */
    TArray<FString> AddedTypeNames;

    /* 第 5 步：解析类型变更并应用 */
    int32_t TypeDefCount = Deserializer->GetTypeDefCount();
    for (int32_t i = 0; i < TypeDefCount; ++i)
    {
        FIrpSerializedTypeDef SerTypeDef;
        if (!Deserializer->GetSerializedTypeDef(i, SerTypeDef))
        {
            Errors.Add(FString::Printf(TEXT("LoadPatch: 获取类型定义 %d 失败"), i));
            continue;
        }

        FString TypeName = Deserializer->GetString(SerTypeDef.NameStringRef);
        const FIrRuntimeTypeInfo* ExistingType = TypeRegistry->FindTypeInfoByName(TypeName);
        if (ExistingType == nullptr)
        {
            /* 新增类型 */
            ApplyTypeAdded(Patch, TypeRegistry->GetTypeDefCount() + i);
            AddedTypeNames.Add(TypeName);
        }
        else
        {
            /* 修改类型 */
            TArray<int32_t> NewFieldOffsets;
            NewFieldOffsets.SetNum(SerTypeDef.FieldCount);
            for (int32_t f = 0; f < SerTypeDef.FieldCount; ++f)
            {
                /* 从字段定义中获取偏移量 */
                FIrpSerializedFieldDef SerFieldDef;
                if (Deserializer->GetSerializedFieldDef(SerTypeDef.FieldStartIndex + f, SerFieldDef))
                {
                    NewFieldOffsets[f] = SerFieldDef.Offset;
                }
            }
            ApplyTypeModified(Patch, ExistingType->TypeDefIndex,
                SerTypeDef.InstanceSize, NewFieldOffsets);
        }
    }

    /* 第 6 步：注册变更的类型和方法到类型注册表 */
    if (!TypeRegistry->RegisterFromDeserializer(*Deserializer))
    {
        const TArray<FString>& RegErrors = TypeRegistry->GetErrors();
        for (const FString& Err : RegErrors)
        {
            Errors.Add(FString::Printf(TEXT("[TypeRegistry] %s"), *Err));
        }
        /* 注册失败，回滚已应用的变更 */
        RollbackTypeChanges(Patch);
        RollbackMethodChanges(Patch);
        Deserializer->Reset();
        return false;
    }

    /* 第 6.5 步：将新增方法和类型的指针记录到补丁信息中 */
    for (const FString& AddedMethodName : AddedMethodNames)
    {
        FIrRuntimeMethodInfo* AddedMethod = const_cast<FIrRuntimeMethodInfo*>(
            TypeRegistry->FindMethodInfoByName(AddedMethodName));
        if (AddedMethod != nullptr)
        {
            AddedMethod->bIsHotUpdate = true;
            Patch.AddedMethods.Add(AddedMethod);
        }
    }
    for (const FString& AddedTypeName : AddedTypeNames)
    {
        FIrRuntimeTypeInfo* AddedType = const_cast<FIrRuntimeTypeInfo*>(
            TypeRegistry->FindTypeInfoByName(AddedTypeName));
        if (AddedType != nullptr)
        {
            Patch.AddedTypes.Add(AddedType);
        }
    }

    /* 第 7 步：标记补丁为已加载 */
    Patch.bIsLoaded = true;
    LoadedPatches.Add(PatchDllPath, MoveTemp(Patch));

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 补丁加载成功，路径=%s，方法变更=%d，类型变更=%d"),
        *PatchDllPath, MethodDefCount, TypeDefCount);

    return true;
}

/**
 * 卸载指定补丁
 * 回滚类型变更，回滚方法变更，清理备份
 */
bool FIrPatchLoader::UnloadPatch(const FString& PatchDllPath)
{
    FScopeLock Lock(&LoaderLock);
    Errors.Reset();

    FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    if (Patch == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("UnloadPatch: 补丁未找到，路径=%s"), *PatchDllPath));
        return false;
    }

    if (!Patch->bIsLoaded)
    {
        Errors.Add(FString::Printf(TEXT("UnloadPatch: 补丁未加载，路径=%s"), *PatchDllPath));
        return false;
    }

    /* 先回滚类型变更，再回滚方法变更（与加载顺序相反） */
    RollbackTypeChanges(*Patch);
    RollbackMethodChanges(*Patch);

    /* 清理补丁记录 */
    Patch->bIsLoaded = false;
    Patch->MethodBackups.Empty();
    Patch->TypeBackups.Empty();
    Patch->ModifiedMethods.Empty();
    Patch->AddedMethods.Empty();
    Patch->DeletedMethods.Empty();
    Patch->ModifiedTypes.Empty();
    Patch->AddedTypes.Empty();
    Patch->DeletedTypes.Empty();

    LoadedPatches.Remove(PatchDllPath);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 补丁卸载成功，路径=%s"), *PatchDllPath);

    return true;
}

/**
 * 获取补丁变更的方法列表（Modified + Added）
 * 用于补丁加载后通知 DHE 引擎切换执行模式
 */
TArray<FIrRuntimeMethodInfo*> FIrPatchLoader::GetPatchChangedMethods(const FString& PatchDllPath) const
{
    FScopeLock Lock(&LoaderLock);

    TArray<FIrRuntimeMethodInfo*> ChangedMethods;

    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    if (Patch == nullptr || !Patch->bIsLoaded)
    {
        return ChangedMethods;
    }

    /* Modified 方法：补丁修改了原始方法，需要切换为 Interpreter */
    for (FIrRuntimeMethodInfo* ModifiedMethod : Patch->ModifiedMethods)
    {
        ChangedMethods.Add(ModifiedMethod);
    }

    /* Added 方法：新增方法，需要设置为 Interpreter */
    for (FIrRuntimeMethodInfo* AddedMethod : Patch->AddedMethods)
    {
        ChangedMethods.Add(AddedMethod);
    }

    return ChangedMethods;
}

/**
 * 获取补丁恢复的方法列表（Modified + Deleted）
 * 用于补丁卸载后通知 DHE 引擎失效缓存
 */
TArray<FIrRuntimeMethodInfo*> FIrPatchLoader::GetPatchRestoredMethods(const FString& PatchDllPath) const
{
    FScopeLock Lock(&LoaderLock);

    TArray<FIrRuntimeMethodInfo*> RestoredMethods;

    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    if (Patch == nullptr || !Patch->bIsLoaded)
    {
        return RestoredMethods;
    }

    /* Modified 方法：卸载后恢复原始代码，需要失效缓存重新决策 */
    for (FIrRuntimeMethodInfo* ModifiedMethod : Patch->ModifiedMethods)
    {
        RestoredMethods.Add(ModifiedMethod);
    }

    /* Deleted 方法：卸载后方法恢复存在，需要失效缓存重新决策 */
    for (FIrRuntimeMethodInfo* DeletedMethod : Patch->DeletedMethods)
    {
        RestoredMethods.Add(DeletedMethod);
    }

    return RestoredMethods;
}

/** 获取所有已加载补丁的映射（返回拷贝，线程安全） */
TMap<FString, FIrLoadedPatch> FIrPatchLoader::GetLoadedPatches() const
{
    FScopeLock Lock(&LoaderLock);
    return LoadedPatches;
}

/** 检查指定补丁是否已加载 */
bool FIrPatchLoader::IsPatchLoaded(const FString& PatchDllPath) const
{
    FScopeLock Lock(&LoaderLock);
    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    return Patch != nullptr && Patch->bIsLoaded;
}

/** 获取错误信息列表 */
const TArray<FString>& FIrPatchLoader::GetErrors() const
{
    return Errors;
}

/**
 * 卸载指定版本补丁
 * 查找匹配版本号的补丁，通过路径调用 UnloadPatch 卸载
 */
bool FIrPatchLoader::UnloadPatchByVersion(int32_t PatchVersion)
{
    /* 查找指定版本的补丁路径 */
    FString PatchPath;
    {
        FScopeLock Lock(&LoaderLock);
        for (const auto& Pair : LoadedPatches)
        {
            if (Pair.Value.PatchVersion == PatchVersion && Pair.Value.bIsLoaded)
            {
                PatchPath = Pair.Key;
                break;
            }
        }
    }

    if (PatchPath.IsEmpty())
    {
        Errors.Add(FString::Printf(TEXT("UnloadPatchByVersion: 未找到版本号 %d 的已加载补丁"), PatchVersion));
        return false;
    }

    /* 通过路径卸载补丁 */
    return UnloadPatch(PatchPath);
}

/**
 * 回滚指定补丁的方法变更（按路径）
 * 从备份恢复原始 IrCode -> 重置 bIsHotUpdate
 */
bool FIrPatchLoader::RollbackMethodChanges(const FString& PatchDllPath)
{
    FScopeLock Lock(&LoaderLock);
    Errors.Reset();

    FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    if (Patch == nullptr || !Patch->bIsLoaded)
    {
        Errors.Add(FString::Printf(TEXT("RollbackMethodChanges: 补丁未找到或未加载，路径=%s"), *PatchDllPath));
        return false;
    }

    RollbackMethodChanges(*Patch);
    return true;
}

/**
 * 回滚指定补丁的类型变更（按路径）
 * 从备份恢复原始类型布局
 */
bool FIrPatchLoader::RollbackTypeChanges(const FString& PatchDllPath)
{
    FScopeLock Lock(&LoaderLock);
    Errors.Reset();

    FIrLoadedPatch* Patch = LoadedPatches.Find(PatchDllPath);
    if (Patch == nullptr || !Patch->bIsLoaded)
    {
        Errors.Add(FString::Printf(TEXT("RollbackTypeChanges: 补丁未找到或未加载，路径=%s"), *PatchDllPath));
        return false;
    }

    RollbackTypeChanges(*Patch);
    return true;
}

/**
 * 按版本号回滚方法变更（先回滚类型再回滚方法，M-7 修复）
 * 查找匹配版本号的补丁，依次回滚类型变更和方法变更
 */
bool FIrPatchLoader::RollbackMethodChangesByVersion(int32_t PatchVersion)
{
    FScopeLock Lock(&LoaderLock);
    Errors.Reset();

    FIrLoadedPatch* TargetPatch = nullptr;
    for (auto& Pair : LoadedPatches)
    {
        if (Pair.Value.PatchVersion == PatchVersion && Pair.Value.bIsLoaded)
        {
            TargetPatch = &Pair.Value;
            break;
        }
    }

    if (TargetPatch == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("RollbackMethodChangesByVersion: 未找到版本号 %d 的已加载补丁"), PatchVersion));
        return false;
    }

    /* 先回滚类型变更，再回滚方法变更（M-7 修复） */
    RollbackTypeChanges(*TargetPatch);
    RollbackMethodChanges(*TargetPatch);
    return true;
}

// ========================================================================
// 私有方法实现
// ========================================================================

/**
 * 应用方法修改变更
 * 备份原始 IrCode -> 替换为补丁 IrCode -> 设置 bIsHotUpdate=true
 */
bool FIrPatchLoader::ApplyMethodModified(FIrLoadedPatch& Patch, int32_t MethodDefIndex,
    int32_t NewIrCodeOffset, int32_t NewIrCodeSize, const TArray<uint8>& NewIrCodeData)
{
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("ApplyMethodModified: 类型注册表未设置"));
        return false;
    }

    /* 获取原始方法信息 */
    const FIrRuntimeMethodInfo* OriginalMethod = TypeRegistry->GetMethodInfo(MethodDefIndex);
    if (OriginalMethod == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("ApplyMethodModified: 未找到方法索引 %d"), MethodDefIndex));
        return false;
    }

    /* 备份原始方法信息 */
    FIrMethodBackup Backup;
    Backup.MethodDefIndex = MethodDefIndex;
    Backup.OriginalIrCodeOffset = OriginalMethod->IrCodeOffset;
    Backup.OriginalIrCodeSize = OriginalMethod->IrCodeSize;
    Backup.bOriginalIsHotUpdate = OriginalMethod->bIsHotUpdate;
    Backup.ChangeType = EIrMethodChangeType::Modified;

    /* 备份原始 IR 代码数据 */
    if (OriginalMethod->IrCodeSize > 0 && Deserializer != nullptr)
    {
        Deserializer->GetIrMethodBody(OriginalMethod->IrCodeOffset, OriginalMethod->IrCodeSize,
            Backup.OriginalIrCodeData);
    }

    Patch.MethodBackups.Add(MethodDefIndex, Backup);

    /* 替换方法的 IR 代码信息 */
    FIrRuntimeMethodInfo* MutableMethod = const_cast<FIrRuntimeMethodInfo*>(OriginalMethod);
    MutableMethod->IrCodeOffset = NewIrCodeOffset;
    MutableMethod->IrCodeSize = NewIrCodeSize;
    MutableMethod->bIsHotUpdate = true;

    /* 记录到 ModifiedMethods 列表 */
    Patch.ModifiedMethods.Add(MutableMethod);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 方法已修改，索引=%d，新IrCode偏移=%d，新IrCode大小=%d"),
        MethodDefIndex, NewIrCodeOffset, NewIrCodeSize);

    return true;
}

/**
 * 应用方法新增变更
 * 添加新方法到注册表 -> 设置 bIsHotUpdate=true
 */
bool FIrPatchLoader::ApplyMethodAdded(FIrLoadedPatch& Patch, int32_t MethodDefIndex,
    int32_t NewIrCodeOffset, int32_t NewIrCodeSize, const TArray<uint8>& NewIrCodeData)
{
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("ApplyMethodAdded: 类型注册表未设置"));
        return false;
    }

    /* 新增方法会在 RegisterFromDeserializer 中被添加到类型注册表 */
    /* 此处记录变更信息，方法索引在注册后更新 */
    FIrMethodBackup Backup;
    Backup.MethodDefIndex = MethodDefIndex;
    Backup.OriginalIrCodeOffset = 0;
    Backup.OriginalIrCodeSize = 0;
    Backup.bOriginalIsHotUpdate = false;
    Backup.ChangeType = EIrMethodChangeType::Added;

    Patch.MethodBackups.Add(MethodDefIndex, Backup);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 方法已新增，索引=%d，IrCode偏移=%d，IrCode大小=%d"),
        MethodDefIndex, NewIrCodeOffset, NewIrCodeSize);

    return true;
}

/**
 * 应用方法删除变更
 * 备份原始 IrCode -> 清空 IrCode -> 设置 bIsHotUpdate=false
 */
bool FIrPatchLoader::ApplyMethodDeleted(FIrLoadedPatch& Patch, int32_t MethodDefIndex)
{
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("ApplyMethodDeleted: 类型注册表未设置"));
        return false;
    }

    const FIrRuntimeMethodInfo* OriginalMethod = TypeRegistry->GetMethodInfo(MethodDefIndex);
    if (OriginalMethod == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("ApplyMethodDeleted: 未找到方法索引 %d"), MethodDefIndex));
        return false;
    }

    /* 备份原始方法信息 */
    FIrMethodBackup Backup;
    Backup.MethodDefIndex = MethodDefIndex;
    Backup.OriginalIrCodeOffset = OriginalMethod->IrCodeOffset;
    Backup.OriginalIrCodeSize = OriginalMethod->IrCodeSize;
    Backup.bOriginalIsHotUpdate = OriginalMethod->bIsHotUpdate;
    Backup.ChangeType = EIrMethodChangeType::Deleted;

    /* 备份原始 IR 代码数据 */
    if (OriginalMethod->IrCodeSize > 0 && Deserializer != nullptr)
    {
        Deserializer->GetIrMethodBody(OriginalMethod->IrCodeOffset, OriginalMethod->IrCodeSize,
            Backup.OriginalIrCodeData);
    }

    Patch.MethodBackups.Add(MethodDefIndex, Backup);

    /* 清空方法的 IR 代码 */
    FIrRuntimeMethodInfo* MutableMethod = const_cast<FIrRuntimeMethodInfo*>(OriginalMethod);
    MutableMethod->IrCodeOffset = 0;
    MutableMethod->IrCodeSize = 0;
    MutableMethod->bIsHotUpdate = false;

    /* 记录到 DeletedMethods 列表 */
    Patch.DeletedMethods.Add(MutableMethod);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 方法已删除，索引=%d"), MethodDefIndex);

    return true;
}

/**
 * 应用类型修改变更
 * 备份原始类型布局 -> 更新类型信息
 */
bool FIrPatchLoader::ApplyTypeModified(FIrLoadedPatch& Patch, int32_t TypeDefIndex,
    int32_t NewInstanceSize, const TArray<int32_t>& NewFieldOffsets)
{
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("ApplyTypeModified: 类型注册表未设置"));
        return false;
    }

    const FIrRuntimeTypeInfo* OriginalType = TypeRegistry->GetTypeInfo(TypeDefIndex);
    if (OriginalType == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("ApplyTypeModified: 未找到类型索引 %d"), TypeDefIndex));
        return false;
    }

    /* 备份原始类型信息 */
    FIrTypeBackup Backup;
    Backup.TypeDefIndex = TypeDefIndex;
    Backup.OriginalInstanceSize = OriginalType->InstanceSize;
    Backup.OriginalFieldOffsets = OriginalType->FieldOffsets;
    Backup.OriginalVTable = OriginalType->VTable;
    Backup.ChangeType = EIrTypeChangeType::Modified;

    Patch.TypeBackups.Add(TypeDefIndex, Backup);

    /* 更新类型信息 */
    FIrRuntimeTypeInfo* MutableType = const_cast<FIrRuntimeTypeInfo*>(OriginalType);
    MutableType->InstanceSize = NewInstanceSize;
    if (NewFieldOffsets.Num() > 0)
    {
        MutableType->FieldOffsets = NewFieldOffsets;
    }

    /* 记录到 ModifiedTypes 列表 */
    Patch.ModifiedTypes.Add(MutableType);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 类型已修改，索引=%d，新实例大小=%d"),
        TypeDefIndex, NewInstanceSize);

    return true;
}

/**
 * 应用类型新增变更
 * 添加新类型到注册表
 */
bool FIrPatchLoader::ApplyTypeAdded(FIrLoadedPatch& Patch, int32_t TypeDefIndex)
{
    /* 新增类型会在 RegisterFromDeserializer 中被添加到类型注册表 */
    FIrTypeBackup Backup;
    Backup.TypeDefIndex = TypeDefIndex;
    Backup.ChangeType = EIrTypeChangeType::Added;

    Patch.TypeBackups.Add(TypeDefIndex, Backup);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 类型已新增，索引=%d"), TypeDefIndex);

    return true;
}

/**
 * 应用类型删除变更
 * 备份原始类型布局 -> 标记为已删除
 */
bool FIrPatchLoader::ApplyTypeDeleted(FIrLoadedPatch& Patch, int32_t TypeDefIndex)
{
    if (TypeRegistry == nullptr)
    {
        Errors.Add(TEXT("ApplyTypeDeleted: 类型注册表未设置"));
        return false;
    }

    const FIrRuntimeTypeInfo* OriginalType = TypeRegistry->GetTypeInfo(TypeDefIndex);
    if (OriginalType == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("ApplyTypeDeleted: 未找到类型索引 %d"), TypeDefIndex));
        return false;
    }

    /* 备份原始类型信息 */
    FIrTypeBackup Backup;
    Backup.TypeDefIndex = TypeDefIndex;
    Backup.OriginalInstanceSize = OriginalType->InstanceSize;
    Backup.OriginalFieldOffsets = OriginalType->FieldOffsets;
    Backup.OriginalVTable = OriginalType->VTable;
    Backup.ChangeType = EIrTypeChangeType::Deleted;

    Patch.TypeBackups.Add(TypeDefIndex, Backup);

    /* 标记类型实例大小为 0 表示已删除 */
    FIrRuntimeTypeInfo* MutableType = const_cast<FIrRuntimeTypeInfo*>(OriginalType);
    MutableType->InstanceSize = 0;

    /* 记录到 DeletedTypes 列表 */
    Patch.DeletedTypes.Add(MutableType);

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 类型已删除，索引=%d"), TypeDefIndex);

    return true;
}

/**
 * 回滚方法变更
 * 从备份恢复原始 IrCode -> 重置 bIsHotUpdate
 */
void FIrPatchLoader::RollbackMethodChanges(FIrLoadedPatch& Patch)
{
    if (TypeRegistry == nullptr)
    {
        return;
    }

    for (auto& BackupPair : Patch.MethodBackups)
    {
        const FIrMethodBackup& Backup = BackupPair.Value;

        if (Backup.ChangeType == EIrMethodChangeType::Modified)
        {
            /* 恢复修改的方法 */
            FIrRuntimeMethodInfo* Method = const_cast<FIrRuntimeMethodInfo*>(
                TypeRegistry->GetMethodInfo(Backup.MethodDefIndex));
            if (Method != nullptr)
            {
                Method->IrCodeOffset = Backup.OriginalIrCodeOffset;
                Method->IrCodeSize = Backup.OriginalIrCodeSize;
                Method->bIsHotUpdate = Backup.bOriginalIsHotUpdate;
            }
        }
        else if (Backup.ChangeType == EIrMethodChangeType::Deleted)
        {
            /* 恢复删除的方法 */
            FIrRuntimeMethodInfo* Method = const_cast<FIrRuntimeMethodInfo*>(
                TypeRegistry->GetMethodInfo(Backup.MethodDefIndex));
            if (Method != nullptr)
            {
                Method->IrCodeOffset = Backup.OriginalIrCodeOffset;
                Method->IrCodeSize = Backup.OriginalIrCodeSize;
                Method->bIsHotUpdate = Backup.bOriginalIsHotUpdate;
            }
        }
        /* Added 方法不需要回滚，因为 RegisterFromDeserializer 添加的方法
         * 会在类型注册表 Reset 时一起清理 */
    }

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 方法变更已回滚，备份数量=%d"),
        Patch.MethodBackups.Num());
}

/**
 * 回滚类型变更
 * 从备份恢复原始类型布局
 */
void FIrPatchLoader::RollbackTypeChanges(FIrLoadedPatch& Patch)
{
    if (TypeRegistry == nullptr)
    {
        return;
    }

    for (auto& BackupPair : Patch.TypeBackups)
    {
        const FIrTypeBackup& Backup = BackupPair.Value;

        if (Backup.ChangeType == EIrTypeChangeType::Modified)
        {
            /* 恢复修改的类型 */
            FIrRuntimeTypeInfo* Type = const_cast<FIrRuntimeTypeInfo*>(
                TypeRegistry->GetTypeInfo(Backup.TypeDefIndex));
            if (Type != nullptr)
            {
                Type->InstanceSize = Backup.OriginalInstanceSize;
                Type->FieldOffsets = Backup.OriginalFieldOffsets;
                Type->VTable = Backup.OriginalVTable;
            }
        }
        else if (Backup.ChangeType == EIrTypeChangeType::Deleted)
        {
            /* 恢复删除的类型 */
            FIrRuntimeTypeInfo* Type = const_cast<FIrRuntimeTypeInfo*>(
                TypeRegistry->GetTypeInfo(Backup.TypeDefIndex));
            if (Type != nullptr)
            {
                Type->InstanceSize = Backup.OriginalInstanceSize;
                Type->FieldOffsets = Backup.OriginalFieldOffsets;
                Type->VTable = Backup.OriginalVTable;
            }
        }
        /* Added 类型不需要回滚，同 Added 方法 */
    }

    UE_LOG(LogTemp, Log, TEXT("PatchLoader: 类型变更已回滚，备份数量=%d"),
        Patch.TypeBackups.Num());
}
