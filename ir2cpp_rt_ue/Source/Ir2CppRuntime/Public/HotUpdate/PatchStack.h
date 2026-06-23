#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMethodDef;
class FIrTypeDef;
class FIrPatchLoader;

/**
 * 补丁状态枚举
 */
enum class EIrPatchState : uint8_t
{
    Active = 0,       // 活跃状态，补丁已加载并生效
    RolledBack = 1,   // 已回滚，补丁已卸载
};

/**
 * 补丁栈节点结构
 * 记录一个补丁的完整信息，包括版本、基线、变更内容和状态
 */
struct FPatchStackNode
{
    /** 补丁版本号（唯一标识一个补丁） */
    uint64_t PatchVersion;
    /** 补丁 DLL 路径 */
    FString PatchDllPath;
    /** 基线版本号（此补丁基于哪个版本，0 表示基于原始基线） */
    uint64_t BasePatchVersion;
    /** 变更方法列表（方法名 → 原始 IR 代码备份） */
    TMap<FString, TArray<uint8>> ChangedMethodIrBackup;
    /** 变更方法列表（方法名 → 原始 IrCode 指针备份） */
    TMap<FString, uint8*> ChangedMethodIrPtrBackup;
    /** 变更方法列表（方法名 → 原始 IrCodeSize 备份） */
    TMap<FString, uint32_t> ChangedMethodIrSizeBackup;
    /** 变更方法列表（方法名 → 原始 bIsHotUpdate 标记备份） */
    TMap<FString, bool> ChangedMethodIsHotUpdateBackup;
    /** 变更方法列表（方法名 → 原始 Flags 备份） */
    TMap<FString, uint16_t> ChangedMethodFlagsBackup;
    /** 变更类型列表（类型名 → 原始布局备份，预留扩展） */
    TMap<FString, TArray<uint8>> ChangedTypeLayoutBackup;
    /** 新增的方法名列表（用于回滚时移除） */
    TArray<FString> AddedMethodNames;
    /** 被删除的方法名列表（用于回滚时恢复） */
    TArray<FString> DeletedMethodNames;
    /** 补丁加载时间戳 */
    int64_t LoadTimestamp;
    /** 补丁状态 */
    EIrPatchState State;

    /** 默认构造 */
    FPatchStackNode()
        : PatchVersion(0)
        , BasePatchVersion(0)
        , LoadTimestamp(0)
        , State(EIrPatchState::Active)
    {
    }
};

/**
 * 补丁链条目信息（用于 GetPatchChain 返回）
 * 描述补丁链中一个节点的摘要信息
 */
struct FPatchChainInfo
{
    /** 补丁版本号 */
    uint64_t PatchVersion;
    /** 补丁 DLL 路径 */
    FString PatchDllPath;
    /** 基线版本号 */
    uint64_t BasePatchVersion;
    /** 变更方法数量 */
    int32_t ChangedMethodCount;
    /** 变更类型数量 */
    int32_t ChangedTypeCount;
    /** 补丁加载时间戳 */
    int64_t LoadTimestamp;
    /** 补丁状态 */
    EIrPatchState State;
};

/**
 * 补丁栈管理器
 * 维护一个有序的补丁链表，支持多层补丁按顺序叠加加载和有序回滚
 * 补丁栈采用后进先出（LIFO）策略，新补丁叠加在栈顶，回滚时从栈顶开始
 */
class FIrPatchStack
{
public:
    /** 构造补丁栈管理器 */
    FIrPatchStack();
    /** 析构补丁栈管理器 */
    ~FIrPatchStack();

    /** 初始化补丁栈管理器 */
    bool Initialize();
    /** 关闭补丁栈管理器 */
    void Shutdown();

    /**
     * 在栈顶叠加新补丁
     * 校验新补丁的基线版本与当前栈顶版本匹配，加载补丁并应用变更
     * @param PatchVersion 新补丁版本号
     * @param PatchDllPath 补丁 DLL 路径
     * @param BasePatchVersion 基补丁版本号（0 表示基于原始基线）
     * @param PatchLoader 补丁加载器指针，用于实际加载补丁
     * @return 是否叠加成功
     */
    bool PushPatch(uint64_t PatchVersion, const FString& PatchDllPath,
                   uint64_t BasePatchVersion, FIrPatchLoader* PatchLoader);

    /**
     * 回滚栈顶补丁
     * 恢复栈顶补丁修改的所有方法，更新虚函数表，从栈中移除该补丁
     * @param PatchLoader 补丁加载器指针，用于实际回滚补丁
     * @return 是否回滚成功
     */
    bool PopPatch(FIrPatchLoader* PatchLoader);

    /**
     * 回滚到指定版本
     * 依次 Pop 直到达到目标版本
     * @param TargetVersion 目标版本号
     * @param PatchLoader 补丁加载器指针，用于实际回滚补丁
     * @return 是否回滚成功
     */
    bool PopToVersion(uint64_t TargetVersion, FIrPatchLoader* PatchLoader);

    /**
     * 获取当前补丁链信息
     * 返回从栈底到栈顶的所有补丁节点摘要
     */
    TArray<FPatchChainInfo> GetPatchChain() const;

    /**
     * 按版本号查找补丁
     * @param PatchVersion 补丁版本号
     * @return 补丁栈节点指针（未找到返回 nullptr）
     */
    const FPatchStackNode* GetPatchByVersion(uint64_t PatchVersion) const;

    /**
     * 检查指定版本是否已加载
     * @param PatchVersion 补丁版本号
     */
    bool IsVersionLoaded(uint64_t PatchVersion) const;

    /**
     * 获取当前基线版本号
     * 如果栈为空，返回 0（表示原始基线）
     * 否则返回栈顶补丁的版本号
     */
    uint64_t GetBaseVersion() const;

    /**
     * 获取补丁栈深度
     */
    int32_t GetStackDepth() const;

    /**
     * 记录方法变更到指定补丁节点
     * 由 PatchLoader 在应用方法变更时调用
     * @param PatchVersion 补丁版本号
     * @param MethodName 方法名
     * @param OriginalIrCode 原始 IR 代码备份
     * @param OriginalIrCodePtr 原始 IrCode 指针
     * @param OriginalIrCodeSize 原始 IrCodeSize
     * @param OriginalIsHotUpdate 原始 bIsHotUpdate 标记
     * @param OriginalFlags 原始 Flags
     */
    void RecordMethodChange(uint64_t PatchVersion, const FString& MethodName,
                            TArray<uint8>&& OriginalIrCode, uint8* OriginalIrCodePtr,
                            uint32_t OriginalIrCodeSize, bool OriginalIsHotUpdate,
                            uint16_t OriginalFlags);

    /**
     * 记录新增方法到指定补丁节点
     * @param PatchVersion 补丁版本号
     * @param MethodName 方法名
     */
    void RecordAddedMethod(uint64_t PatchVersion, const FString& MethodName);

    /**
     * 记录删除方法到指定补丁节点
     * @param PatchVersion 补丁版本号
     * @param MethodName 方法名
     */
    void RecordDeletedMethod(uint64_t PatchVersion, const FString& MethodName);

    /**
     * 记录类型变更到指定补丁节点
     * @param PatchVersion 补丁版本号
     * @param TypeName 类型名
     * @param OriginalLayout 原始布局备份
     */
    void RecordTypeChange(uint64_t PatchVersion, const FString& TypeName,
                          TArray<uint8>&& OriginalLayout);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 根据版本号查找补丁节点索引
     * @param PatchVersion 补丁版本号
     * @return 节点在栈中的索引（-1 表示未找到）
     */
    int32_t FindNodeIndex(uint64_t PatchVersion) const;

    /** 补丁栈（从栈底到栈顶的有序数组） */
    TArray<FPatchStackNode> PatchStack;
    /** 栈锁 */
    FCriticalSection StackLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
