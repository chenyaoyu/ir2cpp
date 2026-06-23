#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "DllFormat.h"
#include "Security/PatchVerifier.h"
#include "Compression/PatchCompressor.h"

class FIrMetadataContext;
class FIrDllLoader;
class FIrVersionChecker;
class FIrMetadataLoader;
class FIrTypeRegistry;
class FIrMethodRegistry;
class FIrFieldRegistry;
class FIrDheEngine;
class FIrAotBridge;
class FIrPatchLoader;
class FIrVTableManager;
class FIrPatchStack;
class FIrProfiler;
class FIrDebugger;
class FIrDebugInfoGenerator;
class FIrAotGenericSupplement;
class FIrGenericInstantiationGenerator;
class FIrCrossDomainCallManager;
class FIrInlineCacheManager;
class FIrUEProfilerBridge;
class FIrInterpreter;
class FIrCallDispatcher;
class FIrGenericSharingManager;
class FIrObjectMigrator;
class FIrTypeLayoutManager;
class FIrSafepointManager;
class FIrCardTable;
class FIrPlatformAdapter;
class FIrAotTypeRegistrar;

/**
 * 热更新 DLL 加载结果
 */
enum class EIrDllLoadResult : uint8_t
{
    Success = 0,           // 加载成功
    FileNotFound = 1,      // 文件不存在
    InvalidFormat = 2,     // 格式无效
    VersionMismatch = 3,   // 版本不匹配
    SignatureMismatch = 4, // AOT签名不匹配
    AlreadyLoaded = 5,     // 已加载
    LoadFailed = 6,        // 加载失败
};

/**
 * 热更新管理器
 * 负责热更新 DLL 的加载/卸载/版本管理
 * 集成 DHE 引擎、AOT 桥接器和差分补丁加载器
 */
class FIrHotUpdateManager
{
public:
    /** 初始化热更新管理器 */
    bool Initialize();
    /** 关闭热更新管理器 */
    void Shutdown();

    /** 加载热更新 DLL */
    EIrDllLoadResult LoadDll(const FString& DllPath);
    /** 卸载热更新 DLL */
    bool UnloadDll(const FString& ModuleName);
    /** 重新加载热更新 DLL（热重载） */
    EIrDllLoadResult ReloadDll(const FString& DllPath);

    /** 加载差分补丁 DLL */
    EIrPatchLoadResult LoadPatchDll(const FString& PatchPath);
    /** 卸载差分补丁 DLL（回滚补丁，恢复原始方法） */
    bool UnloadPatchDll(const FString& PatchName);

    /** 在补丁栈顶叠加新补丁 DLL（多层补丁叠加） */
    bool PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath, uint64_t BasePatchVersion);
    /** 回滚补丁栈顶补丁 DLL（多层补丁回滚） */
    bool PopPatchDll();
    /** 回滚补丁栈到指定版本 */
    bool PopToVersion(uint64_t TargetVersion);

    /** 获取补丁栈管理器指针 */
    FIrPatchStack* GetPatchStack() const;

    /** 获取已加载模块列表 */
    TArray<FString> GetLoadedModules() const;
    /** 检查模块是否已加载 */
    bool IsModuleLoaded(const FString& ModuleName) const;

    /** 校验 AOT 签名哈希 */
    bool VerifyAotSignature(const FString& DllPath, uint64_t ExpectedHash);

    /** 获取 DHE 引擎指针 */
    FIrDheEngine* GetDheEngine() const;
    /** 获取 AOT 桥接器指针 */
    FIrAotBridge* GetAotBridge() const;
    /** 获取补丁加载器指针 */
    FIrPatchLoader* GetPatchLoader() const;
    /** 获取跨域调用管理器指针 */
    FIrCrossDomainCallManager* GetCrossDomainCallManager() const;

    /** 获取类型注册表指针
     *  修复 P0-4：暴露 TypeRegistryPtr 给外部访问，避免 Ir2CppRuntimeImpl 重复创建 */
    FIrTypeRegistry* GetTypeRegistry() const;
    /** 获取方法注册表指针
     *  修复 P0-4：暴露 MethodRegistryPtr 给外部访问，避免 Ir2CppRuntimeImpl 重复创建 */
    FIrMethodRegistry* GetMethodRegistry() const;
    /** 获取字段注册表指针
     *  修复 P0-4：暴露 FieldRegistryPtr 给外部访问，避免 Ir2CppRuntimeImpl 重复创建 */
    FIrFieldRegistry* GetFieldRegistry() const;
    /** 获取指定模块的元数据上下文指针
     *  修复 P0-4：暴露按模块管理的 MetadataContext 给外部访问
     *  @param ModuleName 模块名（DLL 文件名去掉扩展名）
     *  @return 元数据上下文指针，模块未加载时返回 nullptr */
    FIrMetadataContext* GetModuleMetadata(const FString& ModuleName) const;

    /** 设置验证公钥（RSA 模式使用） */
    void SetVerificationPublicKey(const TArray<uint8>& PublicKey);
    /** 设置验证 HMAC 密钥 */
    void SetVerificationHmacKey(const TArray<uint8>& Key);
    /** 设置验证模式 */
    void SetVerificationMode(EIrVerificationMode Mode);
    /** 获取补丁签名验证器指针 */
    FIrPatchVerifier* GetPatchVerifier() const;

    /** 启用性能分析器 */
    void EnableProfiler();
    /** 禁用性能分析器 */
    void DisableProfiler();
    /** 获取性能分析器指针 */
    FIrProfiler* GetProfiler() const;
    /** 获取 UE Profiler 桥接器指针 */
    FIrUEProfilerBridge* GetUEProfilerBridge() const;

    /** 加载压缩补丁DLL（自动检测并解压压缩格式） */
    EIrPatchLoadResult LoadCompressedPatchDll(const FString& DllPath);

    /** 获取补丁压缩器指针 */
    FIrPatchCompressor* GetPatchCompressor() const;

    /** 附加调试器到解释器 */
    void AttachDebugger();
    /** 分离调试器 */
    void DetachDebugger();
    /** 获取调试器指针 */
    FIrDebugger* GetDebugger() const;
    /** 获取调试信息生成器指针 */
    FIrDebugInfoGenerator* GetDebugInfoGenerator() const;

    /** 获取 AOT 泛型补充管理器指针 */
    FIrAotGenericSupplement* GetAotGenericSupplement() const;
    /** 获取泛型实例化代码生成器指针 */
    FIrGenericInstantiationGenerator* GetGenericInstantiationGenerator() const;

    /** 获取解释器实例指针 */
    FIrInterpreter* GetInterpreter() const;
    /** 获取调用分派器指针 */
    FIrCallDispatcher* GetCallDispatcher() const;
    /** 获取内联缓存管理器指针 */
    FIrInlineCacheManager* GetInlineCacheManager() const;
    /** 获取泛型共享管理器指针 */
    FIrGenericSharingManager* GetGenericSharingManager() const;
    /** 获取对象迁移器指针 */
    FIrObjectMigrator* GetObjectMigrator() const;
    /** 获取类型布局管理器指针 */
    FIrTypeLayoutManager* GetTypeLayoutManager() const;

    /**
     * 获取卡表指针（Phase 6：精确写屏障）
     * @return 卡表实例指针，未初始化时返回 nullptr
     */
    FIrCardTable* GetCardTable() const;

    /**
     * 获取平台适配器指针（Phase 7：iOS 平台适配）
     * @return 平台适配器实例指针，未初始化时返回 nullptr
     */
    FIrPlatformAdapter* GetPlatformAdapter() const;

private:
    /**
     * 已加载模块信息
     */
    struct FLoadedModule
    {
        FString ModuleName;            // 模块名
        FString DllPath;               // DLL 文件路径
        void* PlatformHandle;          // 平台句柄
        FIrMetadataContext* Metadata;  // 元数据上下文
        uint64_t AotSignatureHash;     // AOT签名哈希
        TArray<uint8> RawData;         // DLL 原始数据（保持 IR 代码指针有效）
    };

    /** 跨平台 DLL 加载（Windows: LoadLibrary, Android: dlopen, iOS: 资源文件读取） */
    bool LoadDllPlatform(const FString& DllPath, void** OutHandle);
    /** 跨平台 DLL 卸载 */
    void UnloadDllPlatform(void* Handle);

    /** 已加载模块映射 */
    TMap<FString, FLoadedModule> LoadedModules;

    /** DLL 加载器 */
    FIrDllLoader* DllLoaderPtr;
    /** 版本校验器 */
    FIrVersionChecker* VersionCheckerPtr;
    /** 元数据加载器 */
    FIrMetadataLoader* MetadataLoaderPtr;
    /** 当前 AOT 签名哈希 */
    uint64_t CurrentAotHash;
    /** 类型注册表 */
    FIrTypeRegistry* TypeRegistryPtr;
    /** 方法注册表 */
    FIrMethodRegistry* MethodRegistryPtr;
    /** 字段注册表 */
    FIrFieldRegistry* FieldRegistryPtr;
    /** DHE 引擎 */
    FIrDheEngine* DheEnginePtr;
    /** AOT 桥接器 */
    FIrAotBridge* AotBridgePtr;
    /** 跨域调用管理器 */
    FIrCrossDomainCallManager* CrossDomainCallManagerPtr;
    /** 补丁加载器 */
    FIrPatchLoader* PatchLoaderPtr;
    /** 补丁签名验证器 */
    FIrPatchVerifier* PatchVerifierPtr;
    /** 性能分析器 */
    FIrProfiler* ProfilerPtr;
    /** UE Profiler 桥接器 */
    FIrUEProfilerBridge* UEProfilerBridgePtr;
    /** 补丁栈管理器 */
    FIrPatchStack* PatchStackPtr;
    /** 补丁压缩器 */
    FIrPatchCompressor* PatchCompressorPtr;
    /** 虚函数表管理器 */
    FIrVTableManager* VTableManagerPtr;
    /** 调试器 */
    FIrDebugger* DebuggerPtr;
    /** 调试信息生成器 */
    FIrDebugInfoGenerator* DebugInfoGeneratorPtr;
    /** AOT 泛型补充管理器 */
    FIrAotGenericSupplement* AotGenericSupplementPtr;
    /** 泛型实例化代码生成器 */
    FIrGenericInstantiationGenerator* GenericInstantiationGeneratorPtr;
    /** 解释器实例 */
    FIrInterpreter* InterpreterPtr;
    /** 调用分派器 */
    FIrCallDispatcher* CallDispatcherPtr;
    /** 内联缓存管理器 */
    FIrInlineCacheManager* InlineCacheManagerPtr;
    /** 泛型共享管理器 */
    FIrGenericSharingManager* GenericSharingManagerPtr;
    /** 对象迁移器 */
    FIrObjectMigrator* ObjectMigratorPtr;
    /** 类型布局管理器 */
    FIrTypeLayoutManager* TypeLayoutManagerPtr;
    /** STW 读写锁（用于 IR 代码替换时的 Stop-The-World 机制）
     *  修复 P0-3：解释器在 Execute 方法中持有读锁，PatchLoader 在替换 IR 代码时持有写锁
     *  确保 IR 代码替换期间没有线程在执行旧代码 */
    FRWLock StwRwLock;
    /** Safepoint 管理器指针（Phase 6：细粒度 STW 机制）
     *  替代粗粒度读写锁，减少长时间方法对补丁加载的阻塞
     *  解释器在循环回边/方法调用时检查 safepoint 状态
     *  PatchLoader 替换 IR 代码前调用 RequestSafepoint 等待所有线程进入 safepoint */
    FIrSafepointManager* SafepointManagerPtr;
    /** 卡表指针（Phase 6：精确写屏障）
     *  参考 libil2cpp card_table 和 BoehmGC 的卡表机制
     *  将堆内存划分为固定大小的卡（512 字节），写屏障标记脏卡
     *  GC 只扫描脏卡中的对象引用字段，减少扫描范围 */
    FIrCardTable* CardTablePtr = nullptr;
    /** 平台适配器指针（Phase 7：iOS 平台适配）
     *  统一封装各平台差异，提供平台能力查询
     *  iOS 平台不支持 JIT，DHE 引擎根据平台能力自动降级 Hybrid 为 Interpreter */
    FIrPlatformAdapter* PlatformAdapterPtr = nullptr;
    /** AOT 类型注册器指针（Phase 7：AOT 签名链路打通）
     *  将 Unreal 反射类型映射到运行时类型系统
     *  在 Initialize 时注册 AOT 侧的类型信息，使热更新代码可引用 AOT 类型
     *  注册完成后重新计算 CurrentAotHash，确保与编译器端签名对齐 */
    FIrAotTypeRegistrar* AotTypeRegistrarPtr = nullptr;
    /** 管理器锁 */
    FCriticalSection ManagerLock;
};
