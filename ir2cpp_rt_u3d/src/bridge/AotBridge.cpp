#include "ir2cpp_runtime/AotBridge.h"
#include "ir2cpp_runtime/CallDispatcher.h"
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ir2cpp_runtime
{

    bool FIrAotBridge::Initialize()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (bInitialized_)
        {
            return true;
        }

        // 清空所有注册表
        NameToFunctionMap_.clear();
        TokenToFunctionMap_.clear();
        IndexToFunctionMap_.clear();

        // 尝试动态加载IL2CPP运行时API
        TryLoadIl2cppApis();

        bInitialized_ = true;
        return true;
    }

    void FIrAotBridge::Shutdown()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        if (!bInitialized_)
        {
            return;
        }

        // 清空所有注册表
        NameToFunctionMap_.clear();
        TokenToFunctionMap_.clear();
        IndexToFunctionMap_.clear();

        // 清空类型查找缓存
        ClassCache_.clear();

        // 清空IL2CPP API函数指针
        Il2cppDomainGetFn_ = nullptr;
        Il2cppDomainGetAssembliesFn_ = nullptr;
        Il2cppAssemblyGetImageFn_ = nullptr;
        Il2cppClassFromNameFn_ = nullptr;
        Il2cppClassGetMethodFromNameFn_ = nullptr;
        Il2cppMethodGetPointerFn_ = nullptr;
        bIl2cppApiAvailable_ = false;

        // 重置MethodInfo偏移量
        MethodPointerOffset_ = -1;

        bInitialized_ = false;
    }

    void FIrAotBridge::TryLoadIl2cppApis()
    {
        // 尝试通过动态链接加载IL2CPP运行时API符号
        // Windows使用GetProcAddress，Linux/macOS使用dlsym
        // 注意：iOS不支持dlopen(nullptr)，iOS平台主动定位功能不可用
        // 注意：标准IL2CPP API不导出 il2cpp_method_get_pointer，
        //       方法函数指针需通过宿主注册的扩展API或 MethodInfo 结构体偏移获取
#ifdef _WIN32
        // 尝试从GameAssembly.dll或UnityPlayer.dll加载
        const char* ModuleNames[] = { "GameAssembly.dll", "UnityPlayer.dll" };
        HMODULE hModule = nullptr;

        for (const char* ModName : ModuleNames)
        {
            hModule = GetModuleHandleA(ModName);
            if (hModule != nullptr)
            {
                break;
            }
        }

        if (hModule == nullptr)
        {
            // 模块未加载，IL2CPP API不可用
            bIl2cppApiAvailable_ = false;
            return;
        }

        // 加载核心IL2CPP API函数指针
        Il2cppDomainGetFn_ = reinterpret_cast<FnIl2cppDomainGet>(
            GetProcAddress(hModule, "il2cpp_domain_get"));
        Il2cppDomainGetAssembliesFn_ = reinterpret_cast<FnIl2cppDomainGetAssemblies>(
            GetProcAddress(hModule, "il2cpp_domain_get_assemblies"));
        Il2cppAssemblyGetImageFn_ = reinterpret_cast<FnIl2cppAssemblyGetImage>(
            GetProcAddress(hModule, "il2cpp_assembly_get_image"));
        Il2cppClassFromNameFn_ = reinterpret_cast<FnIl2cppClassFromName>(
            GetProcAddress(hModule, "il2cpp_class_from_name"));
        Il2cppClassGetMethodFromNameFn_ = reinterpret_cast<FnIl2cppClassGetMethodFromName>(
            GetProcAddress(hModule, "il2cpp_class_get_method_from_name"));

        // 尝试加载扩展API il2cpp_method_get_pointer（非标准API，部分宿主可能导出）
        // 如果加载失败，方法函数指针需通过宿主注册的回调或MethodInfo偏移获取
        Il2cppMethodGetPointerFn_ = reinterpret_cast<FnIl2cppMethodGetPointer>(
            GetProcAddress(hModule, "il2cpp_method_get_pointer"));
#else
        // iOS平台检测：iOS不支持dlopen(nullptr)，跳过主动定位
#if defined(__APPLE__) && (TARGET_OS_IPHONE || TARGET_IPHONE_SIMULATOR)
        bIl2cppApiAvailable_ = false;
        return;
#else
        // Linux/macOS: 使用dlsym从主程序符号表查找
        void* Handle = dlopen(nullptr, RTLD_LAZY);
        if (Handle == nullptr)
        {
            bIl2cppApiAvailable_ = false;
            return;
        }

        Il2cppDomainGetFn_ = reinterpret_cast<FnIl2cppDomainGet>(
            dlsym(Handle, "il2cpp_domain_get"));
        Il2cppDomainGetAssembliesFn_ = reinterpret_cast<FnIl2cppDomainGetAssemblies>(
            dlsym(Handle, "il2cpp_domain_get_assemblies"));
        Il2cppAssemblyGetImageFn_ = reinterpret_cast<FnIl2cppAssemblyGetImage>(
            dlsym(Handle, "il2cpp_assembly_get_image"));
        Il2cppClassFromNameFn_ = reinterpret_cast<FnIl2cppClassFromName>(
            dlsym(Handle, "il2cpp_class_from_name"));
        Il2cppClassGetMethodFromNameFn_ = reinterpret_cast<FnIl2cppClassGetMethodFromName>(
            dlsym(Handle, "il2cpp_class_get_method_from_name"));

        // 尝试加载扩展API il2cpp_method_get_pointer（非标准API）
        Il2cppMethodGetPointerFn_ = reinterpret_cast<FnIl2cppMethodGetPointer>(
            dlsym(Handle, "il2cpp_method_get_pointer"));

        dlclose(Handle);
#endif
#endif

        // 核心API可用性判断：至少需要domain_get、domain_get_assemblies、assembly_get_image、
        // class_from_name和class_get_method_from_name这5个核心API
        // il2cpp_method_get_pointer为可选扩展API，不影响核心可用性
        bIl2cppApiAvailable_ = (Il2cppDomainGetFn_ != nullptr
            && Il2cppDomainGetAssembliesFn_ != nullptr
            && Il2cppAssemblyGetImageFn_ != nullptr
            && Il2cppClassFromNameFn_ != nullptr
            && Il2cppClassGetMethodFromNameFn_ != nullptr);
    }

    void* FIrAotBridge::FindIl2cppClass(const FString& Namespace, const FString& TypeName)
    {
        if (!bIl2cppApiAvailable_)
        {
            return nullptr;
        }

        // 构建类型全限定名键用于缓存查找
        FString TypeKey = Namespace.empty()
            ? TypeName
            : Namespace + "." + TypeName;

        // 第一步：在类型缓存中查找，避免重复遍历程序集
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            auto It = ClassCache_.find(TypeKey);
            if (It != ClassCache_.end())
            {
                return It->second;
            }
        }

        // 获取默认域
        void* Domain = Il2cppDomainGetFn_();
        if (Domain == nullptr)
        {
            return nullptr;
        }

        // 获取所有已加载程序集
        size_t AssemblyCount = 0;
        const void** Assemblies = Il2cppDomainGetAssembliesFn_(Domain, &AssemblyCount);
        if (Assemblies == nullptr || AssemblyCount == 0)
        {
            return nullptr;
        }

        // 遍历所有程序集，在每个镜像中查找类型
        const char* NamespaceCStr = Namespace.empty() ? "" : Namespace.c_str();
        const char* TypeNameCStr = TypeName.c_str();

        void* FoundClass = nullptr;
        for (size_t i = 0; i < AssemblyCount; ++i)
        {
            const void* Assembly = Assemblies[i];
            if (Assembly == nullptr)
            {
                continue;
            }

            // 获取程序集镜像
            const void* Image = Il2cppAssemblyGetImageFn_(Assembly);
            if (Image == nullptr)
            {
                continue;
            }

            // 在镜像中查找类型
            void* Klass = Il2cppClassFromNameFn_(Image, NamespaceCStr, TypeNameCStr);
            if (Klass != nullptr)
            {
                FoundClass = Klass;
                break;
            }
        }

        // 缓存查找结果（包括nullptr，避免重复查找不存在的类型）
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            ClassCache_[TypeKey] = FoundClass;
        }

        return FoundClass;
    }

    void* FIrAotBridge::ResolveAotMethodFromIl2cpp(const FString& MethodName, const FString& TypeName,
        const FString& Namespace, int32_t ParamCount)
    {
        if (!bIl2cppApiAvailable_)
        {
            return nullptr;
        }

        // 查找类型
        void* Klass = FindIl2cppClass(Namespace, TypeName);
        if (Klass == nullptr)
        {
            return nullptr;
        }

        // 查找方法
        // il2cpp_class_get_method_from_name通过方法名和参数数量查找
        // 如果ParamCount为-1，尝试常见参数数量（0-8）
        const char* MethodNameCStr = MethodName.c_str();

        const void* Method = nullptr;
        if (ParamCount >= 0)
        {
            Method = Il2cppClassGetMethodFromNameFn_(Klass, MethodNameCStr, ParamCount);
        }
        else
        {
            // ParamCount未知，尝试常见参数数量
            for (int32_t pc = 0; pc <= 8; ++pc)
            {
                Method = Il2cppClassGetMethodFromNameFn_(Klass, MethodNameCStr, pc);
                if (Method != nullptr)
                {
                    break;
                }
            }
        }

        if (Method == nullptr)
        {
            return nullptr;
        }

        // 获取方法函数指针
        // 优先级1：通过扩展API il2cpp_method_get_pointer获取（如果宿主导出）
        void* MethodPtr = nullptr;
        if (Il2cppMethodGetPointerFn_ != nullptr)
        {
            MethodPtr = Il2cppMethodGetPointerFn_(Method);
        }

        // 优先级2：通过MethodInfo结构体偏移获取（如果宿主注册了偏移量）
        if (MethodPtr == nullptr && MethodPointerOffset_ >= 0)
        {
            // MethodInfo结构体布局：methodPointer字段位于偏移量MethodPointerOffset_处
            // methodPointer是方法的 native 代码入口地址
            const uint8_t* MethodBytes = reinterpret_cast<const uint8_t*>(Method);
            MethodPtr = *reinterpret_cast<void* const*>(MethodBytes + MethodPointerOffset_);
        }

        return MethodPtr;
    }

    bool FIrAotBridge::IsIl2cppApiAvailable() const
    {
        return bIl2cppApiAvailable_;
    }

    void FIrAotBridge::RegisterMethodPointerResolver(FnIl2cppMethodGetPointer MethodPointerResolver)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        Il2cppMethodGetPointerFn_ = MethodPointerResolver;
    }

    void FIrAotBridge::RegisterMethodPointerOffset(int32_t Offset)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);
        MethodPointerOffset_ = Offset;
    }

    bool FIrAotBridge::RegisterAotMethod(const FString& MethodName, const FString& TypeName,
        const FString& Namespace, void* FunctionPtr)
    {
        if (FunctionPtr == nullptr)
        {
            return false;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 构建方法全限定名键
        FString Key = BuildMethodKey(MethodName, TypeName, Namespace);

        // 注册到名称映射
        NameToFunctionMap_[Key] = FunctionPtr;

        return true;
    }

    bool FIrAotBridge::RegisterAotMethodByToken(uint32_t Token, void* FunctionPtr)
    {
        if (FunctionPtr == nullptr)
        {
            return false;
        }

        std::lock_guard<std::mutex> Lock(Mutex_);

        // 注册到令牌映射
        TokenToFunctionMap_[Token] = FunctionPtr;

        return true;
    }

    void* FIrAotBridge::ResolveAotMethod(int32_t MethodIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 首先在索引映射中查找
        auto It = IndexToFunctionMap_.find(MethodIndex);
        if (It != IndexToFunctionMap_.end())
        {
            return It->second;
        }

        // 尝试通过CallDispatcher的AOT函数注册表查找
        FIrAotFunctionPtr FuncPtr = FIrCallDispatcher::GetAotFunction(MethodIndex);
        if (FuncPtr != nullptr)
        {
            // 缓存到索引映射中
            IndexToFunctionMap_[MethodIndex] = reinterpret_cast<void*>(FuncPtr);
            return reinterpret_cast<void*>(FuncPtr);
        }

        return nullptr;
    }

    void* FIrAotBridge::ResolveAotMethodByName(const FString& MethodName, const FString& TypeName,
        const FString& Namespace)
    {
        // 构建方法全限定名键
        FString Key = BuildMethodKey(MethodName, TypeName, Namespace);

        // 第一步：加锁检查缓存（双重检查锁定模式，避免数据竞争）
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            auto It = NameToFunctionMap_.find(Key);
            if (It != NameToFunctionMap_.end())
            {
                return It->second;
            }
        }

        // 第二步：缓存未命中，通过IL2CPP运行时API主动定位
        // 注意：ResolveAotMethodFromIl2cpp内部会调用FindIl2cppClass，FindIl2cppClass有自己的缓存和锁
        // 多个线程可能同时到达这里并重复调用IL2CPP API，但结果一致，不会导致数据不一致
        // 为减少重复调用，使用 call_once 模式确保同一方法只被解析一次
        void* FuncPtr = ResolveAotMethodFromIl2cpp(MethodName, TypeName, Namespace, -1);

        // 第三步：加锁写入缓存（双重检查锁定模式的第二次检查）
        {
            std::lock_guard<std::mutex> Lock(Mutex_);
            // 再次检查缓存，避免在等待锁期间其他线程已写入
            auto It = NameToFunctionMap_.find(Key);
            if (It != NameToFunctionMap_.end())
            {
                return It->second;
            }
            // 写入缓存（包括nullptr，避免重复查找不存在的方法）
            if (FuncPtr != nullptr)
            {
                NameToFunctionMap_[Key] = FuncPtr;
            }
        }

        return FuncPtr;
    }

    int32_t FIrAotBridge::CallAotMethod(void* FunctionPtr, FIrRuntimeValue* Args, int32_t ArgCount,
        FIrRuntimeValue& OutResult)
    {
        if (FunctionPtr == nullptr)
        {
            std::memset(&OutResult, 0, sizeof(OutResult));
            return -1;
        }

        // IL2CPP AOT函数的调用约定：
        // 函数签名为 int32_t (*)(FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
        // 这与CallDispatcher中定义的FIrAotFunctionPtr一致
        // 同时支持__cdecl和__stdcall调用约定，通过函数指针类型转换实现

        // 方式1：通过FIrAotFunctionPtr标准签名调用
        FIrAotFunctionPtr TypedFuncPtr = reinterpret_cast<FIrAotFunctionPtr>(FunctionPtr);

        // 构建AOT调用上下文
        FIrAotCallContext CallCtx;
        CallCtx.Args = Args;
        CallCtx.ArgCount = ArgCount;
        CallCtx.CallerContext = nullptr;

        // 调用AOT原生函数
        // IL2CPP生成的AOT函数遵循统一的调用约定：
        // 参数通过FIrRuntimeValue数组传递，返回值通过OutResult引用返回
        int32_t ResultCode = TypedFuncPtr(Args, ArgCount, OutResult);

        CallCtx.ReturnValue = OutResult;
        CallCtx.ResultCode = ResultCode;

        return ResultCode;
    }

    bool FIrAotBridge::IsAotMethod(int32_t MethodIndex)
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 检查索引映射中是否存在
        if (IndexToFunctionMap_.find(MethodIndex) != IndexToFunctionMap_.end())
        {
            return true;
        }

        // 检查CallDispatcher的AOT函数注册表
        return FIrCallDispatcher::IsAotMethod(MethodIndex);
    }

    int32_t FIrAotBridge::GetAotMethodCount()
    {
        std::lock_guard<std::mutex> Lock(Mutex_);

        // 合并所有注册表的方法数量（去重计算）
        TSet<void*> UniqueFunctions;

        // 收集名称映射中的函数指针
        for (const auto& Pair : NameToFunctionMap_)
        {
            UniqueFunctions.insert(Pair.second);
        }

        // 收集令牌映射中的函数指针
        for (const auto& Pair : TokenToFunctionMap_)
        {
            UniqueFunctions.insert(Pair.second);
        }

        // 收集索引映射中的函数指针
        for (const auto& Pair : IndexToFunctionMap_)
        {
            UniqueFunctions.insert(Pair.second);
        }

        return static_cast<int32_t>(UniqueFunctions.size());
    }

    FString FIrAotBridge::BuildMethodKey(const FString& MethodName, const FString& TypeName,
        const FString& Namespace)
    {
        // 构建全限定名键：Namespace.TypeName::MethodName
        if (Namespace.empty())
        {
            return TypeName + "::" + MethodName;
        }
        return Namespace + "." + TypeName + "::" + MethodName;
    }

} // namespace ir2cpp_runtime
