#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrTypeLayoutManager;
class FIrUEProfilerBridge;

/**
 * 字段偏移映射条目，描述单个字段从旧布局到新布局的偏移变化 
 */
struct FIrFieldOffsetMapping
{
    /** 字段名 */
    FString FieldName;
    /** 旧布局中的偏移（字节） */
    int32_t OldOffset;
    /** 新布局中的偏移（字节） */
    int32_t NewOffset;
    /** 字段大小（字节） */
    int32_t FieldSize;
    /** 字段类型索引 */
    int32_t FieldTypeIndex;
    /** 是否为引用类型（需要GC更新） */
    bool bIsReference;
};

/**
 * 新增字段信息，描述迁移时需要初始化默认值的新字段 
 */
struct FIrAddedFieldInfo
{
    /** 字段名 */
    FString FieldName;
    /** 新布局中的偏移（字节） */
    int32_t NewOffset;
    /** 字段大小（字节） */
    int32_t FieldSize;
    /** 字段类型索引 */
    int32_t FieldTypeIndex;
    /** 是否为引用类型 */
    bool bIsReference;
    /** 是否为值类型 */
    bool bIsValueType;
};

/**
 * 删除字段信息，描述迁移时被移除的字段 
 */
struct FIrDeletedFieldInfo
{
    /** 字段名 */
    FString FieldName;
    /** 旧布局中的偏移（字节） */
    int32_t OldOffset;
    /** 字段大小（字节） */
    int32_t FieldSize;
};

/**
 * 对象快照，保存迁移前的对象数据用于回滚 
 */
struct FIrObjectSnapshot
{
    /** 对象指针 */
    UIrObject* Object;
    /** 旧的TypeId */
    int32_t OldTypeId;
    /** 旧的VTable指针 */
    FIrVTable* OldVTable;
    /** 旧的实例数据 */
    TArray<uint8> OldFieldsData;
    /** 旧的FieldsData指针 */
    uint8* OldFieldsDataPtr;
    /** 旧的实例大小 */
    uint32_t OldSize;
};

/**
 * 迁移计划，描述从旧类型布局到新类型布局的完整映射关系 
 * 包含字段偏移映射、新增/删除字段列表、实例大小变化等信息 
 */
struct FIrMigrationPlan
{
    /** 类型名 */
    FString TypeName;
    /** 旧类型定义指针 */
    FIrTypeDef* OldType;
    /** 新类型定义指针 */
    FIrTypeDef* NewType;
    /** 旧实例大小（字节） */
    uint32_t OldSize;
    /** 新实例大小（字节） */
    uint32_t NewSize;
    /** 旧对齐要求 */
    int32_t OldAlignment;
    /** 新对齐要求 */
    int32_t NewAlignment;
    /** 字段偏移映射列表（同名字段，旧偏移→新偏移） */
    TArray<FIrFieldOffsetMapping> FieldMappings;
    /** 新增字段列表（需要初始化默认值） */
    TArray<FIrAddedFieldInfo> AddedFields;
    /** 删除字段列表 */
    TArray<FIrDeletedFieldInfo> DeletedFields;
    /** 是否需要迁移（布局是否发生变化） */
    bool bNeedsMigration;

    /** 默认构造 */
    FIrMigrationPlan()
        : OldType(nullptr)
        , NewType(nullptr)
        , OldSize(0)
        , NewSize(0)
        , OldAlignment(0)
        , NewAlignment(0)
        , bNeedsMigration(false)
    {
    }
};

/**
 * 对象迁移器
 * 负责在热更新补丁修改类型字段布局时，将已存在的对象实例从旧布局迁移到新布局
 * 类似于 HybridCLR 中处理类型布局变化的方式，但面向 C++/Unreal Engine 
 */
class FIrObjectMigrator
{
public:
    /** 构造函数 */
    FIrObjectMigrator();
    /** 析构函数 */
    ~FIrObjectMigrator();

    /** 初始化对象迁移器 */
    bool Initialize();
    /** 关闭对象迁移器 */
    void Shutdown();

    /**
     * 创建迁移计划
     * 比较新旧类型的字段列表，按字段名匹配，计算偏移映射，识别新增/删除字段 
     * @param OldType 旧类型定义
     * @param NewType 新类型定义
     * @return 迁移计划
     */
    FIrMigrationPlan CreateMigrationPlan(const FIrTypeDef* OldType, const FIrTypeDef* NewType);

    /**
     * 执行单个对象迁移
     * 分配新实例内存，按迁移计划复制字段数据，初始化新增字段，更新TypeId和VTable 
     * @param Object 要迁移的对象
     * @param Plan 迁移计划
     * @return 迁移是否成功
     */
    bool MigrateObject(UIrObject* Object, const FIrMigrationPlan& Plan);

    /**
     * 批量迁移指定类型的所有实例
     * 遍历GC追踪的所有该类型实例，逐个执行迁移，更新所有引用指针 
     * @param TypeName 类型名
     * @param Plan 迁移计划
     * @return 迁移的对象数量，-1表示失败
     */
    int32_t MigrateAllInstances(const FString& TypeName, const FIrMigrationPlan& Plan);

    /**
     * 回滚迁移
     * 使用保存的对象快照，将对象恢复到迁移前状态 
     * @param Plan 迁移计划（用于标识要回滚的迁移）
     * @return 回滚是否成功
     */
    bool RollbackMigration(const FIrMigrationPlan& Plan);

    /**
     * 设置类型布局管理器
     * @param InLayoutManager 类型布局管理器指针
     */
    void SetTypeLayoutManager(FIrTypeLayoutManager* InLayoutManager);

    /**
     * 设置 UE Profiler 桥接器
     * @param InBridge UE Profiler 桥接器指针（非拥有）
     */
    void SetUEProfilerBridge(FIrUEProfilerBridge* InBridge);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 执行单个对象迁移（内部实现，不加锁）
     * 由MigrateObject和MigrateAllInstances调用，避免死锁
     * @param Object 要迁移的对象
     * @param Plan 迁移计划
     * @return 迁移是否成功
     */
    bool MigrateObjectInternal(UIrObject* Object, const FIrMigrationPlan& Plan);

    /**
     * 初始化新增字段的默认值
     * 数值类型置0，指针/引用类型置nullptr，布尔类型置false，值类型递归初始化 
     * @param Data 数据指针
     * @param Offset 字段偏移
     * @param FieldInfo 新增字段信息
     */
    void InitializeFieldDefault(uint8* Data, int32_t Offset, const FIrAddedFieldInfo& FieldInfo);

    /**
     * 保存对象快照（用于回滚）
     * @param Object 要快照的对象
     * @param Plan 迁移计划
     * @return 快照是否保存成功
     */
    bool SaveObjectSnapshot(UIrObject* Object, const FIrMigrationPlan& Plan);

    /**
     * 从快照恢复对象
     * @param Snapshot 对象快照
     * @return 恢复是否成功
     */
    bool RestoreObjectSnapshot(const FIrObjectSnapshot& Snapshot);

    /**
     * 计算字段大小
     * 根据字段类型索引和类型信息计算字段占用的字节数 
     * @param FieldTypeIndex 字段类型索引
     * @param Context 元数据上下文
     * @return 字段大小（字节），未知类型返回0
     */
    int32_t CalculateFieldSize(int32_t FieldTypeIndex, FIrMetadataContext* Context);

    /**
     * 判断字段类型是否为引用类型
     * @param FieldTypeIndex 字段类型索引
     * @param Context 元数据上下文
     * @return 是否为引用类型
     */
    bool IsFieldReferenceType(int32_t FieldTypeIndex, FIrMetadataContext* Context);

    /**
     * 判断字段类型是否为值类型
     * @param FieldTypeIndex 字段类型索引
     * @param Context 元数据上下文
     * @return 是否为值类型
     */
    bool IsFieldValueType(int32_t FieldTypeIndex, FIrMetadataContext* Context);

    /** 类型布局管理器 */
    FIrTypeLayoutManager* LayoutManager;
    /** UE Profiler 桥接器指针（非拥有） */
    FIrUEProfilerBridge* UEProfilerBridgePtr;
    /** 对象快照映射（对象指针 → 快照数据），用于回滚 */
    TMap<UIrObject*, FIrObjectSnapshot> ObjectSnapshots;
    /** 迁移器锁 */
    FCriticalSection MigratorLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
