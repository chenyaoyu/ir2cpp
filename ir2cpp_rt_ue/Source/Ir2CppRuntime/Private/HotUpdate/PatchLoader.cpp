#include "HotUpdate/PatchLoader.h"
#include "HotUpdate/PatchStack.h"
#include "Metadata/MetadataLoader.h"
#include "Metadata/MetadataTypes.h"
#include "Metadata/MethodRegistry.h"
#include "Metadata/TypeRegistry.h"
#include "TypeSystem/VTable.h"
#include "TypeSystem/ObjectMigrator.h"
#include "TypeSystem/TypeLayoutManager.h"
#include "DllFormat.h"
#include "Compression/PatchCompressor.h"
#include "ThreadSafety/IrSafepoint.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMemory.h"

FIrPatchLoader::FIrPatchLoader()
    : MetadataLoader(nullptr)
    , MethodRegistry(nullptr)
    , TypeRegistry(nullptr)
    , VTableManager(nullptr)
    , ObjectMigrator(nullptr)
    , TypeLayoutManager(nullptr)
    , CurrentBaselineHash(0)
    , PatchVerifier(nullptr)
    , CurrentAotHash(0)
    , CurrentPatchTopVersion(0)
    , PatchStackPtr(nullptr)
    , StwRwLock(nullptr)
    , SafepointManagerPtr(nullptr)
    , bInitialized(false)
{
}

FIrPatchLoader::~FIrPatchLoader()
{
    Shutdown();
}

bool FIrPatchLoader::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    LoadedPatches.Empty();

    bInitialized = true;
    return true;
}

void FIrPatchLoader::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    /* 回滚所有已加载的补丁 */
    TArray<FString> PatchNames;
    LoadedPatches.GetKeys(PatchNames);
    for (const FString& PatchName : PatchNames)
    {
        UnloadPatch(PatchName);
    }

    LoadedPatches.Empty();

    MetadataLoader = nullptr;
    MethodRegistry = nullptr;
    TypeRegistry = nullptr;
    VTableManager = nullptr;
    ObjectMigrator = nullptr;
    TypeLayoutManager = nullptr;
    PatchVerifier = nullptr;
    PatchStackPtr = nullptr;

    bInitialized = false;
}

void FIrPatchLoader::SetMetadataLoader(FIrMetadataLoader* InLoader)
{
    MetadataLoader = InLoader;
}

void FIrPatchLoader::SetMethodRegistry(FIrMethodRegistry* InRegistry)
{
    MethodRegistry = InRegistry;
}

void FIrPatchLoader::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

void FIrPatchLoader::SetVTableManager(FIrVTableManager* InVTableMgr)
{
    VTableManager = InVTableMgr;
}

void FIrPatchLoader::SetBaselineHash(uint64_t InBaselineHash)
{
    CurrentBaselineHash = InBaselineHash;
}

void FIrPatchLoader::SetPatchVerifier(FIrPatchVerifier* InVerifier)
{
    PatchVerifier = InVerifier;
}

void FIrPatchLoader::SetCurrentAotHash(uint64_t InAotHash)
{
    CurrentAotHash = InAotHash;
}

void FIrPatchLoader::SetCurrentPatchTopVersion(uint32_t InVersion)
{
    CurrentPatchTopVersion = InVersion;
}

void FIrPatchLoader::SetObjectMigrator(FIrObjectMigrator* InMigrator)
{
    ObjectMigrator = InMigrator;
}

void FIrPatchLoader::SetTypeLayoutManager(FIrTypeLayoutManager* InLayoutManager)
{
    TypeLayoutManager = InLayoutManager;
}

EIrPatchLoadResult FIrPatchLoader::LoadPatch(const FString& PatchPath)
{
    FIrScopeLock Lock(LoaderLock);

    /* 检查文件是否存在 */
    if (!FPaths::FileExists(PatchPath))
    {
        LastError = FString::Printf(TEXT("补丁文件不存在: %s"), *PatchPath);
        return EIrPatchLoadResult::FileNotFound;
    }

    /* 从路径提取补丁名 */
    FString PatchName = FPaths::GetBaseFilename(PatchPath);

    /* 检查是否已加载 */
    if (IsPatchLoaded(PatchName))
    {
        LastError = FString::Printf(TEXT("补丁已加载: %s"), *PatchName);
        return EIrPatchLoadResult::AlreadyLoaded;
    }

    /* 读取补丁文件到内存 */
    TArray<uint8> RawData;
    if (!FFileHelper::LoadFileToArray(RawData, *PatchPath))
    {
        LastError = FString::Printf(TEXT("读取补丁文件失败: %s"), *PatchPath);
        return EIrPatchLoadResult::FileNotFound;
    }

    /* 检测是否为压缩格式，如果是则先解压 */
    if (FIrPatchCompressor::IsCompressed(RawData.GetData(), RawData.Num()))
    {
        TArray<uint8> DecompressedData;
        if (!FIrPatchCompressor::Decompress(RawData.GetData(), RawData.Num(), 0, DecompressedData))
        {
            LastError = TEXT("压缩补丁解压失败");
            return EIrPatchLoadResult::InvalidFormat;
        }
        RawData = MoveTemp(DecompressedData);
    }

    if (RawData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁文件过小，无法包含有效头");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 解析补丁 DLL 文件头 */
    FIrPatchDllHeader PatchHeader;
    if (!ParsePatchHeader(RawData.GetData(), RawData.Num(), PatchHeader))
    {
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 校验魔数 */
    if (PatchHeader.Magic != IR2CPP_PATCH_DLL_MAGIC)
    {
        LastError = TEXT("补丁文件魔数不匹配");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 校验版本 */
    if (PatchHeader.Version != IR2CPP_PATCH_DLL_VERSION)
    {
        LastError = FString::Printf(TEXT("补丁版本不匹配: 期望 %d, 实际 %d"),
            IR2CPP_PATCH_DLL_VERSION, PatchHeader.Version);
        return EIrPatchLoadResult::VersionMismatch;
    }

    /* 校验基线版本哈希 */
    if (CurrentBaselineHash != 0 && PatchHeader.BaselineHash != CurrentBaselineHash)
    {
        LastError = FString::Printf(TEXT("基线版本不匹配: 期望 0x%016llX, 实际 0x%016llX"),
            CurrentBaselineHash, PatchHeader.BaselineHash);
        return EIrPatchLoadResult::BaselineMismatch;
    }

    /* 补丁签名验证 */
    if (PatchVerifier)
    {
        EIrVerificationMode HeaderMode = static_cast<EIrVerificationMode>(PatchHeader.VerificationMode);

        /* 完整性校验（HashOnly / Hmac / Rsa 模式均执行） */
        if (HeaderMode != EIrVerificationMode::None)
        {
            EIrVerificationResult IntegrityResult = PatchVerifier->VerifyIntegrity(
                RawData.GetData(), RawData.Num(),
                PatchHeader.ContentHash, IR2CPP_CONTENT_HASH_SIZE);

            if (IntegrityResult != EIrVerificationResult::Valid)
            {
                LastError = FString::Printf(TEXT("补丁完整性校验失败: %s"), *PatchVerifier->GetLastError());
                return EIrPatchLoadResult::IntegrityCheckFailed;
            }
        }

        /* 签名验证（Hmac / Rsa 模式执行） */
        if (HeaderMode == EIrVerificationMode::Hmac || HeaderMode == EIrVerificationMode::Rsa)
        {
            EIrVerificationResult SigResult = PatchVerifier->VerifySignature(
                RawData.GetData(), RawData.Num(),
                PatchHeader.SignatureData, IR2CPP_SIGNATURE_DATA_SIZE);

            if (SigResult != EIrVerificationResult::Valid)
            {
                LastError = FString::Printf(TEXT("补丁签名验证失败: %s"), *PatchVerifier->GetLastError());
                return EIrPatchLoadResult::VerificationFailed;
            }
        }

        /* AOT 签名匹配校验 */
        if (CurrentAotHash != 0)
        {
            EIrVerificationResult AotResult = PatchVerifier->VerifyAotSignature(
                PatchHeader.AotSignatureHash, CurrentAotHash);

            if (AotResult != EIrVerificationResult::Valid)
            {
                LastError = FString::Printf(TEXT("AOT签名验证失败: %s"), *PatchVerifier->GetLastError());
                return EIrPatchLoadResult::AotSignatureVerifyFailed;
            }
        }

        /* 补丁版本链校验 */
        if (CurrentPatchTopVersion != 0)
        {
            EIrVerificationResult ChainResult = PatchVerifier->VerifyPatchChain(
                static_cast<uint32_t>(PatchHeader.BasePatchVersion), CurrentPatchTopVersion);

            if (ChainResult != EIrVerificationResult::Valid)
            {
                LastError = FString::Printf(TEXT("补丁链验证失败: %s"), *PatchVerifier->GetLastError());
                return EIrPatchLoadResult::ChainVerifyFailed;
            }
        }
    }

    /* 解析补丁元数据 */
    FIrMetadataContext* PatchMetadata = new FIrMetadataContext();
    if (MetadataLoader)
    {
        EIrMetadataLoadResult LoadResult = MetadataLoader->LoadFromMemory(
            RawData.GetData(), RawData.Num(), *PatchMetadata);

        if (LoadResult != EIrMetadataLoadResult::Success)
        {
            /* 架构师审查 P1 修复：释放元数据中可能已分配的对象，避免内存泄漏
             *  LoadFromMemory 失败前可能已部分填充 TypeDefs/MethodDefs/FieldDefs */
            ReleasePatchMetadataObjects(PatchMetadata);
            delete PatchMetadata;
            LastError = TEXT("解析补丁元数据失败");
            return EIrPatchLoadResult::InvalidFormat;
        }
    }

    /* 解析方法变更列表 */
    TArray<FIrMethodChangeEntry> MethodChanges;
    if (!ParseMethodChangeList(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, MethodChanges))
    {
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(PatchMetadata);
        delete PatchMetadata;
        LastError = TEXT("解析方法变更列表失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 构建已加载补丁信息 */
    FIrLoadedPatch Patch;
    Patch.PatchName = PatchName;
    Patch.PatchPath = PatchPath;
    Patch.RawData = MoveTemp(RawData);
    Patch.PatchMetadata = PatchMetadata;
    Patch.MethodChanges = MethodChanges;
    Patch.BaselineHash = PatchHeader.BaselineHash;
    Patch.PatchVersion = PatchHeader.BasePatchVersion > 0 ? PatchHeader.BasePatchVersion + 1 : 1;
    Patch.BasePatchVersion = PatchHeader.BasePatchVersion;
    Patch.bIsLoaded = true;

    /* 应用方法变更 */
    if (!ApplyMethodChanges(Patch, MethodChanges))
    {
        /* 应用失败，回滚 */
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("应用方法变更失败");
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 解析类型变更列表 */
    TArray<FIrTypeChangeEntry> TypeChanges;
    if (!ParseTypeChangeList(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, TypeChanges))
    {
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("解析类型变更列表失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 解析类型迁移信息 */
    TArray<FIrpSerializedTypeMigration> TypeMigrations;
    TArray<FIrpSerializedFieldMigration> FieldMigrations;
    if (!ParseTypeMigrationInfo(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, TypeMigrations, FieldMigrations))
    {
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("解析类型迁移信息失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 保存类型变更信息到补丁 */
    Patch.TypeChanges = TypeChanges;
    Patch.TypeMigrations = TypeMigrations;
    Patch.FieldMigrations = FieldMigrations;

    /* 应用类型变更 */
    if (!ApplyTypeChanges(Patch, TypeChanges, TypeMigrations, FieldMigrations))
    {
        /* 类型变更失败，回滚所有变更 */
        RollbackTypeChanges(Patch);
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中动态分配的对象，避免内存泄漏
         *  与 UnloadPatch 保持一致的释放逻辑 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("应用类型变更失败");
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 存入已加载补丁映射 */
    LoadedPatches.Add(PatchName, MoveTemp(Patch));

    return EIrPatchLoadResult::Success;
}

bool FIrPatchLoader::UnloadPatch(const FString& PatchName)
{
    FIrScopeLock Lock(LoaderLock);

    FIrLoadedPatch* Patch = LoadedPatches.Find(PatchName);
    if (!Patch || !Patch->bIsLoaded)
    {
        LastError = FString::Printf(TEXT("补丁未加载: %s"), *PatchName);
        return false;
    }

    /* 回滚类型变更 */
    RollbackTypeChanges(*Patch);

    /* 回滚方法变更 */
    RollbackMethodChanges(*Patch);

    /* 释放补丁元数据 */
    if (Patch->PatchMetadata)
    {
        /* 架构师审查 P1 修复：释放元数据中动态分配的对象，避免内存泄漏
         *  TypeDefs/MethodDefs/FieldDefs 中的对象都是通过 new 创建的，
         *  所有权属于 MetadataContext，需要在 delete 之前释放
         *  AddedTypes/AddedMethods 已在 RollbackTypeChanges/RollbackMethodChanges 中从注册表移除，
         *  ModifiedMethods 对应的新对象从未被注册，delete 是安全的 */
        ReleasePatchMetadataObjects(Patch->PatchMetadata);
        delete Patch->PatchMetadata;
        Patch->PatchMetadata = nullptr;
    }

    /* 释放原始数据 */
    Patch->RawData.Empty();
    Patch->bIsLoaded = false;

    /* 从映射中移除 */
    LoadedPatches.Remove(PatchName);

    return true;
}

bool FIrPatchLoader::IsPatchLoaded(const FString& PatchName) const
{
    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchName);
    return Patch != nullptr && Patch->bIsLoaded;
}

TArray<FString> FIrPatchLoader::GetLoadedPatches() const
{
    TArray<FString> Names;
    LoadedPatches.GetKeys(Names);
    return Names;
}

void FIrPatchLoader::ReleasePatchMetadataObjects(FIrMetadataContext* MetadataContext)
{
    /* 架构师审查 P1 修复：统一释放元数据上下文中动态分配的对象
     *  FIrMetadataContext 无显式析构函数，TypeDefs/MethodDefs/FieldDefs 中的对象
     *  都是通过 new 创建的，需要在 delete MetadataContext 之前手动释放
     *  此函数用于所有释放 PatchMetadata 的路径，避免内存泄漏和代码重复 */
    if (!MetadataContext)
    {
        return;
    }

    for (FIrTypeDef* TypeDef : MetadataContext->TypeDefs)
    {
        if (TypeDef)
        {
            delete TypeDef;
        }
    }
    for (FIrMethodDef* MethodDef : MetadataContext->MethodDefs)
    {
        if (MethodDef)
        {
            delete MethodDef;
        }
    }
    for (FIrFieldDef* FieldDef : MetadataContext->FieldDefs)
    {
        if (FieldDef)
        {
            delete FieldDef;
        }
    }
    MetadataContext->TypeDefs.Empty();
    MetadataContext->MethodDefs.Empty();
    MetadataContext->FieldDefs.Empty();
}

TArray<FIrMethodDef*> FIrPatchLoader::GetPatchChangedMethods(const FString& PatchName) const
{
    TArray<FIrMethodDef*> ChangedMethods;

    /* 架构师审查 Min-4 修复：const 方法加锁保护共享数据
     *  原实现未持锁访问 LoadedPatches，存在竞态风险
     *  修复方案：持 LoaderLock 保护对 LoadedPatches 的访问
     *  架构师审查第二轮建议：LoaderLock 已声明为 mutable，无需 const_cast */
    FIrScopeLock Lock(LoaderLock);

    /* 修复 P0-1：提供获取补丁中变更方法列表的接口
     *  用于补丁加载后通知 DHE 引擎更新执行模式缓存
     *  修复 M-1：原实现遍历 OriginalIrCodePtrBackup，但该 Map 同时包含 Modified 和 Deleted 方法
     *  Deleted 方法的 IrCode 已被清空，切换到 Interpreter 没有意义
     *  修复方案：使用 ModifiedMethods 字段精确区分，只返回 Modified + Added 方法 */
    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchName);
    if (!Patch || !Patch->bIsLoaded)
    {
        return ChangedMethods;
    }

    /* 收集被修改的方法（Modified） */
    for (FIrMethodDef* ModifiedMethod : Patch->ModifiedMethods)
    {
        if (ModifiedMethod)
        {
            ChangedMethods.Add(ModifiedMethod);
        }
    }

    /* 收集新增的方法（Added） */
    for (FIrMethodDef* AddedMethod : Patch->AddedMethods)
    {
        if (AddedMethod)
        {
            ChangedMethods.Add(AddedMethod);
        }
    }

    return ChangedMethods;
}

TArray<FIrMethodDef*> FIrPatchLoader::GetPatchRestoredMethods(const FString& PatchName) const
{
    TArray<FIrMethodDef*> RestoredMethods;

    /* 架构师审查 Min-4 修复：const 方法加锁保护共享数据
     *  原实现未持锁访问 LoadedPatches，存在竞态风险
     *  修复方案：持 LoaderLock 保护对 LoadedPatches 的访问
     *  架构师审查第二轮建议：LoaderLock 已声明为 mutable，无需 const_cast */
    FIrScopeLock Lock(LoaderLock);

    /* 修复 P0-1：提供获取补丁回滚后恢复的方法列表的接口
     *  用于补丁卸载后通知 DHE 引擎更新执行模式缓存
     *  补丁卸载时，Modified 方法恢复为原始状态（可能从 Interpreter 回到 AOT）
     *  Added 方法被移除（不包含在恢复列表中）
     *  Deleted 方法被恢复（包含在恢复列表中）
     *  修复 M-2：原实现遍历 OriginalIrCodePtrBackup，但该 Map 同时包含 Modified 和 Deleted
     *  虽然结果正确（Modified + Deleted），但使用 ModifiedMethods 更清晰，避免依赖 Map 键
     *  修复方案：使用 ModifiedMethods + DeletedMethods 精确返回恢复的方法列表 */
    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchName);
    if (!Patch)
    {
        /* 补丁已被卸载，无法获取恢复列表
         *  调用方应在卸载前获取变更方法列表 */
        return RestoredMethods;
    }

    /* 收集被修改的方法（Modified，回滚后恢复为原始状态） */
    for (FIrMethodDef* ModifiedMethod : Patch->ModifiedMethods)
    {
        if (ModifiedMethod)
        {
            RestoredMethods.Add(ModifiedMethod);
        }
    }

    /* 收集被删除的方法（Deleted，回滚后恢复） */
    for (FIrMethodDef* DeletedMethod : Patch->DeletedMethods)
    {
        if (DeletedMethod)
        {
            RestoredMethods.Add(DeletedMethod);
        }
    }

    return RestoredMethods;
}

TArray<FIrMethodDef*> FIrPatchLoader::GetPatchRemovedMethods(const FString& PatchName) const
{
    TArray<FIrMethodDef*> RemovedMethods;

    /* 架构师审查 Min-4 修复：const 方法加锁保护共享数据
     *  原实现未持锁访问 LoadedPatches，存在竞态风险
     *  修复方案：持 LoaderLock 保护对 LoadedPatches 的访问
     *  架构师审查第二轮建议：LoaderLock 已声明为 mutable，无需 const_cast */
    FIrScopeLock Lock(LoaderLock);

    /* 修复 P0-2：获取补丁中新增的方法列表
     *  这些方法在回滚后会被移除（从方法注册表注销、从类型方法列表移除）
     *  需要通知 DHE 引擎清除缓存，避免 MethodExecModes 中残留已移除方法的指针
     *  导致悬空引用或访问已释放内存 */
    const FIrLoadedPatch* Patch = LoadedPatches.Find(PatchName);
    if (!Patch)
    {
        /* 补丁已被卸载，无法获取移除列表
         *  调用方应在卸载前获取变更方法列表 */
        return RemovedMethods;
    }

    /* 收集新增的方法（Added，回滚后被移除） */
    for (FIrMethodDef* AddedMethod : Patch->AddedMethods)
    {
        if (AddedMethod)
        {
            RemovedMethods.Add(AddedMethod);
        }
    }

    return RemovedMethods;
}

FString FIrPatchLoader::GetLastError() const
{
    return LastError;
}

bool FIrPatchLoader::ParsePatchHeader(const uint8* Data, int32_t Size, FIrPatchDllHeader& OutHeader)
{
    if (!Data || Size < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁数据无效或过小");
        return false;
    }

    /* 读取补丁头 */
    FMemory::Memcpy(&OutHeader, Data, sizeof(FIrPatchDllHeader));

    return true;
}

bool FIrPatchLoader::ParseMethodChangeList(const uint8* Data, const FIrPatchDllHeader& Header,
                                             const TArray<FString>& StringTable, TArray<FIrMethodChangeEntry>& OutChanges)
{
    OutChanges.Empty();

    if (Header.MethodChangeCount == 0 || Header.MethodChangeListSize == 0)
    {
        /* 无方法变更 */
        return true;
    }

    if (!Data || Header.MethodChangeListOffset + Header.MethodChangeListSize > Header.TotalSize)
    {
        LastError = TEXT("方法变更列表偏移或大小无效");
        return false;
    }

    /* 读取方法变更条目 */
    const uint8* ChangeListPtr = Data + Header.MethodChangeListOffset;
    int32_t Offset = 0;

    for (uint32_t i = 0; i < Header.MethodChangeCount; ++i)
    {
        if (Offset + static_cast<int32>(sizeof(FIrMethodChangeEntry)) > static_cast<int32>(Header.MethodChangeListSize))
        {
            LastError = TEXT("方法变更列表数据截断");
            return false;
        }

        FIrMethodChangeEntry Entry;
        FMemory::Memcpy(&Entry, ChangeListPtr + Offset, sizeof(FIrMethodChangeEntry));
        Offset += sizeof(FIrMethodChangeEntry);

        OutChanges.Add(Entry);
    }

    return true;
}

bool FIrPatchLoader::ApplyMethodChanges(FIrLoadedPatch& Patch, const TArray<FIrMethodChangeEntry>& ChangeEntries)
{
    /* 修复 P0-3：STW 机制 - 持有写锁替换 IR 代码
     *  解释器在 Execute 方法中持有读锁，会等待写锁释放
     *  确保 IR 代码替换期间没有线程在执行旧代码
     *  使用 FIrConditionalWriteScopeLock RAII 自动管理写锁生命周期
     *  当 StwRwLock 为 nullptr 时跳过加锁（向后兼容未初始化场景）
     *
     *  Phase 6：Safepoint 机制优化
     *  当 SafepointManagerPtr 有效时，使用 Safepoint 机制替代粗粒度读写锁
     *  调用 RequestSafepoint 等待所有解释器线程进入 safepoint，
     *  执行 IR 代码替换后调用 LeaveSafepoint 唤醒所有线程
     *  此方案减少了长时间方法对补丁加载的阻塞，提升 STW 响应速度 */
    bool bUseSafepoint = (SafepointManagerPtr != nullptr);
    bool bSafepointAcquired = false;
    if (bUseSafepoint)
    {
        /* 请求所有解释器线程进入 safepoint，超时 5 秒 */
        bSafepointAcquired = SafepointManagerPtr->RequestSafepoint(5000);
        if (!bSafepointAcquired)
        {
            /* Safepoint 请求超时，回退到读写锁机制 */
            bUseSafepoint = false;
        }
    }

    /* 当未使用 Safepoint 机制时，回退到读写锁机制 */
    FIrConditionalWriteScopeLock StwWriteLock(bUseSafepoint ? nullptr : StwRwLock);

    /* RAII 守卫：确保方法退出时调用 LeaveSafepoint 唤醒所有阻塞线程
     *  即使 ApplyMethodModified/Added/Deleted 失败提前返回，也必须唤醒阻塞线程
     *  否则解释器线程会永久阻塞在 safepoint，导致死锁 */
    struct FSafepointLeaveGuard
    {
        FIrSafepointManager* Manager;
        bool bShouldLeave;
        ~FSafepointLeaveGuard()
        {
            if (Manager && bShouldLeave)
            {
                Manager->LeaveSafepoint();
            }
        }
    } SafepointLeaveGuard{ SafepointManagerPtr, bSafepointAcquired };

    for (const FIrMethodChangeEntry& Change : ChangeEntries)
    {
        /* 获取方法名和声明类型名 */
        FString MethodName = Patch.PatchMetadata->GetString(Change.MethodNameStringRef);
        FString DeclaringTypeName = Patch.PatchMetadata->GetString(Change.DeclaringTypeStringRef);

        if (MethodName.IsEmpty())
        {
            LastError = FString::Printf(TEXT("方法变更条目 %d: 方法名为空"), Change.MethodDefIndex);
            return false;
        }

        switch (Change.ChangeType)
        {
        case EIrMethodChangeType::Modified:
        {
            /* 方法修改：替换 IR 代码 */
            FIrMethodDef* NewMethodDef = nullptr;
            if (Change.MethodDefIndex >= 0 && Change.MethodDefIndex < Patch.PatchMetadata->MethodDefs.Num())
            {
                NewMethodDef = Patch.PatchMetadata->MethodDefs[Change.MethodDefIndex];
            }

            if (!NewMethodDef)
            {
                LastError = FString::Printf(TEXT("方法修改: 补丁方法定义未找到 (%s)"), *MethodName);
                return false;
            }

            if (!ApplyMethodModified(Patch, Change, NewMethodDef))
            {
                return false;
            }
            break;
        }

        case EIrMethodChangeType::Added:
        {
            /* 方法新增：创建新方法定义并注册 */
            FIrMethodDef* NewMethodDef = nullptr;
            if (Change.MethodDefIndex >= 0 && Change.MethodDefIndex < Patch.PatchMetadata->MethodDefs.Num())
            {
                NewMethodDef = Patch.PatchMetadata->MethodDefs[Change.MethodDefIndex];
            }

            if (!NewMethodDef)
            {
                LastError = FString::Printf(TEXT("方法新增: 补丁方法定义未找到 (%s)"), *MethodName);
                return false;
            }

            if (!ApplyMethodAdded(Patch, Change, NewMethodDef))
            {
                return false;
            }
            break;
        }

        case EIrMethodChangeType::Deleted:
        {
            /* 方法删除：标记为已删除 */
            if (!ApplyMethodDeleted(Patch, Change))
            {
                return false;
            }
            break;
        }

        case EIrMethodChangeType::None:
        default:
            /* 无变更，跳过 */
            break;
        }
    }

    return true;
}

bool FIrPatchLoader::ApplyMethodModified(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry, FIrMethodDef* NewMethodDef)
{
    if (!NewMethodDef)
    {
        return false;
    }

    FString MethodName = Patch.PatchMetadata->GetString(ChangeEntry.MethodNameStringRef);
    FString DeclaringTypeName = Patch.PatchMetadata->GetString(ChangeEntry.DeclaringTypeStringRef);

    /* 在方法注册表中查找原始方法 */
    FIrMethodDef* OriginalMethod = nullptr;
    if (MethodRegistry)
    {
        OriginalMethod = MethodRegistry->FindByName(MethodName);
    }

    if (!OriginalMethod)
    {
        LastError = FString::Printf(TEXT("方法修改: 基线方法未找到 (%s)"), *MethodName);
        return false;
    }

    /* 备份原始方法的 IR 代码信息（用于回滚） */
    if (OriginalMethod->IrCode && OriginalMethod->IrCodeSize > 0)
    {
        TArray<uint8> CodeBackup;
        CodeBackup.SetNumUninitialized(OriginalMethod->IrCodeSize);
        FMemory::Memcpy(CodeBackup.GetData(), OriginalMethod->IrCode, OriginalMethod->IrCodeSize);
        Patch.OriginalIrCodeBackup.Add(OriginalMethod, MoveTemp(CodeBackup));
    }
    Patch.OriginalIrCodePtrBackup.Add(OriginalMethod, OriginalMethod->IrCode);
    Patch.OriginalIrCodeSizeBackup.Add(OriginalMethod, OriginalMethod->IrCodeSize);
    Patch.OriginalIsHotUpdateBackup.Add(OriginalMethod, OriginalMethod->bIsHotUpdate);

    /* 修复 M-1/M-2：记录被修改的方法到 ModifiedMethods
     *  OriginalIrCodePtrBackup 同时包含 Modified 和 Deleted 方法，无法区分
     *  新增 ModifiedMethods 字段仅记录 Modified 方法，用于 GetPatchChangedMethods 精确区分 */
    Patch.ModifiedMethods.Add(OriginalMethod);

    /* 替换 IR 代码指针和大小 */
    OriginalMethod->IrCode = NewMethodDef->IrCode;
    OriginalMethod->IrCodeSize = NewMethodDef->IrCodeSize;

    /* 更新其他方法属性 */
    OriginalMethod->LocalCount = NewMethodDef->LocalCount;
    OriginalMethod->RegCount = NewMethodDef->RegCount;
    OriginalMethod->ParamCount = NewMethodDef->ParamCount;
    OriginalMethod->ExHandlers = NewMethodDef->ExHandlers;
    OriginalMethod->ParamTypes = NewMethodDef->ParamTypes;
    OriginalMethod->LocalTypes = NewMethodDef->LocalTypes;
    OriginalMethod->ReturnType = NewMethodDef->ReturnType;
    OriginalMethod->Flags = NewMethodDef->Flags;

    /* 标记为热更新方法（补丁方法通过解释器执行） */
    OriginalMethod->bIsHotUpdate = true;

    /* 更新虚函数表 */
    UpdateVTable(OriginalMethod);

    /* 记录变更到补丁栈 */
    if (PatchStackPtr && Patch.PatchVersion > 0)
    {
        /* 备份原始 IR 代码数据用于补丁栈记录 */
        TArray<uint8> StackIrBackup;
        if (OriginalMethod->IrCode && OriginalMethod->IrCodeSize > 0)
        {
            /* 注意：此时 IrCode 已被替换，使用之前备份的数据 */
            TArray<uint8>* ExistingBackup = Patch.OriginalIrCodeBackup.Find(OriginalMethod);
            if (ExistingBackup)
            {
                StackIrBackup = *ExistingBackup;
            }
        }
        PatchStackPtr->RecordMethodChange(Patch.PatchVersion, MethodName,
            MoveTemp(StackIrBackup), OriginalMethod->IrCode,
            OriginalMethod->IrCodeSize, OriginalMethod->bIsHotUpdate,
            OriginalMethod->Flags);
    }

    return true;
}

bool FIrPatchLoader::ApplyMethodAdded(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry, FIrMethodDef* NewMethodDef)
{
    if (!NewMethodDef)
    {
        return false;
    }

    FString MethodName = Patch.PatchMetadata->GetString(ChangeEntry.MethodNameStringRef);
    FString DeclaringTypeName = Patch.PatchMetadata->GetString(ChangeEntry.DeclaringTypeStringRef);

    /* 检查方法是否已存在 */
    if (MethodRegistry && MethodRegistry->FindByName(MethodName))
    {
        LastError = FString::Printf(TEXT("方法新增: 方法已存在 (%s)"), *MethodName);
        return false;
    }

    /* 查找声明类型 */
    FIrTypeDef* DeclaringType = nullptr;
    if (TypeRegistry)
    {
        DeclaringType = TypeRegistry->FindByName(DeclaringTypeName);
    }

    if (!DeclaringType)
    {
        LastError = FString::Printf(TEXT("方法新增: 声明类型未找到 (%s)"), *DeclaringTypeName);
        return false;
    }

    /* 设置新方法的声明类型 */
    NewMethodDef->DeclaringType = DeclaringType;
    NewMethodDef->bIsHotUpdate = true;

    /* 注册新方法到方法注册表 */
    if (MethodRegistry)
    {
        MethodRegistry->RegisterMethod(NewMethodDef);
    }

    /* 将新方法添加到声明类型的方法列表 */
    DeclaringType->Methods.Add(NewMethodDef);

    /* 如果是虚方法，需要更新虚函数表 */
    if (NewMethodDef->bIsVirtual)
    {
        UpdateVTable(NewMethodDef);

        /* 重新构建虚函数表 */
        if (VTableManager)
        {
            VTableManager->BuildVTable(DeclaringType);
        }
    }

    /* 记录新增方法（用于回滚时移除） */
    Patch.AddedMethods.Add(NewMethodDef);

    /* 记录新增方法到补丁栈 */
    if (PatchStackPtr && Patch.PatchVersion > 0)
    {
        PatchStackPtr->RecordAddedMethod(Patch.PatchVersion, MethodName);
    }

    return true;
}

bool FIrPatchLoader::ApplyMethodDeleted(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry)
{
    FString MethodName = Patch.PatchMetadata->GetString(ChangeEntry.MethodNameStringRef);

    /* 在方法注册表中查找方法 */
    FIrMethodDef* TargetMethod = nullptr;
    if (MethodRegistry)
    {
        TargetMethod = MethodRegistry->FindByName(MethodName);
    }

    if (!TargetMethod)
    {
        LastError = FString::Printf(TEXT("方法删除: 基线方法未找到 (%s)"), *MethodName);
        return false;
    }

    /* 备份原始方法信息（用于回滚） */
    if (TargetMethod->IrCode && TargetMethod->IrCodeSize > 0)
    {
        TArray<uint8> CodeBackup;
        CodeBackup.SetNumUninitialized(TargetMethod->IrCodeSize);
        FMemory::Memcpy(CodeBackup.GetData(), TargetMethod->IrCode, TargetMethod->IrCodeSize);
        Patch.OriginalIrCodeBackup.Add(TargetMethod, MoveTemp(CodeBackup));
    }
    Patch.OriginalIrCodePtrBackup.Add(TargetMethod, TargetMethod->IrCode);
    Patch.OriginalIrCodeSizeBackup.Add(TargetMethod, TargetMethod->IrCodeSize);
    Patch.OriginalIsHotUpdateBackup.Add(TargetMethod, TargetMethod->bIsHotUpdate);

    /* 将方法标记为已删除：清空 IR 代码，设置特殊标记 */
    TargetMethod->IrCode = nullptr;
    TargetMethod->IrCodeSize = 0;
    TargetMethod->bIsHotUpdate = false;

    /* 使用 Flags 高位标记方法已删除 */
    const uint16_t METHOD_FLAG_DELETED = 0x8000;
    TargetMethod->Flags |= METHOD_FLAG_DELETED;

    /* 记录被删除的方法（用于回滚恢复） */
    Patch.DeletedMethods.Add(TargetMethod);

    /* 记录删除方法到补丁栈 */
    if (PatchStackPtr && Patch.PatchVersion > 0)
    {
        PatchStackPtr->RecordDeletedMethod(Patch.PatchVersion, MethodName);
    }

    /* 更新虚函数表 */
    UpdateVTable(TargetMethod);

    return true;
}

void FIrPatchLoader::UpdateVTable(FIrMethodDef* Method)
{
    if (!Method || !Method->DeclaringType)
    {
        return;
    }

    FIrVTable& VTable = Method->DeclaringType->VTable;

    /* 查找方法在虚表中的槽位 */
    int32_t SlotIndex = VTable.FindSlot(Method->Name);
    if (SlotIndex >= 0 && SlotIndex < VTable.Slots.Num())
    {
        FIrVTableSlot& Slot = VTable.Slots[SlotIndex];
        Slot.Method = Method;

        if (Method->bIsHotUpdate && Method->IrCode)
        {
            /* 热更新方法：指向新的 IR 代码 */
            Slot.Impl.IrCode = Method->IrCode;
            Slot.bIsHotUpdate = true;
        }
        else
        {
            /* AOT 方法或已删除方法：标记为非热更新 */
            Slot.bIsHotUpdate = false;
        }
    }
    else if (Method->bIsVirtual && Method->Slot >= 0)
    {
        /* 通过 Slot 索引查找 */
        if (Method->Slot < VTable.Slots.Num())
        {
            FIrVTableSlot& Slot = VTable.Slots[Method->Slot];
            Slot.Method = Method;

            if (Method->bIsHotUpdate && Method->IrCode)
            {
                Slot.Impl.IrCode = Method->IrCode;
                Slot.bIsHotUpdate = true;
            }
            else
            {
                Slot.bIsHotUpdate = false;
            }
        }
    }
}

void FIrPatchLoader::RollbackMethodChanges(FIrLoadedPatch& Patch)
{
    /* 修复 P0-3：STW 机制 - 持有写锁回滚 IR 代码
     *  解释器在 Execute 方法中持有读锁，会等待写锁释放
     *  确保 IR 代码回滚期间没有线程在执行旧代码
     *  使用 FIrConditionalWriteScopeLock RAII 自动管理写锁生命周期
     *
     *  Phase 6：Safepoint 机制优化
     *  当 SafepointManagerPtr 有效时，使用 Safepoint 机制替代粗粒度读写锁
     *  调用 RequestSafepoint 等待所有解释器线程进入 safepoint，
     *  执行 IR 代码回滚后调用 LeaveSafepoint 唤醒所有线程 */
    bool bUseSafepoint = (SafepointManagerPtr != nullptr);
    bool bSafepointAcquired = false;
    if (bUseSafepoint)
    {
        /* 请求所有解释器线程进入 safepoint，超时 5 秒 */
        bSafepointAcquired = SafepointManagerPtr->RequestSafepoint(5000);
        if (!bSafepointAcquired)
        {
            /* Safepoint 请求超时，回退到读写锁机制 */
            bUseSafepoint = false;
        }
    }

    /* 当未使用 Safepoint 机制时，回退到读写锁机制 */
    FIrConditionalWriteScopeLock StwWriteLock(bUseSafepoint ? nullptr : StwRwLock);

    /* RAII 守卫：确保方法退出时调用 LeaveSafepoint 唤醒所有阻塞线程 */
    struct FSafepointLeaveGuard
    {
        FIrSafepointManager* Manager;
        bool bShouldLeave;
        ~FSafepointLeaveGuard()
        {
            if (Manager && bShouldLeave)
            {
                Manager->LeaveSafepoint();
            }
        }
    } SafepointLeaveGuard{ SafepointManagerPtr, bSafepointAcquired };

    /* 回滚被修改的方法：恢复原始 IR 代码 */
    for (auto& Pair : Patch.OriginalIrCodePtrBackup)
    {
        FIrMethodDef* Method = Pair.Key;
        uint8* OriginalIrCode = Pair.Value;

        if (Method)
        {
            /* 恢复 IR 代码指针 */
            Method->IrCode = OriginalIrCode;

            /* 恢复 IR 代码大小 */
            uint32_t* OriginalSize = Patch.OriginalIrCodeSizeBackup.Find(Method);
            if (OriginalSize)
            {
                Method->IrCodeSize = *OriginalSize;
            }

            /* 恢复 bIsHotUpdate 标记 */
            bool* OriginalIsHotUpdate = Patch.OriginalIsHotUpdateBackup.Find(Method);
            if (OriginalIsHotUpdate)
            {
                Method->bIsHotUpdate = *OriginalIsHotUpdate;
            }

            /* 清除删除标记 */
            const uint16_t METHOD_FLAG_DELETED = 0x8000;
            Method->Flags &= ~METHOD_FLAG_DELETED;

            /* 更新虚函数表 */
            UpdateVTable(Method);
        }
    }

    /* 移除新增的方法 */
    for (FIrMethodDef* AddedMethod : Patch.AddedMethods)
    {
        if (AddedMethod)
        {
            /* 从方法注册表注销 */
            if (MethodRegistry)
            {
                MethodRegistry->UnregisterMethod(AddedMethod->Name);
            }

            /* 从声明类型的方法列表中移除 */
            if (AddedMethod->DeclaringType)
            {
                AddedMethod->DeclaringType->Methods.Remove(AddedMethod);

                /* 重新构建虚函数表 */
                if (VTableManager)
                {
                    VTableManager->BuildVTable(AddedMethod->DeclaringType);
                }
            }
        }
    }

    /* 清空备份数据 */
    Patch.OriginalIrCodeBackup.Empty();
    Patch.OriginalIrCodePtrBackup.Empty();
    Patch.OriginalIrCodeSizeBackup.Empty();
    Patch.OriginalIsHotUpdateBackup.Empty();
    Patch.ModifiedMethods.Empty();
    Patch.DeletedMethods.Empty();
    Patch.AddedMethods.Empty();
}

EIrPatchLoadResult FIrPatchLoader::LoadPatch(const FString& PatchPath, uint64_t InBasePatchVersion)
{
    FIrScopeLock Lock(LoaderLock);

    /* 检查文件是否存在 */
    if (!FPaths::FileExists(PatchPath))
    {
        LastError = FString::Printf(TEXT("补丁文件不存在: %s"), *PatchPath);
        return EIrPatchLoadResult::FileNotFound;
    }

    /* 从路径提取补丁名 */
    FString PatchName = FPaths::GetBaseFilename(PatchPath);

    /* 检查是否已加载 */
    if (IsPatchLoaded(PatchName))
    {
        LastError = FString::Printf(TEXT("补丁已加载: %s"), *PatchName);
        return EIrPatchLoadResult::AlreadyLoaded;
    }

    /* 读取补丁文件到内存 */
    TArray<uint8> RawData;
    if (!FFileHelper::LoadFileToArray(RawData, *PatchPath))
    {
        LastError = FString::Printf(TEXT("读取补丁文件失败: %s"), *PatchPath);
        return EIrPatchLoadResult::FileNotFound;
    }

    /* 检测是否为压缩格式，如果是则先解压 */
    if (FIrPatchCompressor::IsCompressed(RawData.GetData(), RawData.Num()))
    {
        TArray<uint8> DecompressedData;
        if (!FIrPatchCompressor::Decompress(RawData.GetData(), RawData.Num(), 0, DecompressedData))
        {
            LastError = TEXT("压缩补丁解压失败");
            return EIrPatchLoadResult::InvalidFormat;
        }
        RawData = MoveTemp(DecompressedData);
    }

    if (RawData.Num() < static_cast<int32>(sizeof(FIrPatchDllHeader)))
    {
        LastError = TEXT("补丁文件过小，无法包含有效头");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 解析补丁 DLL 文件头 */
    FIrPatchDllHeader PatchHeader;
    if (!ParsePatchHeader(RawData.GetData(), RawData.Num(), PatchHeader))
    {
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 校验魔数 */
    if (PatchHeader.Magic != IR2CPP_PATCH_DLL_MAGIC)
    {
        LastError = TEXT("补丁文件魔数不匹配");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 校验版本 */
    if (PatchHeader.Version != IR2CPP_PATCH_DLL_VERSION)
    {
        LastError = FString::Printf(TEXT("补丁版本不匹配: 期望 %d, 实际 %d"),
            IR2CPP_PATCH_DLL_VERSION, PatchHeader.Version);
        return EIrPatchLoadResult::VersionMismatch;
    }

    /* 校验基线版本哈希 */
    if (CurrentBaselineHash != 0 && PatchHeader.BaselineHash != CurrentBaselineHash)
    {
        LastError = FString::Printf(TEXT("基线版本不匹配: 期望 0x%016llX, 实际 0x%016llX"),
            CurrentBaselineHash, PatchHeader.BaselineHash);
        return EIrPatchLoadResult::BaselineMismatch;
    }

    /* 校验基补丁版本号 */
    if (PatchHeader.BasePatchVersion != InBasePatchVersion)
    {
        LastError = FString::Printf(TEXT("基补丁版本不匹配: 期望 %llu, 实际 %llu"),
            InBasePatchVersion, PatchHeader.BasePatchVersion);
        return EIrPatchLoadResult::BaselineMismatch;
    }

    /* 解析补丁元数据 */
    FIrMetadataContext* PatchMetadata = new FIrMetadataContext();
    if (MetadataLoader)
    {
        EIrMetadataLoadResult LoadResult = MetadataLoader->LoadFromMemory(
            RawData.GetData(), RawData.Num(), *PatchMetadata);

        if (LoadResult != EIrMetadataLoadResult::Success)
        {
            /* 架构师审查 P1 修复：释放元数据中可能已分配的对象，避免内存泄漏
             *  LoadFromMemory 失败前可能已部分填充 TypeDefs/MethodDefs/FieldDefs */
            ReleasePatchMetadataObjects(PatchMetadata);
            delete PatchMetadata;
            LastError = TEXT("解析补丁元数据失败");
            return EIrPatchLoadResult::InvalidFormat;
        }
    }

    /* 解析方法变更列表 */
    TArray<FIrMethodChangeEntry> MethodChanges;
    if (!ParseMethodChangeList(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, MethodChanges))
    {
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(PatchMetadata);
        delete PatchMetadata;
        LastError = TEXT("解析方法变更列表失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 构建已加载补丁信息 */
    FIrLoadedPatch Patch;
    Patch.PatchName = PatchName;
    Patch.PatchPath = PatchPath;
    Patch.RawData = MoveTemp(RawData);
    Patch.PatchMetadata = PatchMetadata;
    Patch.MethodChanges = MethodChanges;
    Patch.BaselineHash = PatchHeader.BaselineHash;
    Patch.PatchVersion = PatchHeader.BasePatchVersion > 0 ? PatchHeader.BasePatchVersion + 1 : 1;
    Patch.BasePatchVersion = InBasePatchVersion;
    Patch.bIsLoaded = true;

    /* 应用方法变更 */
    if (!ApplyMethodChanges(Patch, MethodChanges))
    {
        /* 应用失败，回滚 */
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("应用方法变更失败");
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 解析类型变更列表 */
    TArray<FIrTypeChangeEntry> TypeChanges;
    if (!ParseTypeChangeList(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, TypeChanges))
    {
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("解析类型变更列表失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 解析类型迁移信息 */
    TArray<FIrpSerializedTypeMigration> TypeMigrations;
    TArray<FIrpSerializedFieldMigration> FieldMigrations;
    if (!ParseTypeMigrationInfo(RawData.GetData(), PatchHeader, PatchMetadata->StringTable, TypeMigrations, FieldMigrations))
    {
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中已分配的对象，避免内存泄漏 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("解析类型迁移信息失败");
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 保存类型变更信息到补丁 */
    Patch.TypeChanges = TypeChanges;
    Patch.TypeMigrations = TypeMigrations;
    Patch.FieldMigrations = FieldMigrations;

    /* 应用类型变更 */
    if (!ApplyTypeChanges(Patch, TypeChanges, TypeMigrations, FieldMigrations))
    {
        /* 类型变更失败，回滚所有变更 */
        RollbackTypeChanges(Patch);
        RollbackMethodChanges(Patch);
        /* 架构师审查 P1 修复：释放元数据中动态分配的对象，避免内存泄漏
         *  与 UnloadPatch 保持一致的释放逻辑 */
        ReleasePatchMetadataObjects(Patch.PatchMetadata);
        delete Patch.PatchMetadata;
        Patch.PatchMetadata = nullptr;
        LastError = TEXT("应用类型变更失败");
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 存入已加载补丁映射 */
    LoadedPatches.Add(PatchName, MoveTemp(Patch));

    return EIrPatchLoadResult::Success;
}

bool FIrPatchLoader::UnloadPatchByVersion(uint64_t PatchVersion)
{
    FIrScopeLock Lock(LoaderLock);

    /* 遍历查找指定版本的补丁 */
    for (auto& Pair : LoadedPatches)
    {
        if (Pair.Value.PatchVersion == PatchVersion && Pair.Value.bIsLoaded)
        {
            /* 找到匹配的补丁，执行卸载 */
            FString PatchName = Pair.Key;

            /* 修复 P1-3：补充类型变更回滚
             *  原实现仅回滚方法变更，遗漏类型变更回滚
             *  导致类型布局变更（字段增删、Size 变化）不会回滚，
             *  类型定义与实际对象内存布局不一致，字段访问越界
             *  回滚顺序应与 UnloadPatch 一致：先类型后方法 */
            RollbackTypeChanges(Pair.Value);

            /* 回滚方法变更 */
            RollbackMethodChanges(Pair.Value);

            /* 释放补丁元数据 */
            if (Pair.Value.PatchMetadata)
            {
                /* 架构师审查 P1 修复：释放元数据中动态分配的对象，避免内存泄漏
                 *  与 UnloadPatch 保持一致的释放逻辑 */
                ReleasePatchMetadataObjects(Pair.Value.PatchMetadata);
                delete Pair.Value.PatchMetadata;
                Pair.Value.PatchMetadata = nullptr;
            }

            /* 释放原始数据 */
            Pair.Value.RawData.Empty();
            Pair.Value.bIsLoaded = false;

            /* 从映射中移除 */
            LoadedPatches.Remove(PatchName);
            return true;
        }
    }

    LastError = FString::Printf(TEXT("补丁版本未找到: %llu"), PatchVersion);
    return false;
}

int32_t FIrPatchLoader::GetLoadedPatchCount() const
{
    return LoadedPatches.Num();
}

uint64_t FIrPatchLoader::GetPatchVersion(int32_t Index) const
{
    if (Index < 0)
    {
        return 0;
    }

    int32_t CurrentIndex = 0;
    for (const auto& Pair : LoadedPatches)
    {
        if (CurrentIndex == Index)
        {
            return Pair.Value.PatchVersion;
        }
        ++CurrentIndex;
    }

    return 0;
}

void FIrPatchLoader::SetPatchStack(FIrPatchStack* InPatchStack)
{
    PatchStackPtr = InPatchStack;
}

bool FIrPatchLoader::RollbackChangesByVersion(uint64_t PatchVersion)
{
    FIrScopeLock Lock(LoaderLock);

    /* 遍历查找指定版本的补丁 */
    for (auto& Pair : LoadedPatches)
    {
        if (Pair.Value.PatchVersion == PatchVersion && Pair.Value.bIsLoaded)
        {
            /* 修复 M-7：补充类型变更回滚
             *  原实现仅回滚方法变更，遗漏类型变更回滚
             *  与 UnloadPatchByVersion 的修复保持一致，回滚顺序应与 UnloadPatch 一致：先类型后方法
             *  不回滚类型变更会导致类型布局变更（字段增删、Size 变化）不恢复，
             *  类型定义与实际对象内存布局不一致，字段访问越界 */
            RollbackTypeChanges(Pair.Value);

            /* 回滚方法变更 */
            RollbackMethodChanges(Pair.Value);
            return true;
        }
    }

    LastError = FString::Printf(TEXT("补丁版本未找到: %llu"), PatchVersion);
    return false;
}

bool FIrPatchLoader::ParseTypeChangeList(const uint8* Data, const FIrPatchDllHeader& Header,
                                           const TArray<FString>& StringTable, TArray<FIrTypeChangeEntry>& OutTypeChanges)
{
    OutTypeChanges.Empty();

    if (Header.TypeChangeCount == 0 || Header.TypeChangeListSize == 0)
    {
        /* 无类型变更 */
        return true;
    }

    if (!Data || Header.TypeChangeListOffset + Header.TypeChangeListSize > Header.TotalSize)
    {
        LastError = TEXT("类型变更列表偏移或大小无效");
        return false;
    }

    /* 读取类型变更条目 */
    const uint8* ChangeListPtr = Data + Header.TypeChangeListOffset;
    int32_t Offset = 0;

    for (uint32_t i = 0; i < Header.TypeChangeCount; ++i)
    {
        if (Offset + static_cast<int32>(sizeof(FIrTypeChangeEntry)) > static_cast<int32>(Header.TypeChangeListSize))
        {
            LastError = TEXT("类型变更列表数据截断");
            return false;
        }

        FIrTypeChangeEntry Entry;
        FMemory::Memcpy(&Entry, ChangeListPtr + Offset, sizeof(FIrTypeChangeEntry));
        Offset += sizeof(FIrTypeChangeEntry);

        OutTypeChanges.Add(Entry);
    }

    return true;
}

bool FIrPatchLoader::ParseTypeMigrationInfo(const uint8* Data, const FIrPatchDllHeader& Header,
                                              const TArray<FString>& StringTable,
                                              TArray<FIrpSerializedTypeMigration>& OutTypeMigrations,
                                              TArray<FIrpSerializedFieldMigration>& OutFieldMigrations)
{
    OutTypeMigrations.Empty();
    OutFieldMigrations.Empty();

    /* 解析类型迁移信息 */
    if (Header.TypeMigrationCount > 0 && Header.TypeMigrationSize > 0)
    {
        if (!Data || Header.TypeMigrationOffset + Header.TypeMigrationSize > Header.TotalSize)
        {
            LastError = TEXT("类型迁移信息偏移或大小无效");
            return false;
        }

        const uint8* TypeMigrationPtr = Data + Header.TypeMigrationOffset;
        int32_t Offset = 0;

        for (uint32_t i = 0; i < Header.TypeMigrationCount; ++i)
        {
            if (Offset + static_cast<int32>(sizeof(FIrpSerializedTypeMigration)) > static_cast<int32>(Header.TypeMigrationSize))
            {
                LastError = TEXT("类型迁移信息数据截断");
                return false;
            }

            FIrpSerializedTypeMigration TypeMigration;
            FMemory::Memcpy(&TypeMigration, TypeMigrationPtr + Offset, sizeof(FIrpSerializedTypeMigration));
            Offset += sizeof(FIrpSerializedTypeMigration);

            OutTypeMigrations.Add(TypeMigration);
        }
    }

    /* 解析字段迁移信息 */
    if (Header.FieldMigrationCount > 0 && Header.FieldMigrationSize > 0)
    {
        if (!Data || Header.FieldMigrationOffset + Header.FieldMigrationSize > Header.TotalSize)
        {
            LastError = TEXT("字段迁移信息偏移或大小无效");
            return false;
        }

        const uint8* FieldMigrationPtr = Data + Header.FieldMigrationOffset;
        int32_t Offset = 0;

        for (uint32_t i = 0; i < Header.FieldMigrationCount; ++i)
        {
            if (Offset + static_cast<int32>(sizeof(FIrpSerializedFieldMigration)) > static_cast<int32>(Header.FieldMigrationSize))
            {
                LastError = TEXT("字段迁移信息数据截断");
                return false;
            }

            FIrpSerializedFieldMigration FieldMigration;
            FMemory::Memcpy(&FieldMigration, FieldMigrationPtr + Offset, sizeof(FIrpSerializedFieldMigration));
            Offset += sizeof(FIrpSerializedFieldMigration);

            OutFieldMigrations.Add(FieldMigration);
        }
    }

    return true;
}

bool FIrPatchLoader::ApplyTypeChanges(FIrLoadedPatch& Patch,
                                        const TArray<FIrTypeChangeEntry>& TypeChanges,
                                        const TArray<FIrpSerializedTypeMigration>& TypeMigrations,
                                        const TArray<FIrpSerializedFieldMigration>& FieldMigrations)
{
    for (const FIrTypeChangeEntry& Change : TypeChanges)
    {
        /* 获取类型名 */
        FString TypeName = Patch.PatchMetadata->GetString(Change.TypeNameStringRef);

        if (TypeName.IsEmpty())
        {
            LastError = FString::Printf(TEXT("类型变更条目: 类型名为空"));
            return false;
        }

        switch (Change.ChangeType)
        {
        case EIrTypeChangeType::Modified:
        {
            /* 类型修改：字段布局变化，需要对象迁移 */
            FIrTypeDef* NewTypeDef = nullptr;
            if (Change.TypeDefIndex >= 0 && Change.TypeDefIndex < Patch.PatchMetadata->TypeDefs.Num())
            {
                NewTypeDef = Patch.PatchMetadata->TypeDefs[Change.TypeDefIndex];
            }

            if (!NewTypeDef)
            {
                LastError = FString::Printf(TEXT("类型修改: 补丁类型定义未找到 (%s)"), *TypeName);
                return false;
            }

            if (!ApplyTypeModified(Patch, Change, NewTypeDef))
            {
                return false;
            }
            break;
        }

        case EIrTypeChangeType::Added:
        {
            /* 类型新增：注册新类型定义 */
            FIrTypeDef* NewTypeDef = nullptr;
            if (Change.TypeDefIndex >= 0 && Change.TypeDefIndex < Patch.PatchMetadata->TypeDefs.Num())
            {
                NewTypeDef = Patch.PatchMetadata->TypeDefs[Change.TypeDefIndex];
            }

            if (!NewTypeDef)
            {
                LastError = FString::Printf(TEXT("类型新增: 补丁类型定义未找到 (%s)"), *TypeName);
                return false;
            }

            if (!ApplyTypeAdded(Patch, Change, NewTypeDef))
            {
                return false;
            }
            break;
        }

        case EIrTypeChangeType::Deleted:
        {
            /* 类型删除：标记为已删除 */
            if (!ApplyTypeDeleted(Patch, Change))
            {
                return false;
            }
            break;
        }

        case EIrTypeChangeType::None:
        default:
            /* 无变更，跳过 */
            break;
        }
    }

    return true;
}

bool FIrPatchLoader::ApplyTypeModified(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange, FIrTypeDef* NewTypeDef)
{
    if (!NewTypeDef)
    {
        return false;
    }

    FString TypeName = Patch.PatchMetadata->GetString(TypeChange.TypeNameStringRef);

    /* 在类型注册表中查找原始类型 */
    FIrTypeDef* OriginalType = nullptr;
    if (TypeRegistry)
    {
        OriginalType = TypeRegistry->FindByName(TypeName);
    }

    if (!OriginalType)
    {
        LastError = FString::Printf(TEXT("类型修改: 基线类型未找到 (%s)"), *TypeName);
        return false;
    }

    /* 备份原始类型的字段列表和布局信息（用于回滚） */
    Patch.OriginalFieldsBackup.Add(OriginalType, OriginalType->Fields);
    Patch.OriginalSizeBackup.Add(OriginalType, OriginalType->Size);
    Patch.OriginalAlignmentBackup.Add(OriginalType, OriginalType->Alignment);

    /* 检测类型布局是否发生变化 */
    bool bLayoutChanged = (OriginalType->Size != NewTypeDef->Size)
        || (OriginalType->Alignment != NewTypeDef->Alignment)
        || (OriginalType->Fields.Num() != NewTypeDef->Fields.Num());

    /* 检查字段列表是否变化（更细粒度的比较） */
    if (!bLayoutChanged)
    {
        for (int32_t i = 0; i < OriginalType->Fields.Num() && i < NewTypeDef->Fields.Num(); ++i)
        {
            FIrFieldDef* OldField = OriginalType->Fields[i];
            FIrFieldDef* NewField = NewTypeDef->Fields[i];
            if (!OldField || !NewField)
            {
                bLayoutChanged = true;
                break;
            }
            if (OldField->Name != NewField->Name
                || OldField->Offset != NewField->Offset
                || OldField->FieldTypeIndex != NewField->FieldTypeIndex)
            {
                bLayoutChanged = true;
                break;
            }
        }
    }

    /* 如果布局发生变化，需要执行对象迁移 */
    if (bLayoutChanged)
    {
        /* 通过类型布局管理器应用变更（包含创建迁移计划和执行迁移） */
        if (TypeLayoutManager)
        {
            if (!TypeLayoutManager->ApplyTypeChange(OriginalType, NewTypeDef))
            {
                LastError = FString::Printf(TEXT("类型修改: 对象迁移失败 (%s)"), *TypeName);
                return false;
            }
        }
        else if (ObjectMigrator)
        {
            /* 没有布局管理器时，直接使用迁移器 */
            FIrMigrationPlan Plan = ObjectMigrator->CreateMigrationPlan(OriginalType, NewTypeDef);
            if (Plan.bNeedsMigration)
            {
                int32_t MigratedCount = ObjectMigrator->MigrateAllInstances(TypeName, Plan);
                if (MigratedCount < 0)
                {
                    LastError = FString::Printf(TEXT("类型修改: 批量对象迁移失败 (%s)"), *TypeName);
                    return false;
                }
            }
        }

        /* 更新类型定义的字段列表和布局信息 */
        OriginalType->Fields = NewTypeDef->Fields;
        OriginalType->Size = NewTypeDef->Size;
        OriginalType->Alignment = NewTypeDef->Alignment;

        /* 重新构建虚函数表 */
        if (VTableManager)
        {
            VTableManager->BuildVTable(OriginalType);
        }
    }

    return true;
}

bool FIrPatchLoader::ApplyTypeAdded(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange, FIrTypeDef* NewTypeDef)
{
    if (!NewTypeDef)
    {
        return false;
    }

    FString TypeName = Patch.PatchMetadata->GetString(TypeChange.TypeNameStringRef);

    /* 检查类型是否已存在 */
    if (TypeRegistry && TypeRegistry->FindByName(TypeName))
    {
        LastError = FString::Printf(TEXT("类型新增: 类型已存在 (%s)"), *TypeName);
        return false;
    }

    /* 注册新类型到类型注册表 */
    if (TypeRegistry)
    {
        TypeRegistry->RegisterType(NewTypeDef);
    }

    /* 注册类型布局 */
    if (TypeLayoutManager)
    {
        TypeLayoutManager->RegisterTypeLayout(NewTypeDef);
    }

    /* 构建虚函数表 */
    if (VTableManager)
    {
        VTableManager->BuildVTable(NewTypeDef);
    }

    /* 记录新增类型（用于回滚时移除） */
    Patch.AddedTypes.Add(NewTypeDef);

    return true;
}

bool FIrPatchLoader::ApplyTypeDeleted(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange)
{
    FString TypeName = Patch.PatchMetadata->GetString(TypeChange.TypeNameStringRef);

    /* 在类型注册表中查找类型 */
    FIrTypeDef* TargetType = nullptr;
    if (TypeRegistry)
    {
        TargetType = TypeRegistry->FindByName(TypeName);
    }

    if (!TargetType)
    {
        LastError = FString::Printf(TEXT("类型删除: 基线类型未找到 (%s)"), *TypeName);
        return false;
    }

    /* 备份原始类型信息（用于回滚） */
    Patch.OriginalFieldsBackup.Add(TargetType, TargetType->Fields);
    Patch.OriginalSizeBackup.Add(TargetType, TargetType->Size);
    Patch.OriginalAlignmentBackup.Add(TargetType, TargetType->Alignment);

    /* 使用 Flags 高位标记类型已删除 */
    const uint32_t TYPE_FLAG_DELETED = 0x80000000;
    TargetType->Flags |= TYPE_FLAG_DELETED;

    /* 清空字段列表 */
    TargetType->Fields.Empty();

    return true;
}

void FIrPatchLoader::RollbackTypeChanges(FIrLoadedPatch& Patch)
{
    /* 回滚被修改的类型：恢复原始字段列表和布局 */
    for (auto& Pair : Patch.OriginalFieldsBackup)
    {
        FIrTypeDef* Type = Pair.Key;
        const TArray<FIrFieldDef*>& OriginalFields = Pair.Value;

        if (Type)
        {
            /* 恢复字段列表 */
            Type->Fields = OriginalFields;

            /* 恢复Size */
            uint32_t* OriginalSize = Patch.OriginalSizeBackup.Find(Type);
            if (OriginalSize)
            {
                Type->Size = *OriginalSize;
            }

            /* 恢复Alignment */
            int32_t* OriginalAlignment = Patch.OriginalAlignmentBackup.Find(Type);
            if (OriginalAlignment)
            {
                Type->Alignment = *OriginalAlignment;
            }

            /* 清除删除标记 */
            const uint32_t TYPE_FLAG_DELETED = 0x80000000;
            Type->Flags &= ~TYPE_FLAG_DELETED;

            /* 重新构建虚函数表 */
            if (VTableManager)
            {
                VTableManager->BuildVTable(Type);
            }
        }
    }

    /* 回滚类型布局管理器中的变更 */
    for (auto& Pair : Patch.OriginalFieldsBackup)
    {
        FIrTypeDef* Type = Pair.Key;
        if (Type && TypeLayoutManager)
        {
            TypeLayoutManager->RollbackTypeChange(Type->Name);
        }
    }

    /* 回滚对象迁移器中的迁移 */
    if (ObjectMigrator)
    {
        /* 遍历迁移计划历史进行回滚 */
        for (const FIrTypeChangeEntry& Change : Patch.TypeChanges)
        {
            if (Change.ChangeType == EIrTypeChangeType::Modified)
            {
                FString TypeName = Patch.PatchMetadata->GetString(Change.TypeNameStringRef);
                /* 迁移器的回滚通过布局管理器间接调用 */
            }
        }
    }

    /* 移除新增的类型 */
    for (FIrTypeDef* AddedType : Patch.AddedTypes)
    {
        if (AddedType)
        {
            /* 从类型注册表注销 */
            if (TypeRegistry)
            {
                TypeRegistry->UnregisterType(AddedType->Name);
            }
        }
    }

    /* 清空类型变更备份数据 */
    Patch.OriginalFieldsBackup.Empty();
    Patch.OriginalSizeBackup.Empty();
    Patch.OriginalAlignmentBackup.Empty();
    Patch.AddedTypes.Empty();
    Patch.TypeChanges.Empty();
    Patch.TypeMigrations.Empty();
    Patch.FieldMigrations.Empty();
}
