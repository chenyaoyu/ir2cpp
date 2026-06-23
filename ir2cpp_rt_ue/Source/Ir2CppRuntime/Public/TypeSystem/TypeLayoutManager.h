#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "TypeSystem/ObjectMigrator.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 字段布局快照条目，记录单个字段在某个版本中的布局信息 
 */
struct FIrFieldLayoutSnapshot
{
    /** 字段名 */
    FString FieldName;
    /** 字段偏移（字节） */
    int32_t Offset;
    /** 字段大小（字节） */
    int32_t Size;
    /** 字段类型索引 */
    int32_t FieldTypeIndex;
    /** 字段标志 */
    uint32_t Flags;
    /** 是否静态字段 */
    bool bIsStatic;
    /** 是否引用类型 */
    bool bIsReference;
};

/**
 * 类型布局快照，保存类型在某个版本的完整字段布局 
 */
struct FIrTypeLayoutSnapshot
{
    /** 类型名 */
    FString TypeName;
    /** 布局版本号 */
    uint32_t Version;
    /** 实例大小（字节） */
    uint32_t InstanceSize;
    /** 对齐要求 */
    int32_t Alignment;
    /** 字段布局列表 */
    TArray<FIrFieldLayoutSnapshot> FieldLayouts;
    /** 是否值类型 */
    bool bIsValueType;
};

/**
 * 布局差异结果，描述两个版本之间的布局差异 
 */
struct FIrLayoutDiffResult
{
    /** 是否有差异 */
    bool bHasDiff;
    /** 实例大小是否变化 */
    bool bSizeChanged;
    /** 对齐要求是否变化 */
    bool bAlignmentChanged;
    /** 新增字段列表 */
    TArray<FString> AddedFields;
    /** 删除字段列表 */
    TArray<FString> DeletedFields;
    /** 偏移变化的字段列表 */
    TArray<FString> OffsetChangedFields;
    /** 类型变化的字段列表 */
    TArray<FString> TypeChangedFields;

    /** 默认构造 */
    FIrLayoutDiffResult()
        : bHasDiff(false)
        , bSizeChanged(false)
        , bAlignmentChanged(false)
    {
    }
};

/**
 * 类型布局管理器
 * 负责类型版本管理、布局快照、布局差异计算、字段偏移重算以及与GC集成 
 * 当热更新补丁修改了类型的字段布局时，管理器协调迁移流程 
 */
class FIrTypeLayoutManager
{
public:
    /** 构造函数 */
    FIrTypeLayoutManager();
    /** 析构函数 */
    ~FIrTypeLayoutManager();

    /** 初始化类型布局管理器 */
    bool Initialize();
    /** 关闭类型布局管理器 */
    void Shutdown();

    /**
     * 注册类型布局
     * 为类型创建初始布局快照，版本号为1 
     * @param Type 类型定义
     * @return 注册是否成功
     */
    bool RegisterTypeLayout(FIrTypeDef* Type);

    /**
     * 获取类型的当前布局版本号
     * @param TypeName 类型名
     * @return 版本号，未注册返回0
     */
    uint32_t GetTypeVersion(const FString& TypeName) const;

    /**
     * 保存类型的布局快照
     * @param Type 类型定义
     * @return 快照版本号
     */
    uint32_t SaveLayoutSnapshot(FIrTypeDef* Type);

    /**
     * 获取类型在指定版本的布局快照
     * @param TypeName 类型名
     * @param Version 版本号（0表示最新版本）
     * @return 布局快照指针，不存在返回nullptr
     */
    const FIrTypeLayoutSnapshot* GetLayoutSnapshot(const FString& TypeName, uint32_t Version = 0) const;

    /**
     * 计算两个版本之间的布局差异
     * @param TypeName 类型名
     * @param OldVersion 旧版本号
     * @param NewVersion 新版本号
     * @return 布局差异结果
     */
    FIrLayoutDiffResult CalculateLayoutDiff(const FString& TypeName, uint32_t OldVersion, uint32_t NewVersion) const;

    /**
     * 计算两个布局快照之间的差异
     * @param OldSnapshot 旧布局快照
     * @param NewSnapshot 新布局快照
     * @return 布局差异结果
     */
    FIrLayoutDiffResult CalculateLayoutDiff(const FIrTypeLayoutSnapshot& OldSnapshot, const FIrTypeLayoutSnapshot& NewSnapshot) const;

    /**
     * 重新计算字段偏移
     * 当字段增删时，根据当前字段列表重新计算所有字段的偏移 
     * @param Type 类型定义（会被修改）
     * @return 重算是否成功
     */
    bool RecalculateFieldOffsets(FIrTypeDef* Type);

    /**
     * 检测类型布局是否发生变化
     * 比较当前类型定义与最新快照的差异 
     * @param Type 类型定义
     * @return 是否发生变化
     */
    bool HasLayoutChanged(FIrTypeDef* Type) const;

    /**
     * 应用类型变更
     * 检测布局变化，创建迁移计划，执行对象迁移，更新类型定义 
     * @param OldType 旧类型定义
     * @param NewType 新类型定义
     * @return 应用是否成功
     */
    bool ApplyTypeChange(FIrTypeDef* OldType, FIrTypeDef* NewType);

    /**
     * 回滚类型变更
     * 将类型恢复到上一个版本的布局 
     * @param TypeName 类型名
     * @return 回滚是否成功
     */
    bool RollbackTypeChange(const FString& TypeName);

    /**
     * 迁移后通知GC更新引用关系
     * @param TypeName 类型名
     */
    void NotifyGCAfterMigration(const FString& TypeName);

    /**
     * 设置对象迁移器
     * @param InMigrator 对象迁移器指针
     */
    void SetObjectMigrator(FIrObjectMigrator* InMigrator);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 从类型定义创建布局快照
     * @param Type 类型定义
     * @return 布局快照
     */
    FIrTypeLayoutSnapshot CreateSnapshotFromType(FIrTypeDef* Type);

    /**
     * 应用布局快照到类型定义
     * 将快照中的字段布局信息写回类型定义 
     * @param Type 类型定义（会被修改）
     * @param Snapshot 布局快照
     */
    void ApplySnapshotToType(FIrTypeDef* Type, const FIrTypeLayoutSnapshot& Snapshot);

    /** 类型版本映射（类型名 → 当前版本号） */
    TMap<FString, uint32_t> TypeVersions;
    /** 类型布局快照历史（类型名 → 版本号 → 快照） */
    TMap<FString, TMap<uint32_t, FIrTypeLayoutSnapshot>> LayoutSnapshots;
    /** 迁移计划历史（类型名 → 迁移计划），用于回滚 */
    TMap<FString, FIrMigrationPlan> MigrationPlanHistory;
    /** 对象迁移器 */
    FIrObjectMigrator* ObjectMigrator;
    /** 管理器锁 */
    FCriticalSection ManagerLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
