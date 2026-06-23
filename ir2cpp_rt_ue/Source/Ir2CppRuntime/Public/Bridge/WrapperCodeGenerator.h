#pragma once

#include "CoreMinimal.h"
#include "Bridge/CrossDomainCallManager.h"

class FIrMethodDef;
class FIrInterpreter;
class FIrMetadataContext;

/**
 * Wrapper代码生成器
 * 负责生成跨域调用所需的wrapper函数（适配器函数）
 * 支持AOT→热更新、热更新→AOT、装箱/拆箱thunk的生成
 * 参考 HybridCLR 的 Instinct/Adapter 生成机制
 */
class FIrWrapperCodeGenerator
{
public:
    /** 构造Wrapper代码生成器 */
    FIrWrapperCodeGenerator();
    /** 析构Wrapper代码生成器 */
    ~FIrWrapperCodeGenerator();

    /** 初始化代码生成器 */
    bool Initialize();
    /** 关闭代码生成器 */
    void Shutdown();

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);
    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext);
    /** 设置跨域调用管理器（用于装箱/拆箱回调） */
    void SetCrossDomainCallManager(FIrCrossDomainCallManager* InManager);

    /**
     * 生成AOT→热更新wrapper
     * 创建一个原生函数，内部设置StackFrame，将参数压入栈，调用Interpreter::Execute
     * @param MethodDef 热更新方法定义
     * @return 生成的wrapper信息（NativeFunctionPtr字段为生成的函数指针）
     */
    FIrWrapperInfo GenerateAotToHotUpdateWrapper(FIrMethodDef* MethodDef);

    /**
     * 生成热更新→AOTwrapper
     * 创建一个IR调用序列，从栈帧提取参数，调用原生函数指针
     * @param MethodDef AOT方法定义
     * @param NativePtr AOT方法的原生函数指针
     * @return 生成的wrapper信息
     */
    FIrWrapperInfo GenerateHotUpdateToAotWrapper(FIrMethodDef* MethodDef, void* NativePtr);

    /**
     * 生成装箱thunk
     * 将值类型数据装箱为引用类型对象
     * @param TypeId 值类型ID
     * @return 生成的wrapper信息（NativeFunctionPtr字段为thunk函数指针）
     */
    FIrWrapperInfo GenerateBoxThunk(int32_t TypeId);

    /**
     * 生成拆箱thunk
     * 将引用类型对象拆箱为值类型数据
     * @param TypeId 值类型ID
     * @return 生成的wrapper信息（NativeFunctionPtr字段为thunk函数指针）
     */
    FIrWrapperInfo GenerateUnboxThunk(int32_t TypeId);

    /**
     * 分配可执行内存
     * 使用mmap(VirtualAlloc)申请可执行权限的内存区域
     * 注意：iOS上W^X限制，需要使用JIT权限申请或fallback到解释执行
     * @param Size 需要分配的字节数
     * @return 内存起始地址（失败返回nullptr）
     */
    void* AllocateExecutableMemory(int32_t Size);

    /**
     * 释放可执行内存
     * @param Ptr 内存起始地址
     * @param Size 内存大小
     */
    void FreeExecutableMemory(void* Ptr, int32_t Size);

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 生成的wrapper上下文
     * 保存wrapper调用所需的运行时上下文信息
     */
    struct FWrapperContext
    {
        /** 目标方法定义 */
        FIrMethodDef* MethodDef;
        /** 解释器实例 */
        FIrInterpreter* Interpreter;
        /** 跨域调用管理器 */
        FIrCrossDomainCallManager* Manager;
        /** 是否为AOT→热更新方向 */
        bool bIsAotToHotUpdate;
        /** AOT原生函数指针（热更新→AOT方向使用） */
        void* NativePtr;
    };

    /**
     * AOT→热更新wrapper函数入口
     * 由代码生成器创建的wrapper调用此静态函数完成实际调用
     * @param Context wrapper上下文指针
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     */
    static void AotToHotUpdateThunk(FWrapperContext* Context, void** Args, int32_t ArgCount, void* RetValue);

    /**
     * 热更新→AOTwrapper函数入口
     * 由代码生成器创建的wrapper调用此静态函数完成实际调用
     * @param Context wrapper上下文
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     */
    static void HotUpdateToAotThunk(FWrapperContext* Context, void** Args, int32_t ArgCount, void* RetValue);

    /**
     * 装箱thunk函数入口
     * @param Context wrapper上下文
     * @param Value 值类型数据指针
     * @param Size 数据大小
     * @return 装箱后的引用指针
     */
    static void* BoxThunk(FWrapperContext* Context, void* Value, int32_t Size);

    /**
     * 拆箱thunk函数入口
     * @param Context wrapper上下文
     * @param BoxedPtr 装箱引用指针
     * @param OutValue 输出值类型数据缓冲区
     * @param Size 数据大小
     */
    static void UnboxThunk(FWrapperContext* Context, void* BoxedPtr, void* OutValue, int32_t Size);

    /**
     * 创建wrapper上下文
     * @param MethodDef 方法定义
     * @param bIsAotToHotUpdate 是否为AOT→热更新方向
     * @param NativePtr AOT原生函数指针
     * @return 上下文指针
     */
    FWrapperContext* CreateWrapperContext(FIrMethodDef* MethodDef, bool bIsAotToHotUpdate, void* NativePtr);

    /**
     * 销毁wrapper上下文
     * @param Context 上下文指针
     */
    void DestroyWrapperContext(FWrapperContext* Context);

    /**
     * 推断wrapper类型
     * @param MethodDef 方法定义
     * @param Direction 调用方向
     * @return wrapper类型
     */
    EIrWrapperType InferWrapperType(FIrMethodDef* MethodDef, EIrCallDirection Direction) const;

    /**
     * 收集需要装箱的参数索引
     * @param MethodDef 方法定义
     * @return 参数索引列表
     */
    TArray<int32_t> CollectBoxedParamIndices(FIrMethodDef* MethodDef) const;

    /**
     * 判断返回值是否为值类型
     * @param MethodDef 方法定义
     * @return 是否值类型返回
     */
    bool IsValueTypeReturn(FIrMethodDef* MethodDef) const;

    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** 跨域调用管理器 */
    FIrCrossDomainCallManager* CrossDomainManager;
    /** 已分配的wrapper上下文列表（用于析构时清理） */
    TArray<FWrapperContext*> AllocatedContexts;
    /** 已分配的可执行内存块（地址 → 大小） */
    TMap<void*, int32_t> AllocatedMemoryBlocks;
    /** 代码生成器锁 */
    FCriticalSection GeneratorLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
