#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMethodDef;
class FIrInterpreter;
class FIrMetadataContext;
class FIrWrapperCodeGenerator;

/**
 * 跨域调用方向枚举
 * 标识调用源与调用目标所在的代码域
 */
enum class EIrCallDirection : uint8_t
{
    AotToHotUpdate = 0,       // AOT代码调用热更新方法 
    HotUpdateToAot = 1,       // 热更新代码调用AOT方法 
    HotUpdateToHotUpdate = 2, // 热更新代码间调用（同域优化） 
};

/**
 * Wrapper类型枚举
 * 标识生成的wrapper函数的转换类型
 */
enum class EIrWrapperType : uint8_t
{
    DirectCall = 0,  // 直接调用（同调用约定，无需转换） 
    BoxThunk = 1,    // 装箱thunk（值类型→引用类型） 
    UnboxThunk = 2,  // 拆箱thunk（引用类型→值类型） 
    AdapterCall = 3, // 适配器调用（调用约定不同） 
};

/**
 * Wrapper信息结构
 * 存储已生成的跨域调用wrapper的完整信息
 */
struct FIrWrapperInfo
{
    /** Wrapper唯一ID */
    int32_t WrapperId = -1;
    /** 调用方向 */
    EIrCallDirection Direction = EIrCallDirection::AotToHotUpdate;
    /** Wrapper类型 */
    EIrWrapperType WrapperType = EIrWrapperType::DirectCall;
    /** 目标方法ID */
    int32_t MethodId = -1;
    /** 方法名 */
    FString MethodName;
    /** 生成的原生函数指针 */
    void* NativeFunctionPtr = nullptr;
    /** 参数数量 */
    int32_t ParamCount = 0;
    /** 是否有返回值 */
    bool bHasReturn = false;
    /** 返回值是否为值类型 */
    bool bIsValueTypeReturn = false;
    /** 需要装箱的参数索引列表 */
    TArray<int32_t> BoxedParamIndices;

    /** 默认构造 */
    FIrWrapperInfo() = default;
};

/**
 * Wrapper统计信息结构
 * 汇总当前已生成wrapper的数量分布
 */
struct FIrWrapperStats
{
    /** 总wrapper数 */
    int32_t TotalWrappers = 0;
    /** AOT→热更新wrapper数 */
    int32_t AotToHotUpdateCount = 0;
    /** 热更新→AOTwrapper数 */
    int32_t HotUpdateToAotCount = 0;
    /** 直接调用数 */
    int32_t DirectCallCount = 0;
    /** 装箱thunk数 */
    int32_t BoxThunkCount = 0;
    /** 缓存命中数 */
    int32_t CacheHitCount = 0;

    /** 默认构造 */
    FIrWrapperStats() = default;
};

/**
 * 跨域调用管理器
 * 负责AOT代码与热更新代码之间的高效wrapper生成、缓存与调用分派
 * 参考 HybridCLR 的跨域调用适配机制，提供参数传递、调用约定转换、异常传播支持
 */
class FIrCrossDomainCallManager
{
public:
    /** 构造跨域调用管理器 */
    FIrCrossDomainCallManager();
    /** 析构跨域调用管理器 */
    ~FIrCrossDomainCallManager();

    /** 初始化跨域调用管理器 */
    bool Initialize();
    /** 关闭跨域调用管理器 */
    void Shutdown();

    /** 设置解释器实例 */
    void SetInterpreter(FIrInterpreter* InInterpreter);
    /** 设置元数据上下文 */
    void SetMetadataContext(FIrMetadataContext* InContext);

    /**
     * 获取或创建wrapper
     * 根据方法ID和调用方向查询缓存，未命中则生成新的wrapper
     * @param MethodId 目标方法ID
     * @param Direction 调用方向
     * @return wrapper信息指针（失败返回nullptr）
     */
    const FIrWrapperInfo* GetOrCreateWrapper(int32_t MethodId, EIrCallDirection Direction);

    /**
     * 创建AOT→热更新wrapper
     * 让原生C++代码能直接调用热更新方法
     * @param MethodId 热更新方法ID
     * @return wrapper信息指针（失败返回nullptr）
     */
    const FIrWrapperInfo* GetOrCreateAotToHotUpdateWrapper(int32_t MethodId);

    /**
     * 创建热更新→AOTwrapper
     * 让IR代码能高效调用原生方法
     * @param MethodId AOT方法ID
     * @return wrapper信息指针（失败返回nullptr）
     */
    const FIrWrapperInfo* GetOrCreateHotUpdateToAotWrapper(int32_t MethodId);

    /**
     * 生成原生wrapper函数
     * 根据方法定义和调用方向生成对应的wrapper
     * @param MethodDef 方法定义
     * @param Direction 调用方向
     * @return 生成的wrapper信息（失败返回空wrapper）
     */
    FIrWrapperInfo GenerateNativeWrapper(FIrMethodDef* MethodDef, EIrCallDirection Direction);

    /**
     * 通过wrapper调用
     * 使用已生成的wrapper执行跨域调用
     * @param WrapperId wrapper唯一ID
     * @param ThisPtr this指针（静态方法为null）
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @return 调用是否成功
     */
    bool InvokeWrapper(int32_t WrapperId, void* ThisPtr, void** Args, int32_t ArgCount, void* RetValue);

    /**
     * 注册AOT方法的原生指针
     * @param MethodId 方法ID
     * @param NativePtr 原生函数指针
     * @return 注册是否成功
     */
    bool RegisterAotMethod(int32_t MethodId, void* NativePtr);

    /**
     * 查找AOT方法原生指针
     * @param MethodId 方法ID
     * @return 原生函数指针（未找到返回nullptr）
     */
    void* FindAotMethodPtr(int32_t MethodId) const;

    /** 获取所有wrapper */
    const TMap<uint64_t, FIrWrapperInfo>& GetAllWrappers() const;

    /** 清除所有wrapper */
    void ClearWrappers();

    /** 获取wrapper统计 */
    FIrWrapperStats GetWrapperStats() const;

    /**
     * 将值类型装箱为引用
     * @param Value 值类型数据指针
     * @param TypeId 类型ID
     * @param Size 数据大小
     * @return 装箱后的引用指针（失败返回nullptr）
     */
    void* BoxValue(void* Value, int32_t TypeId, int32_t Size);

    /**
     * 将引用拆箱为值类型
     * @param BoxedPtr 装箱引用指针
     * @param TypeId 类型ID
     * @param OutValue 输出值类型数据缓冲区
     * @param Size 数据大小
     * @return 拆箱是否成功
     */
    bool UnboxValue(void* BoxedPtr, int32_t TypeId, void* OutValue, int32_t Size);

    /**
     * 判断是否值类型
     * @param TypeId 类型ID
     * @return 是否值类型
     */
    bool IsValueType(int32_t TypeId) const;

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 根据方法ID查找方法定义
     * @param MethodId 方法ID
     * @return 方法定义指针（未找到返回nullptr）
     */
    FIrMethodDef* FindMethodDef(int32_t MethodId) const;

    /**
     * 生成wrapper缓存键
     * @param MethodId 方法ID
     * @param Direction 调用方向
     * @return 缓存键
     */
    static uint64_t MakeWrapperCacheKey(int32_t MethodId, EIrCallDirection Direction);

    /**
     * 推断wrapper类型
     * 根据方法定义和调用方向推断应使用的wrapper类型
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

    /** 解释器实例 */
    FIrInterpreter* Interpreter;
    /** 元数据上下文 */
    FIrMetadataContext* MetadataContext;
    /** Wrapper代码生成器 */
    FIrWrapperCodeGenerator* CodeGenerator;
    /** Wrapper缓存（缓存键 → wrapper信息） */
    TMap<uint64_t, FIrWrapperInfo> WrapperCache;
    /** Wrapper ID到缓存键的反向映射 */
    TMap<int32_t, uint64_t> WrapperIdToKey;
    /** AOT方法原生指针注册表（方法ID → 函数指针） */
    TMap<int32_t, void*> AotMethodPtrRegistry;
    /** 下一个wrapper ID */
    int32_t NextWrapperId;
    /** 管理器锁 */
    FCriticalSection ManagerLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
    /** 可变统计：缓存命中数（mutable以支持const方法） */
    mutable int32_t CacheHitCount;
};
