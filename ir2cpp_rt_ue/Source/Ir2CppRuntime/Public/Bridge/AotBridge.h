#pragma once

#include "CoreMinimal.h"
#include "ThreadSafety/IrCriticalSection.h"

class FIrMethodDef;

/**
 * AOT 方法调用约定枚举
 * 修复 P0-6：标记 AOT 方法的调用约定，避免不安全的函数指针转换
 */
enum class EIrCallConvention : uint8_t
{
    /** 通用调用约定：void(*)(void**, void**)，参数和返回值通过指针数组传递
     *  这是 ir2cpp 编译器生成的 AOT 方法的标准调用约定 */
    Generic = 0,
    /** 原生 C++ 调用约定：直接按 C++ ABI 传递参数
     *  当前版本不支持，调用时会返回错误 */
    Native = 1,
    /** 未知调用约定 */
    Unknown = 0xFF,
};

/**
 * AOT 方法签名信息
 * 存储 AOT 方法的函数签名，用于调用约定适配
 */
struct FIrAotMethodSignature
{
    /** 方法名 */
    FString MethodName;
    /** 返回值类型大小（字节） */
    int32_t ReturnSize;
    /** 参数类型大小数组（字节） */
    TArray<int32_t> ParamSizes;
    /** 参数数量 */
    int32_t ParamCount;
    /** 是否有返回值 */
    bool bHasReturnValue;
    /** 是否为实例方法（第一个参数为 this 指针） */
    bool bIsInstance;
    /** 调用约定
     *  修复 P0-6：记录 AOT 方法的调用约定，避免不安全的函数指针转换
     *  默认为 Generic（void(*)(void**, void**)），与 ir2cpp 编译器生成的 AOT 方法一致 */
    EIrCallConvention CallConvention;

    /** 默认构造 */
    FIrAotMethodSignature()
        : ReturnSize(0)
        , ParamCount(0)
        , bHasReturnValue(false)
        , bIsInstance(false)
        , CallConvention(EIrCallConvention::Generic)
    {
    }
};

/**
 * AOT 方法注册条目
 * 存储已注册的 AOT 方法的完整信息
 */
struct FIrAotMethodEntry
{
    /** 方法名 */
    FString MethodName;
    /** AOT 函数指针 */
    void* FnPtr;
    /** 方法签名信息 */
    FIrAotMethodSignature Signature;
    /** 是否已注册 */
    bool bRegistered;

    /** 默认构造 */
    FIrAotMethodEntry()
        : FnPtr(nullptr)
        , bRegistered(false)
    {
    }
};

/**
 * AOT 方法桥接器
 * 负责 AOT 函数指针注册、方法调用适配、反向调用桥接
 * 使解释器代码能够调用 AOT 原生方法，同时支持 AOT 代码回调热更新方法
 */
class FIrAotBridge
{
public:
    /** 构造 AOT 桥接器 */
    FIrAotBridge();
    /** 析构 AOT 桥接器 */
    ~FIrAotBridge();

    /** 初始化 AOT 桥接器 */
    bool Initialize();
    /** 关闭 AOT 桥接器 */
    void Shutdown();

    /**
     * 注册 AOT 方法
     * @param MethodName 方法名（全局唯一标识）
     * @param FnPtr AOT 函数指针
     * @param Signature 方法签名信息
     * @return 注册是否成功
     */
    bool RegisterAotMethod(const FString& MethodName, void* FnPtr, const FIrAotMethodSignature& Signature);

    /**
     * 注销 AOT 方法
     * @param MethodName 方法名
     * @return 注销是否成功
     */
    bool UnregisterAotMethod(const FString& MethodName);

    /**
     * 查找 AOT 方法
     * @param MethodName 方法名
     * @return AOT 方法注册条目指针（未找到返回 nullptr）
     */
    const FIrAotMethodEntry* FindAotMethod(const FString& MethodName) const;

    /**
     * 通过函数指针调用 AOT 方法
     * 将 IR 参数转换为 AOT 调用约定，执行原生方法调用
     * @param MethodName 方法名
     * @param Args 参数数组（void* 数组）
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @return 调用是否成功
     */
    bool InvokeAotMethod(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue);

    /**
     * 通过函数指针直接调用 AOT 方法（已知函数指针时使用）
     * @param FnPtr 函数指针
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @param Signature 方法签名
     * @return 调用是否成功
     */
    bool InvokeAotMethodByPtr(void* FnPtr, void** Args, int32_t ArgCount, void** RetValue, const FIrAotMethodSignature& Signature);

    /**
     * 设置反向调用回调
     * 当 AOT 代码需要调用热更新方法时，通过此回调桥接到解释器
     * @param Callback 反向调用回调函数
     */
    using FReverseCallCallback = bool(*)(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue);
    void SetReverseCallCallback(FReverseCallCallback Callback);

    /**
     * 反向调用（AOT 代码调用热更新方法）
     * @param MethodName 热更新方法名
     * @param Args 参数数组
     * @param ArgCount 参数数量
     * @param RetValue 返回值指针
     * @return 调用是否成功
     */
    bool ReverseCall(const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue);

    /** 获取已注册的 AOT 方法数量 */
    int32_t GetRegisteredMethodCount() const;

    /** 获取所有已注册的方法名列表 */
    TArray<FString> GetRegisteredMethodNames() const;

    /** 清空所有注册 */
    void Clear();

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /**
     * 将 IR 参数适配为 AOT 调用约定
     * 根据 AOT 方法签名将 void** 参数数组转换为原生调用栈布局
     * @param Entry AOT 方法注册条目
     * @param Args IR 参数数组
     * @param ArgCount 参数数量
     * @param OutNativeArgs 输出的原生参数数组
     * @return 适配是否成功
     */
    bool AdaptIrArgsToAotCall(const FIrAotMethodEntry& Entry, void** Args, int32_t ArgCount, TArray<void*>& OutNativeArgs);

    /** AOT 方法注册表（方法名 → 注册条目） */
    TMap<FString, FIrAotMethodEntry> AotMethodRegistry;
    /** 反向调用回调 */
    FReverseCallCallback ReverseCallback;
    /** 桥接器锁 */
    FCriticalSection BridgeLock;
    /** 是否已初始化 */
    bool bInitialized;
    /** 最后的错误信息 */
    FString LastError;
};
