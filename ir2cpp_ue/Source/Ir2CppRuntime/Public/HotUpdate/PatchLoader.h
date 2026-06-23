#pragma once

#include "CoreMinimal.h"
#include "IrDllFormat.h"
#include "IrRuntimeTypes.h"

/**
 * 方法备份信息 
 * 记录方法在补丁应用前的原始状态，用于回滚时恢复 
 */
struct FIrMethodBackup
{
    /** 方法定义索引 */
    int32_t MethodDefIndex;
    /** 原始 IR 代码偏移 */
    int32_t OriginalIrCodeOffset;
    /** 原始 IR 代码大小 */
    int32_t OriginalIrCodeSize;
    /** 原始 bIsHotUpdate 状态 */
    bool bOriginalIsHotUpdate;
    /** 变更类型 */
    EIrMethodChangeType ChangeType;
    /** 原始 IR 代码数据备份 */
    TArray<uint8> OriginalIrCodeData;

    /** 默认构造 */
    FIrMethodBackup()
        : MethodDefIndex(INDEX_NONE)
        , OriginalIrCodeOffset(0)
        , OriginalIrCodeSize(0)
        , bOriginalIsHotUpdate(false)
        , ChangeType(EIrMethodChangeType::None)
    {}
};

/**
 * 类型备份信息 
 * 记录类型在补丁应用前的原始状态，用于回滚时恢复 
 */
struct FIrTypeBackup
{
    /** 类型定义索引 */
    int32_t TypeDefIndex;
    /** 原始实例大小 */
    int32_t OriginalInstanceSize;
    /** 原始字段偏移量数组 */
    TArray<int32_t> OriginalFieldOffsets;
    /** 原始虚函数表 */
    TArray<int32_t> OriginalVTable;
    /** 变更类型 */
    EIrTypeChangeType ChangeType;

    /** 默认构造 */
    FIrTypeBackup()
        : TypeDefIndex(INDEX_NONE)
        , OriginalInstanceSize(0)
        , ChangeType(EIrTypeChangeType::None)
    {}
};

/**
 * 已加载补丁信息结构体 
 * 记录单个差分补丁的加载状态和变更内容 
 * ModifiedMethods 和 DeletedMethods 分离存储，避免语义混淆（M-1/M-2 修复）
 */
struct FIrLoadedPatch
{
    /** 补丁版本号（uint64_t，与 PatchStack 的 PatchVersion 类型一致，避免截断） */
    uint64_t PatchVersion;
    /** 基线版本号 */
    uint64_t BaselineVersion;
    /** 补丁 DLL 文件路径 */
    FString PatchDllPath;
    /** 是否已加载 */
    bool bIsLoaded;
    /** 新增的方法指针列表 */
    TArray<FIrRuntimeMethodInfo*> AddedMethods;
    /** 已修改的方法指针列表（仅 Modified，不含 Deleted） */
    TArray<FIrRuntimeMethodInfo*> ModifiedMethods;
    /** 已删除的方法指针列表 */
    TArray<FIrRuntimeMethodInfo*> DeletedMethods;
    /** 新增的类型指针列表 */
    TArray<FIrRuntimeTypeInfo*> AddedTypes;
    /** 已修改的类型指针列表 */
    TArray<FIrRuntimeTypeInfo*> ModifiedTypes;
    /** 已删除的类型指针列表 */
    TArray<FIrRuntimeTypeInfo*> DeletedTypes;
    /** 方法备份映射（方法定义索引→备份信息） */
    TMap<int32_t, FIrMethodBackup> MethodBackups;
    /** 类型备份映射（类型定义索引→备份信息） */
    TMap<int32_t, FIrTypeBackup> TypeBackups;

    /** 默认构造 */
    FIrLoadedPatch()
        : PatchVersion(0)
        , BaselineVersion(0)
        , bIsLoaded(false)
    {}
};

/**
 * 补丁加载器 
 * 负责差分补丁的加载、卸载和回滚操作 
 * 参考 HybridCLR 的 Homoloader 补丁加载机制 
 */
class IR2CPPRUNTIME_API FIrPatchLoader
{
public:
    /** 构造函数 */
    FIrPatchLoader();
    /** 析构函数 */
    ~FIrPatchLoader();

    /** 设置类型注册表引用 */
    void SetTypeRegistry(class FIrTypeRegistry* InRegistry);

    /** 设置反序列化器引用 */
    void SetDeserializer(class FIrDeserializer* InDeserializer);

    /**
     * 加载差分补丁 
     * 反序列化补丁 DLL，应用类型/方法/字段变更，备份原始数据 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @param BaselineVersion 基线版本号 
     * @return 加载是否成功 
     */
    bool LoadPatch(const FString& PatchDllPath, uint64_t BaselineVersion = 0);

    /**
     * 卸载指定补丁（按路径）
     * 先回滚类型变更，再回滚方法变更（与加载顺序相反） 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 卸载是否成功 
     */
    bool UnloadPatch(const FString& PatchDllPath);

    /**
     * 卸载指定版本补丁 
     * @param PatchVersion 补丁版本号 
     * @return 卸载是否成功 
     */
    bool UnloadPatchByVersion(uint64_t PatchVersion);

    /**
     * 获取补丁中变更的方法列表（Modified + Added）
     * 用于补丁加载后通知 DHE 引擎切换执行模式 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 变更方法指针列表 
     */
    TArray<FIrRuntimeMethodInfo*> GetPatchChangedMethods(const FString& PatchDllPath) const;

    /**
     * 获取补丁回滚后恢复的方法列表（Modified + Deleted）
     * 用于补丁卸载后通知 DHE 引擎失效缓存 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 恢复方法指针列表 
     */
    TArray<FIrRuntimeMethodInfo*> GetPatchRestoredMethods(const FString& PatchDllPath) const;

    /**
     * 获取所有已加载补丁映射
     * @return 已加载补丁映射的拷贝
     */
    TMap<FString, FIrLoadedPatch> GetLoadedPatches() const;

    /**
     * 检查指定补丁是否已加载 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 是否已加载 
     */
    bool IsPatchLoaded(const FString& PatchDllPath) const;

    /**
     * 回滚指定补丁的方法变更 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 回滚是否成功 
     */
    bool RollbackMethodChanges(const FString& PatchDllPath);

    /**
     * 回滚指定补丁的类型变更 
     * @param PatchDllPath 补丁 DLL 文件路径 
     * @return 回滚是否成功 
     */
    bool RollbackTypeChanges(const FString& PatchDllPath);

    /**
     * 按版本号回滚方法变更（先回滚类型再回滚方法，M-7 修复） 
     * @param PatchVersion 补丁版本号 
     * @return 回滚是否成功 
     */
    bool RollbackMethodChangesByVersion(uint64_t PatchVersion);

    /** 获取错误信息列表 */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 应用方法修改变更 
     * 备份原始 IrCode -> 替换为补丁 IrCode -> 设置 bIsHotUpdate=true 
     */
    bool ApplyMethodModified(FIrLoadedPatch& Patch, int32_t MethodDefIndex,
        int32_t NewIrCodeOffset, int32_t NewIrCodeSize, const TArray<uint8>& NewIrCodeData);

    /**
     * 应用方法新增变更 
     * 添加新方法到注册表 -> 设置 bIsHotUpdate=true 
     */
    bool ApplyMethodAdded(FIrLoadedPatch& Patch, int32_t MethodDefIndex,
        int32_t NewIrCodeOffset, int32_t NewIrCodeSize, const TArray<uint8>& NewIrCodeData);

    /**
     * 应用方法删除变更 
     * 备份原始 IrCode -> 清空 IrCode -> 设置 bIsHotUpdate=false 
     */
    bool ApplyMethodDeleted(FIrLoadedPatch& Patch, int32_t MethodDefIndex);

    /**
     * 应用类型修改变更 
     * 备份原始类型布局 -> 更新类型信息 
     */
    bool ApplyTypeModified(FIrLoadedPatch& Patch, int32_t TypeDefIndex,
        int32_t NewInstanceSize, const TArray<int32_t>& NewFieldOffsets);

    /**
     * 应用类型新增变更 
     * 添加新类型到注册表 
     */
    bool ApplyTypeAdded(FIrLoadedPatch& Patch, int32_t TypeDefIndex);

    /**
     * 应用类型删除变更 
     * 备份原始类型布局 -> 标记为已删除 
     */
    bool ApplyTypeDeleted(FIrLoadedPatch& Patch, int32_t TypeDefIndex);

    /**
     * 回滚方法变更（内部版本，直接操作补丁数据） 
     * 从备份恢复原始 IrCode -> 重置 bIsHotUpdate 
     */
    void RollbackMethodChanges(FIrLoadedPatch& Patch);

    /**
     * 回滚类型变更（内部版本，直接操作补丁数据） 
     * 从备份恢复原始类型布局 
     */
    void RollbackTypeChanges(FIrLoadedPatch& Patch);

    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** 反序列化器引用 */
    FIrDeserializer* Deserializer;
    /** 已加载补丁映射（路径→补丁信息） */
    TMap<FString, FIrLoadedPatch> LoadedPatches;
    /** 错误信息列表 */
    TArray<FString> Errors;
    /** 线程安全临界区 */
    mutable FCriticalSection LoaderLock;
};
