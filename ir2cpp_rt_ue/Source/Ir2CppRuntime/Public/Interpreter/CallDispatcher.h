#pragma once

#include "CoreMinimal.h"

class FIrMethodDef;
class FIrTypeDef;
class FIrMetadataContext;
class FIrInterpreter;
class FIrCrossDomainCallManager;
class FIrInlineCacheManager;

/**
 * 调用分派器
 * 负责热更新方法间调用和 AOT 方法回调的分派
 * 参考 libil2cpp InvokerMethod 
 */
class FIrCallDispatcher
{
public:
    /** 构造调用分派器 */
    FIrCallDispatcher();
    /** 析构调用分派器 */
    ~FIrCallDispatcher();

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);
    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext);
    /** 设置跨域调用管理器 */
    void SetCrossDomainCallManager(FIrCrossDomainCallManager* InManager);
    /** 设置内联缓存管理器（用于多态内联缓存查找） */
    void SetInlineCacheManager(FIrInlineCacheManager* InManager);

    /** 调用热更新方法（通过方法定义） */
    bool CallHotUpdateMethod(FIrMethodDef* Method, void** Args, int32_t ArgCount, void** RetValue);

    /** 调用 AOT 方法（通过函数指针） */
    bool CallAotMethod(void* FnPtr, void** Args, int32_t ArgCount, void** RetValue);

    /** 调用 Unreal 反射函数（通过 UFunction） */
    bool CallUeFunction(UFunction* Function, void** Args, int32_t ArgCount, void** RetValue);

    /** 虚函数调用分派（通过虚表槽位） */
    FIrMethodDef* DispatchVirtualCall(FIrTypeDef* Type, int32_t SlotIndex);

    /**
     * 带内联缓存的虚函数调用分派
     * 先查内联缓存，缓存未命中时走原有vtable查找逻辑，查找成功后更新缓存
     * @param Type 接收者类型定义
     * @param SlotIndex 虚表槽位索引
     * @param CallSiteId 调用点ID（用于缓存键）
     * @param ReceiverTypeId 接收者类型ID
     * @return 实际调用的方法定义
     */
    FIrMethodDef* DispatchVirtualCallWithCache(FIrTypeDef* Type, int32_t SlotIndex,
                                                uint32_t CallSiteId, uint32_t ReceiverTypeId);

    /**
     * 跨域调用分派
     * 检查调用方向（AOT方法 vs 热更新方法），如果是跨域调用则使用CrossDomainCallManager获取wrapper
     * @param CallerMethodId 调用者方法ID（-1表示AOT代码发起的调用）
     * @param CalleeMethodId 被调用方法ID
     * @param ThisPtr this指针（静态方法为null）
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @return 调用是否成功
     */
    bool DispatchCall(int32_t CallerMethodId, int32_t CalleeMethodId, void* ThisPtr, void** Args, int32_t ArgCount, void** RetValue);

    /**
     * 判断方法是否为热更新方法
     * @param MethodId 方法ID
     * @return 是否热更新方法
     */
    bool IsHotUpdateMethod(int32_t MethodId) const;

    /** 获取分派错误信息 */
    FString GetLastError() const;

private:
    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 跨域调用管理器 */
    FIrCrossDomainCallManager* CrossDomainManager;
    /** 内联缓存管理器（非拥有，由 HotUpdateManager 拥有） */
    FIrInlineCacheManager* InlineCacheManager;
    /** 最后的错误信息 */
    FString LastError;
};
