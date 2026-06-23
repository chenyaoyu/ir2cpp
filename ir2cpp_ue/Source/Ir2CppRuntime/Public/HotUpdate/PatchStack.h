#pragma once

#include "CoreMinimal.h"
#include "IrDllFormat.h"

/**
 * 补丁链信息 
 * 记录补丁栈中每个补丁的版本和路径信息 
 */
struct FPatchChainInfo
{
    /** 补丁版本号 */
    uint64_t PatchVersion;
    /** 基线版本号 */
    uint64_t BaselineVersion;
    /** 补丁 DLL 路径 */
    FString PatchDllPath;

    /** 默认构造 */
    FPatchChainInfo()
        : PatchVersion(0)
        , BaselineVersion(0)
    {}
};

/**
 * 补丁栈条目 
 * 记录栈中每个补丁的完整信息 
 */
struct FPatchStackEntry
{
    /** 补丁版本号 */
    uint64_t PatchVersion;
    /** 基线版本号 */
    uint64_t BaselineVersion;
    /** 补丁 DLL 路径 */
    FString PatchDllPath;

    /** 默认构造 */
    FPatchStackEntry()
        : PatchVersion(0)
        , BaselineVersion(0)
    {}
};

/**
 * 补丁栈 
 * 管理有序的补丁加载链，支持栈式叠加和版本回滚 
 * 补丁栈保证加载顺序，从栈底到栈顶依次叠加 
 * 参考 HybridCLR 的热更新版本管理 
 */
class IR2CPPRUNTIME_API FIrPatchStack
{
public:
    /** 构造函数 */
    FIrPatchStack();
    /** 析构函数 */
    ~FIrPatchStack();

    /**
     * 压入补丁到栈顶 
     * 验证基线版本与当前栈顶版本匹配 
     * @param PatchVersion 补丁版本号 
     * @param PatchDllPath 补丁 DLL 路径 
     * @param BaselineVersion 基线版本号 
     * @param InPatchLoader 补丁加载器引用（用于加载补丁）
     * @return true 表示压入成功 
     */
    bool PushPatch(uint64_t PatchVersion, const FString& PatchDllPath,
        uint64_t BaselineVersion, class FIrPatchLoader* InPatchLoader);

    /**
     * 弹出栈顶补丁 
     * 调用 PatchLoader.UnloadPatch 卸载补丁 
     * @param InPatchLoader 补丁加载器引用（用于卸载补丁）
     * @return true 表示弹出成功 
     */
    bool PopPatch(class FIrPatchLoader* InPatchLoader);

    /**
     * 回滚到指定版本 
     * 从栈顶弹出所有版本高于 TargetVersion 的补丁 
     * @param TargetVersion 目标版本号（0 表示清空所有补丁）
     * @param InPatchLoader 补丁加载器引用（用于卸载补丁）
     * @return true 表示回滚成功 
     */
    bool PopToVersion(uint64_t TargetVersion, class FIrPatchLoader* InPatchLoader);

    /**
     * 获取补丁链（从栈底到栈顶的有序列表）
     * @return 补丁链信息数组 
     */
    TArray<FPatchChainInfo> GetPatchChain() const;

    /** 获取栈中补丁数量 */
    int32_t GetPatchCount() const;

    /** 检查栈是否为空 */
    bool IsEmpty() const;

    /** 获取当前栈顶版本号（0 表示空栈） */
    uint64_t GetTopVersion() const;

private:
    /** 补丁栈（从栈底到栈顶有序存储） */
    TArray<FPatchStackEntry> PatchStack;
    /** 线程安全锁 */
    mutable FCriticalSection StackLock;
};
