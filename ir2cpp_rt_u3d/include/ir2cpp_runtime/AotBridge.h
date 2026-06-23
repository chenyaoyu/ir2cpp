#pragma once

#include "IrPlatform.h"
#include "IrRuntimeTypes.h"
#include <mutex>

namespace ir2cpp_runtime
{

    /**
     * AOT调用上下文结构
     * 保存AOT原生函数调用的参数和返回值，
     * 用于IR解释器与IL2CPP AOT原生代码之间的桥接
     */
    struct FIrAotCallContext
    {
        FIrRuntimeValue* Args;          /**< 参数数组指针 */
        int32_t ArgCount;               /**< 参数数量 */
        FIrRuntimeValue ReturnValue;     /**< 返回值 */
        void* CallerContext;             /**< 调用者上下文（栈帧指针等） */
        int32_t ResultCode;             /**< 调用结果码（0=正常，非0=异常） */

        /**
         * 默认构造函数
         */
        FIrAotCallContext()
            : Args(nullptr)
            , ArgCount(0)
            , CallerContext(nullptr)
            , ResultCode(0)
        {
            std::memset(&ReturnValue, 0, sizeof(ReturnValue));
        }
    };

    /**
     * IL2CPP运行时API函数指针类型定义
     * 用于动态加载IL2CPP运行时库，主动定位AOT方法
     * 使用void*代替Il2CppClass和MethodInfo等不透明类型，避免依赖IL2CPP头文件
     * 注意：标准IL2CPP API不导出 il2cpp_method_get_pointer，
     *       方法函数指针需通过宿主注册的扩展API或 MethodInfo 结构体偏移获取
     */
    typedef void* (*FnIl2cppDomainGet)();                                  /**< 获取默认域 */
    typedef const void** (*FnIl2cppDomainGetAssemblies)(void* domain, size_t* size); /**< 获取所有已加载程序集 */
    typedef const void* (*FnIl2cppAssemblyGetImage)(const void* assembly); /**< 获取程序集镜像 */
    typedef void* (*FnIl2cppClassFromName)(const void* image, const char* namespaze, const char* name); /**< 通过名称获取类 */
    typedef const void* (*FnIl2cppClassGetMethodFromName)(void* klass, const char* name, int argsCount); /**< 通过名称获取方法 */
    typedef void* (*FnIl2cppMethodGetPointer)(const void* method);         /**< 获取方法函数指针（扩展API，需宿主注册） */
    typedef const char* (*FnIl2cppClassGetName)(void* klass);              /**< 获取类名 */
    typedef const char* (*FnIl2cppClassGetNamespace)(void* klass);         /**< 获取类命名空间 */

    /**
     * AOT桥接器
     * 连接IR解释器执行与IL2CPP AOT原生代码，
     * 提供AOT方法的注册、解析和调用功能
     * 支持两种AOT方法定位方式：
     *   1. 被动注册：宿主通过RegisterAotMethod手动注册
     *   2. 主动定位：通过IL2CPP运行时API动态查找（推荐）
     * 线程安全，所有公共方法通过互斥锁保护
     */
    class FIrAotBridge
    {
    public:
        /**
         * 初始化AOT桥接器，注册内置AOT函数
         * @return true表示初始化成功
         */
        bool Initialize();

        /**
         * 关闭AOT桥接器，清理所有注册信息
         */
        void Shutdown();

        /**
         * 通过名称注册AOT方法
         * @param MethodName 方法名称
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @param FunctionPtr 原生函数指针
         * @return true表示注册成功
         */
        bool RegisterAotMethod(const FString& MethodName, const FString& TypeName,
            const FString& Namespace, void* FunctionPtr);

        /**
         * 通过元数据令牌注册AOT方法
         * @param Token 元数据令牌
         * @param FunctionPtr 原生函数指针
         * @return true表示注册成功
         */
        bool RegisterAotMethodByToken(uint32_t Token, void* FunctionPtr);

        /**
         * 通过方法索引解析AOT方法到原生函数指针
         * @param MethodIndex 方法定义索引
         * @return 原生函数指针，未找到返回nullptr
         */
        void* ResolveAotMethod(int32_t MethodIndex);

        /**
         * 通过名称解析AOT方法到原生函数指针
         * 查找顺序：名称映射缓存 -> IL2CPP运行时API主动定位 -> 失败
         * @param MethodName 方法名称
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @return 原生函数指针，未找到返回nullptr
         */
        void* ResolveAotMethodByName(const FString& MethodName, const FString& TypeName,
            const FString& Namespace);

        /**
         * 通过IL2CPP运行时API主动定位AOT方法（版本 3 新增）
         * 动态调用il2cpp_class_from_name和il2cpp_class_get_method_from_name查找方法
         * @param MethodName 方法名称
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @param ParamCount 参数数量（用于区分重载，-1表示不限制）
         * @return 原生函数指针，未找到返回nullptr
         */
        void* ResolveAotMethodFromIl2cpp(const FString& MethodName, const FString& TypeName,
            const FString& Namespace, int32_t ParamCount);

        /**
         * 检查IL2CPP运行时API是否可用
         * @return true表示IL2CPP API已成功加载
         */
        bool IsIl2cppApiAvailable() const;

        /**
         * 宿主注册扩展API：注册获取方法函数指针的回调（版本 3 新增）
         * 由于标准IL2CPP API不导出 il2cpp_method_get_pointer，
         * 宿主可通过此方法注册自定义的函数指针获取回调
         * @param MethodPointerResolver 回调函数，参数为Method指针，返回方法函数指针
         */
        void RegisterMethodPointerResolver(FnIl2cppMethodGetPointer MethodPointerResolver);

        /**
         * 宿主注册扩展API：注册MethodInfo结构体中methodPointer字段的偏移量
         * 当宿主知道IL2CPP内部结构布局时，可通过偏移量直接访问methodPointer
         * @param Offset methodPointer字段在MethodInfo结构体中的偏移量
         */
        void RegisterMethodPointerOffset(int32_t Offset);

        /**
         * 调用AOT原生函数
         * 将FIrRuntimeValue参数转换为原生格式，调用函数指针，转换结果返回
         * @param FunctionPtr 原生函数指针
         * @param Args 参数数组
         * @param ArgCount 参数数量
         * @param OutResult 输出返回值
         * @return 0表示正常返回，非0表示异常退出
         */
        int32_t CallAotMethod(void* FunctionPtr, FIrRuntimeValue* Args, int32_t ArgCount,
            FIrRuntimeValue& OutResult);

        /**
         * 检查方法是否为AOT方法
         * @param MethodIndex 方法定义索引
         * @return true表示为AOT方法
         */
        bool IsAotMethod(int32_t MethodIndex);

        /**
         * 获取已注册的AOT方法数量
         * @return AOT方法数量
         */
        int32_t GetAotMethodCount();

    private:
        /**
         * 构建方法全限定名键
         * 格式为 "Namespace.TypeName::MethodName"
         * @param MethodName 方法名称
         * @param TypeName 类型名称
         * @param Namespace 命名空间
         * @return 全限定名键
         */
        static FString BuildMethodKey(const FString& MethodName, const FString& TypeName,
            const FString& Namespace);

        /**
         * 尝试动态加载IL2CPP运行时API（版本 3 新增）
         * 从GameAssembly.dll/UnityPlayer.dll（Windows）或主程序符号表（Linux/macOS）加载
         * 加载成功后bIl2cppApiAvailable_为true
         */
        void TryLoadIl2cppApis();

        /**
         * 在所有已加载的IL2CPP程序集镜像中查找类型
         * 遍历il2cpp_domain_get_assemblies返回的程序集列表，
         * 对每个程序集调用il2cpp_class_from_name查找类型
         * @param Namespace 命名空间
         * @param TypeName 类型名称
         * @return Il2CppClass指针，未找到返回nullptr
         */
        void* FindIl2cppClass(const FString& Namespace, const FString& TypeName);

        /** 按名称注册的AOT方法映射（全限定名 -> 函数指针） */
        TMap<FString, void*> NameToFunctionMap_;

        /** 按令牌注册的AOT方法映射（元数据令牌 -> 函数指针） */
        TMap<uint32_t, void*> TokenToFunctionMap_;

        /** 按方法索引注册的AOT方法映射（方法索引 -> 函数指针） */
        TMap<int32_t, void*> IndexToFunctionMap_;

        /** IL2CPP运行时API函数指针 */
        FnIl2cppDomainGet Il2cppDomainGetFn_ = nullptr;                     /**< il2cpp_domain_get */
        FnIl2cppDomainGetAssemblies Il2cppDomainGetAssembliesFn_ = nullptr; /**< il2cpp_domain_get_assemblies */
        FnIl2cppAssemblyGetImage Il2cppAssemblyGetImageFn_ = nullptr;       /**< il2cpp_assembly_get_image */
        FnIl2cppClassFromName Il2cppClassFromNameFn_ = nullptr;             /**< il2cpp_class_from_name */
        FnIl2cppClassGetMethodFromName Il2cppClassGetMethodFromNameFn_ = nullptr; /**< il2cpp_class_get_method_from_name */
        FnIl2cppMethodGetPointer Il2cppMethodGetPointerFn_ = nullptr;       /**< il2cpp_method_get_pointer（扩展API，需宿主注册） */

        /** IL2CPP API是否可用 */
        bool bIl2cppApiAvailable_ = false;

        /** MethodInfo结构体中methodPointer字段的偏移量（-1表示未设置） */
        int32_t MethodPointerOffset_ = -1;

        /** 类型查找缓存（全限定名 -> Il2CppClass指针），避免重复遍历程序集 */
        TMap<FString, void*> ClassCache_;

        /** 线程安全互斥锁 */
        mutable std::mutex Mutex_;

        /** 是否已初始化 */
        bool bInitialized_ = false;
    };

} // namespace ir2cpp_runtime
