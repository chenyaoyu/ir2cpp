#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "Security/PatchVerifier.h"
#include "Compression/PatchCompressor.h"

class FIrMethodDef;
class FIrTypeDef;
class FIrMetadataContext;
class FIrMetadataLoader;
class FIrMethodRegistry;
class FIrTypeRegistry;
class FIrVTableManager;
class FIrPatchStack;
class FIrObjectMigrator;
class FIrTypeLayoutManager;
class FIrSafepointManager;

/**
 * 补丁加载结果枚举
 */
enum class EIrPatchLoadResult : uint8_t
{
    Success = 0,                // 加载成功
    FileNotFound = 1,           // 文件不存在
    InvalidFormat = 2,          // 格式无效（非补丁 DLL）
    VersionMismatch = 3,        // 版本不匹配
    BaselineMismatch = 4,       // 基线版本不匹配（补丁与当前基线不兼容）
    SignatureMismatch = 5,      // AOT 签名不匹配
    AlreadyLoaded = 6,          // 补丁已加载
    LoadFailed = 7,             // 加载失败
    MethodNotFound = 8,         // 基线方法未找到（Modified/Deleted 时）
    TypeNotFound = 9,           // 基线类型未找到
    VerificationFailed = 10,    // 签名验证失败
    IntegrityCheckFailed = 11,  // 完整性校验失败
    AotSignatureVerifyFailed = 12, // AOT签名验证失败
    ChainVerifyFailed = 13,     // 补丁链验证失败
};

/**
 * 已加载补丁信息
 * 记录已加载的差分补丁及其变更内容，用于补丁回滚
 */
struct FIrLoadedPatch
{
    /** 补丁名（文件名去掉扩展名） */
    FString PatchName;
    /** 补丁文件路径 */
    FString PatchPath;
    /** 补丁 DLL 原始数据（保持 IR 代码指针有效） */
    TArray<uint8> RawData;
    /** 补丁元数据上下文 */
    FIrMetadataContext* PatchMetadata;
    /** 方法变更条目列表 */
    TArray<FIrMethodChangeEntry> MethodChanges;
    /** 被修改方法的原始 IR 代码备份（用于回滚） */
    TMap<FIrMethodDef*, TArray<uint8>> OriginalIrCodeBackup;
    /** 被修改方法的原始 IrCode 指针备份 */
    TMap<FIrMethodDef*, uint8*> OriginalIrCodePtrBackup;
    /** 被修改方法的原始 IrCodeSize 备份 */
    TMap<FIrMethodDef*, uint32_t> OriginalIrCodeSizeBackup;
    /** 被修改方法的原始 bIsHotUpdate 标记备份 */
    TMap<FIrMethodDef*, bool> OriginalIsHotUpdateBackup;
    /** 被修改（Modified）的方法定义列表
     *  修复 M-1/M-2：OriginalIrCodePtrBackup 同时包含 Modified 和 Deleted 方法
     *  新增此字段仅记录 Modified 方法，用于 GetPatchChangedMethods 精确区分
     *  GetPatchChangedMethods 应返回 Modified + Added（不含 Deleted）
     *  GetPatchRestoredMethods 应返回 Modified + Deleted（不含 Added） */
    TArray<FIrMethodDef*> ModifiedMethods;
    /** 被删除方法的原始方法定义（用于回滚恢复） */
    TArray<FIrMethodDef*> DeletedMethods;
    /** 新增的方法定义列表（用于回滚时移除） */
    TArray<FIrMethodDef*> AddedMethods;
    /** 类型变更条目列表 */
    TArray<FIrTypeChangeEntry> TypeChanges;
    /** 类型迁移信息列表 */
    TArray<FIrpSerializedTypeMigration> TypeMigrations;
    /** 字段迁移信息列表 */
    TArray<FIrpSerializedFieldMigration> FieldMigrations;
    /** 被修改类型的原始字段列表备份（用于回滚） */
    TMap<FIrTypeDef*, TArray<FIrFieldDef*>> OriginalFieldsBackup;
    /** 被修改类型的原始Size备份 */
    TMap<FIrTypeDef*, uint32_t> OriginalSizeBackup;
    /** 被修改类型的原始Alignment备份 */
    TMap<FIrTypeDef*, int32_t> OriginalAlignmentBackup;
    /** 新增的类型定义列表（用于回滚时移除） */
    TArray<FIrTypeDef*> AddedTypes;
    /** 基线版本哈希 */
    uint64_t BaselineHash;
    /** 补丁版本号（用于多层补丁叠加） */
    uint64_t PatchVersion;
    /** 基补丁版本号（此补丁基于哪个版本，0 表示基于原始基线） */
    uint64_t BasePatchVersion;
    /** 是否已加载 */
    bool bIsLoaded;

    /** 默认构造 */
    FIrLoadedPatch()
        : PatchMetadata(nullptr)
        , BaselineHash(0)
        , PatchVersion(0)
        , BasePatchVersion(0)
        , bIsLoaded(false)
    {
    }
};

/**
 * 差分补丁加载器
 * 负责加载差分补丁 DLL，解析方法变更列表，
 * 将变更方法的 IR 代码替换到现有方法定义中，更新虚函数表
 */
class FIrPatchLoader
{
public:
    /** 构造补丁加载器 */
    FIrPatchLoader();
    /** 析构补丁加载器 */
    ~FIrPatchLoader();

    /** 初始化补丁加载器 */
    bool Initialize();
    /** 关闭补丁加载器 */
    void Shutdown();

    /** 设置元数据加载器 */
    void SetMetadataLoader(FIrMetadataLoader* InLoader);
    /** 设置方法注册表 */
    void SetMethodRegistry(FIrMethodRegistry* InRegistry);
    /** 设置类型注册表 */
    void SetTypeRegistry(FIrTypeRegistry* InRegistry);
    /** 设置虚函数表管理器 */
    void SetVTableManager(FIrVTableManager* InVTableMgr);
    /** 设置当前基线版本哈希 */
    void SetBaselineHash(uint64_t InBaselineHash);
    /** 设置补丁签名验证器 */
    void SetPatchVerifier(FIrPatchVerifier* InVerifier);
    /** 设置当前 AOT 签名哈希（用于签名验证） */
    void SetCurrentAotHash(uint64_t InAotHash);
    /** 设置当前补丁栈顶版本号（用于补丁链校验） */
    void SetCurrentPatchTopVersion(uint32_t InVersion);
    /** 设置对象迁移器 */
    void SetObjectMigrator(FIrObjectMigrator* InMigrator);
    /** 设置类型布局管理器 */
    void SetTypeLayoutManager(FIrTypeLayoutManager* InLayoutManager);

    /**
     * 加载差分补丁 DLL
     * @param PatchPath 补丁文件路径
     * @return 加载结果
     */
    EIrPatchLoadResult LoadPatch(const FString& PatchPath);

    /**
     * 加载差分补丁 DLL（带基线版本参数，用于多层补丁叠加）
     * @param PatchPath 补丁文件路径
     * @param InBasePatchVersion 基补丁版本号（0 表示基于原始基线）
     * @return 加载结果
     */
    EIrPatchLoadResult LoadPatch(const FString& PatchPath, uint64_t InBasePatchVersion);

    /**
     * 卸载差分补丁 DLL（回滚补丁，恢复原始方法）
     * @param PatchName 补丁名
     * @return 卸载是否成功
     */
    bool UnloadPatch(const FString& PatchName);

    /**
     * 卸载指定版本的差分补丁 DLL（回滚补丁，恢复原始方法）
     * @param PatchVersion 补丁版本号
     * @return 卸载是否成功
     */
    bool UnloadPatchByVersion(uint64_t PatchVersion);

    /**
     * 检查补丁是否已加载
     * @param PatchName 补丁名
     */
    bool IsPatchLoaded(const FString& PatchName) const;

    /**
     * 获取已加载补丁列表
     */
    TArray<FString> GetLoadedPatches() const;

    /**
     * 获取已加载补丁数量
     */
    int32_t GetLoadedPatchCount() const;

    /**
     * 获取指定索引的补丁版本号
     * @param Index 补丁索引
     * @return 补丁版本号（索引无效返回 0）
     */
    uint64_t GetPatchVersion(int32_t Index) const;

    /**
     * 获取指定补丁中变更的方法定义列表
     * 用于补丁加载后通知 DHE 引擎更新执行模式缓存
     * @param PatchName 补丁名
     * @return 变更的方法定义列表（Modified 和 Added 的方法，不含 Deleted）
     */
    TArray<FIrMethodDef*> GetPatchChangedMethods(const FString& PatchName) const;

    /**
     * 获取指定补丁中被删除（回滚恢复）的方法定义列表
     * 用于补丁卸载后通知 DHE 引擎更新执行模式缓存
     * @param PatchName 补丁名
     * @return 被恢复的方法定义列表
     */
    TArray<FIrMethodDef*> GetPatchRestoredMethods(const FString& PatchName) const;

    /**
     * 获取指定补丁中新增（回滚移除）的方法定义列表
     * 用于补丁卸载后通知 DHE 引擎更新执行模式缓存
     * 修复 P0-2：AddedMethods 在回滚后被移除，需要从 DHE 缓存中清除
     *  避免缓存中残留已移除方法的指针，导致悬空引用
     * @param PatchName 补丁名
     * @return 被移除的方法定义列表
     */
    TArray<FIrMethodDef*> GetPatchRemovedMethods(const FString& PatchName) const;

    /** 获取最后的错误信息 */
    FString GetLastError() const;

    /** 设置补丁栈管理器（用于记录变更到补丁栈） */
    void SetPatchStack(FIrPatchStack* InPatchStack);

    /** 设置 STW 读写锁（用于 IR 代码替换时的 Stop-The-World 机制）
     *  修复 P0-3：PatchLoader 在 ApplyMethodChanges/RollbackMethodChanges 中持有写锁
     *  解释器在 Execute 方法中持有读锁，确保 IR 代码替换期间没有线程在执行旧代码
     * @param InStwRwLock STW 读写锁指针（由 HotUpdateManager 拥有） */
    void SetStwRwLock(FRWLock* InStwRwLock) { StwRwLock = InStwRwLock; }
    /** 获取 STW 读写锁指针 */
    FRWLock* GetStwRwLock() const { return StwRwLock; }

    /** 设置 Safepoint 管理器（Phase 6：细粒度 STW 机制）
     *  当 SafepointManager 有效时，PatchLoader 使用 Safepoint 机制替代粗粒度读写锁
     *  PatchLoader 在 ApplyMethodChanges/RollbackMethodChanges 中调用 RequestSafepoint
     *  等待所有解释器线程进入 safepoint 后执行 IR 代码替换，完成后调用 LeaveSafepoint
     * @param InManager Safepoint 管理器指针（由 HotUpdateManager 拥有，可为 nullptr） */
    void SetSafepointManager(FIrSafepointManager* InManager) { SafepointManagerPtr = InManager; }
    /** 获取 Safepoint 管理器指针 */
    FIrSafepointManager* GetSafepointManager() const { return SafepointManagerPtr; }

private:
    /**
     * 解析补丁 DLL 文件头
     * @param Data DLL 数据指针
     * @param Size 数据大小
     * @param OutHeader 输出补丁头
     * @return 解析是否成功
     */
    bool ParsePatchHeader(const uint8* Data, int32_t Size, FIrPatchDllHeader& OutHeader);

    /**
     * 解析方法变更列表
     * @param Data DLL 数据指针
     * @param Header 补丁头
     * @param StringTable 字符串表
     * @param OutChanges 输出方法变更条目列表
     * @return 解析是否成功
     */
    bool ParseMethodChangeList(const uint8* Data, const FIrPatchDllHeader& Header,
                                const TArray<FString>& StringTable, TArray<FIrMethodChangeEntry>& OutChanges);

    /**
     * 应用方法变更
     * @param Patch 补丁信息
     * @param ChangeEntries 方法变更条目列表
     * @return 应用是否成功
     */
    bool ApplyMethodChanges(FIrLoadedPatch& Patch, const TArray<FIrMethodChangeEntry>& ChangeEntries);

    /**
     * 应用方法修改（替换 IR 代码）
     * @param Patch 补丁信息
     * @param ChangeEntry 变更条目
     * @param NewMethodDef 补丁中的新方法定义
     * @return 应用是否成功
     */
    bool ApplyMethodModified(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry, FIrMethodDef* NewMethodDef);

    /**
     * 应用方法新增（创建新方法定义并注册）
     * @param Patch 补丁信息
     * @param ChangeEntry 变更条目
     * @param NewMethodDef 补丁中的新方法定义
     * @return 应用是否成功
     */
    bool ApplyMethodAdded(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry, FIrMethodDef* NewMethodDef);

    /**
     * 应用方法删除（标记为已删除）
     * @param Patch 补丁信息
     * @param ChangeEntry 变更条目
     * @return 应用是否成功
     */
    bool ApplyMethodDeleted(FIrLoadedPatch& Patch, const FIrMethodChangeEntry& ChangeEntry);

    /**
     * 更新虚函数表
     * 将变更方法的槽位指向新的 IR 代码
     * @param Method 变更的方法定义
     */
    void UpdateVTable(FIrMethodDef* Method);

    /**
     * 回滚方法变更
     * @param Patch 补丁信息
     */
    void RollbackMethodChanges(FIrLoadedPatch& Patch);

    /**
     * 解析类型变更列表
     * @param Data DLL 数据指针
     * @param Header 补丁头
     * @param StringTable 字符串表
     * @param OutTypeChanges 输出类型变更条目列表
     * @return 解析是否成功
     */
    bool ParseTypeChangeList(const uint8* Data, const FIrPatchDllHeader& Header,
                              const TArray<FString>& StringTable, TArray<FIrTypeChangeEntry>& OutTypeChanges);

    /**
     * 解析类型迁移信息
     * @param Data DLL 数据指针
     * @param Header 补丁头
     * @param StringTable 字符串表
     * @param OutTypeMigrations 输出类型迁移信息列表
     * @param OutFieldMigrations 输出字段迁移信息列表
     * @return 解析是否成功
     */
    bool ParseTypeMigrationInfo(const uint8* Data, const FIrPatchDllHeader& Header,
                                 const TArray<FString>& StringTable,
                                 TArray<FIrpSerializedTypeMigration>& OutTypeMigrations,
                                 TArray<FIrpSerializedFieldMigration>& OutFieldMigrations);

    /**
     * 应用类型变更
     * 检测类型布局是否变化，如果变化则创建迁移计划并执行对象迁移
     * @param Patch 补丁信息
     * @param TypeChanges 类型变更条目列表
     * @param TypeMigrations 类型迁移信息列表
     * @param FieldMigrations 字段迁移信息列表
     * @return 应用是否成功
     */
    bool ApplyTypeChanges(FIrLoadedPatch& Patch,
                           const TArray<FIrTypeChangeEntry>& TypeChanges,
                           const TArray<FIrpSerializedTypeMigration>& TypeMigrations,
                           const TArray<FIrpSerializedFieldMigration>& FieldMigrations);

    /**
     * 应用类型修改（字段布局变化，需要对象迁移）
     * @param Patch 补丁信息
     * @param TypeChange 类型变更条目
     * @param NewTypeDef 补丁中的新类型定义
     * @return 应用是否成功
     */
    bool ApplyTypeModified(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange, FIrTypeDef* NewTypeDef);

    /**
     * 应用类型新增（注册新类型定义）
     * @param Patch 补丁信息
     * @param TypeChange 类型变更条目
     * @param NewTypeDef 补丁中的新类型定义
     * @return 应用是否成功
     */
    bool ApplyTypeAdded(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange, FIrTypeDef* NewTypeDef);

    /**
     * 应用类型删除（标记为已删除）
     * @param Patch 补丁信息
     * @param TypeChange 类型变更条目
     * @return 应用是否成功
     */
    bool ApplyTypeDeleted(FIrLoadedPatch& Patch, const FIrTypeChangeEntry& TypeChange);

    /**
     * 回滚类型变更
     * @param Patch 补丁信息
     */
    void RollbackTypeChanges(FIrLoadedPatch& Patch);

    /**
     * 回滚指定补丁版本的全部变更（类型变更 + 方法变更）
     * 架构师审查 Min-2 修复：原方法名 RollbackMethodChangesByVersion 与实际行为不一致，
     * 实际实现同时回滚类型变更和方法变更，重命名为 RollbackChangesByVersion 以准确反映行为
     * @param PatchVersion 补丁版本号
     * @return 是否回滚成功
     */
    bool RollbackChangesByVersion(uint64_t PatchVersion);

    /**
     * 释放元数据上下文中动态分配的对象（TypeDefs/MethodDefs/FieldDefs）
     * 架构师审查 P1 修复：FIrMetadataContext 无显式析构函数，
     * TypeDefs/MethodDefs/FieldDefs 中的对象都是通过 new 创建的，
     * 需要在 delete MetadataContext 之前手动释放，避免内存泄漏
     * @param MetadataContext 待释放的元数据上下文指针
     */
    static void ReleasePatchMetadataObjects(FIrMetadataContext* MetadataContext);

    /** 已加载补丁映射（补丁名 → 补丁信息） */
    TMap<FString, FIrLoadedPatch> LoadedPatches;
    /** 元数据加载器 */
    FIrMetadataLoader* MetadataLoader;
    /** 方法注册表 */
    FIrMethodRegistry* MethodRegistry;
    /** 类型注册表 */
    FIrTypeRegistry* TypeRegistry;
    /** 虚函数表管理器 */
    FIrVTableManager* VTableManager;
    /** 对象迁移器 */
    FIrObjectMigrator* ObjectMigrator;
    /** 类型布局管理器 */
    FIrTypeLayoutManager* TypeLayoutManager;
    /** 当前基线版本哈希 */
    uint64_t CurrentBaselineHash;
    /** 补丁签名验证器 */
    FIrPatchVerifier* PatchVerifier;
    /** 当前 AOT 签名哈希 */
    uint64_t CurrentAotHash;
    /** 当前补丁栈顶版本号 */
    uint32_t CurrentPatchTopVersion;
    /** 补丁栈管理器（用于记录变更到补丁栈） */
    FIrPatchStack* PatchStackPtr;
    /** STW 读写锁指针（非拥有，由 HotUpdateManager 拥有）
     *  修复 P0-3：用于 IR 代码替换时的 Stop-The-World 机制
     *  PatchLoader 在替换 IR 代码时持有写锁，解释器在 Execute 方法中持有读锁 */
    FRWLock* StwRwLock;
    /** Safepoint 管理器指针（非拥有，由 HotUpdateManager 拥有）
     *  Phase 6：细粒度 STW 机制，替代粗粒度读写锁
     *  当此指针有效时，PatchLoader 使用 Safepoint 机制；为 nullptr 时回退到读写锁机制 */
    FIrSafepointManager* SafepointManagerPtr;
    /** 加载器锁
     *  架构师审查 Min-4 修复：声明为 mutable，允许 const 方法加锁保护共享数据 */
    mutable FCriticalSection LoaderLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
