#include "HotUpdate/HotUpdateManager.h"
#include "HotUpdate/DllLoader.h"
#include "HotUpdate/VersionChecker.h"
#include "HotUpdate/PatchLoader.h"
#include "HotUpdate/PatchStack.h"
#include "Metadata/MetadataLoader.h"
#include "Metadata/MetadataTypes.h"
#include "Metadata/TypeRegistry.h"
#include "Metadata/MethodRegistry.h"
#include "Metadata/FieldRegistry.h"
#include "Metadata/AotTypeRegistrar.h"
#include "Dhe/DheEngine.h"
#include "Bridge/AotBridge.h"
#include "TypeSystem/VTable.h"
#include "TypeSystem/AotGenericSupplement.h"
#include "TypeSystem/GenericInstantiationGenerator.h"
#include "TypeSystem/GenericSharingManager.h"
#include "TypeSystem/ObjectMigrator.h"
#include "TypeSystem/TypeLayoutManager.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/CallDispatcher.h"
#include "Interpreter/InlineCacheManager.h"
#include "Profiler/IrProfiler.h"
#include "Profiler/UEProfilerBridge.h"
#include "Debug/IrDebugger.h"
#include "Debug/DebugInfoGenerator.h"
#include "ThreadSafety/IrSafepoint.h"
#include "GC/GCIntegration.h"
#include "GC/IrCardTable.h"
#include "Platform/PlatformAdapter.h"
#include "DllFormat.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMemory.h"

bool FIrHotUpdateManager::Initialize()
{
    /* 创建 DLL 加载器 */
    DllLoaderPtr = new FIrDllLoader();

    /* 创建版本校验器 */
    VersionCheckerPtr = new FIrVersionChecker();

    /* 创建元数据加载器 */
    MetadataLoaderPtr = new FIrMetadataLoader();

    /* 计算当前 AOT 签名哈希（初始占位值，AOT 类型注册后会重新计算） */
    CurrentAotHash = VersionCheckerPtr->ComputeCurrentAotHash();

    /* 创建类型注册表 */
    TypeRegistryPtr = new FIrTypeRegistry();

    /* 创建方法注册表 */
    MethodRegistryPtr = new FIrMethodRegistry();

    /* 创建字段注册表 */
    FieldRegistryPtr = new FIrFieldRegistry();

    /* Phase 7：创建 AOT 类型注册器并注册 AOT 类型
     *  将 Unreal 反射系统中的 UClass 映射到运行时类型系统
     *  使热更新代码可以引用 AOT 侧的类型和方法
     *  注册完成后重新计算 CurrentAotHash，确保与编译器端 VersionSigner 签名对齐
     *  注意：必须在 TypeRegistryPtr 和 MethodRegistryPtr 创建后执行 */
    AotTypeRegistrarPtr = new FIrAotTypeRegistrar();
    AotTypeRegistrarPtr->SetTypeRegistry(TypeRegistryPtr);
    AotTypeRegistrarPtr->SetMethodRegistry(MethodRegistryPtr);
    bool bAotRegistered = AotTypeRegistrarPtr->RegisterAllAotTypes();
    if (!bAotRegistered && AotTypeRegistrarPtr->GetErrors().Num() > 0)
    {
        /* AOT 类型注册失败不阻断初始化流程，记录错误后继续
         *  后续 CurrentAotHash 会回退到固定种子实现 */
        UE_LOG(LogTemp, Warning, TEXT("Ir2Cpp: AOT 类型注册出现错误，错误数=%d "), AotTypeRegistrarPtr->GetErrors().Num());
    }

    /* Phase 7：AOT 类型注册完成后，基于 TypeRegistry 重新计算 CurrentAotHash
     *  使用语义对齐算法，确保运行时端签名与编译器端 VersionSigner::GenerateAotSignature(TypeDefs, StringTable) 一致
     *  字段序列化顺序：类型名、父类型名、实例大小、对齐、标志、虚方法数、布尔标志、字段数、方法数、接口数
     *  如果 TypeRegistry 为空（AOT 注册失败），ComputeCurrentAotHash 会回退到固定种子实现 */
    CurrentAotHash = VersionCheckerPtr->ComputeCurrentAotHash(TypeRegistryPtr);

    /* 创建虚函数表管理器 */
    VTableManagerPtr = new FIrVTableManager();

    /* 创建内联缓存管理器（在解释器之前创建，解释器需要引用） */
    InlineCacheManagerPtr = new FIrInlineCacheManager();

    /* 创建解释器实例（核心组件，DHE引擎和调试器都依赖它） */
    InterpreterPtr = new FIrInterpreter();
    InterpreterPtr->SetInlineCacheManager(InlineCacheManagerPtr);

    /* 创建调用分派器（在解释器之后创建，依赖解释器） */
    CallDispatcherPtr = new FIrCallDispatcher();
    CallDispatcherPtr->SetInterpreter(InterpreterPtr);
    CallDispatcherPtr->SetInlineCacheManager(InlineCacheManagerPtr);

    /* 创建泛型共享管理器 */
    GenericSharingManagerPtr = new FIrGenericSharingManager();

    /* 创建对象迁移器（在类型布局管理器之前创建） */
    ObjectMigratorPtr = new FIrObjectMigrator();

    /* 创建类型布局管理器 */
    TypeLayoutManagerPtr = new FIrTypeLayoutManager();
    TypeLayoutManagerPtr->SetObjectMigrator(ObjectMigratorPtr);

    /* 创建 DHE 引擎 */
    DheEnginePtr = new FIrDheEngine();
    DheEnginePtr->Initialize();
    DheEnginePtr->SetInterpreter(InterpreterPtr);
    DheEnginePtr->SetCallDispatcher(CallDispatcherPtr);

    /* Phase 7：创建平台适配器（iOS 平台适配）
     *  检测当前平台能力，iOS 平台不支持 JIT，DHE 引擎自动降级 Hybrid 为 Interpreter
     *  平台适配器还提供内存压力通知、卡大小配置等平台特定信息 */
    PlatformAdapterPtr = new FIrPlatformAdapter();
    PlatformAdapterPtr->Initialize();
    DheEnginePtr->SetPlatformAdapter(PlatformAdapterPtr);

    /* 创建 AOT 桥接器 */
    AotBridgePtr = new FIrAotBridge();
    AotBridgePtr->Initialize();

    /* 设置 AOT 桥接器的反向调用回调（AOT方法调用热更新方法时使用）
     * 注意：lambda 捕获 this 指针，在 Shutdown 中必须先重置回调再释放组件 */
    AotBridgePtr->SetReverseCallCallback([this](const FString& MethodName, void** Args, int32_t ArgCount, void** RetValue) -> bool
    {
        /* 安全检查：确保方法注册表和解释器仍然有效 */
        if (!MethodRegistryPtr || !InterpreterPtr)
        {
            return false;
        }
        FIrMethodDef* Method = MethodRegistryPtr->FindByName(MethodName);
        if (!Method || !Method->bIsHotUpdate)
        {
            return false;
        }
        /* 通过解释器执行热更新方法 */
        EIrExecResult Result = InterpreterPtr->Execute(Method, Args, ArgCount, RetValue);
        return Result == EIrExecResult::Success;
    });

    /* 设置 DHE 引擎的 AOT 桥接器引用 */
    DheEnginePtr->SetAotBridge(AotBridgePtr);

    /* 创建跨域调用管理器 */
    CrossDomainCallManagerPtr = new FIrCrossDomainCallManager();
    CrossDomainCallManagerPtr->Initialize();

    /* 设置调用分派器的跨域调用管理器 */
    CallDispatcherPtr->SetCrossDomainCallManager(CrossDomainCallManagerPtr);

    /* 创建补丁加载器 */
    PatchLoaderPtr = new FIrPatchLoader();
    PatchLoaderPtr->Initialize();
    PatchLoaderPtr->SetMetadataLoader(MetadataLoaderPtr);
    PatchLoaderPtr->SetMethodRegistry(MethodRegistryPtr);
    PatchLoaderPtr->SetTypeRegistry(TypeRegistryPtr);
    PatchLoaderPtr->SetVTableManager(VTableManagerPtr);
    PatchLoaderPtr->SetBaselineHash(CurrentAotHash);
    PatchLoaderPtr->SetObjectMigrator(ObjectMigratorPtr);
    PatchLoaderPtr->SetTypeLayoutManager(TypeLayoutManagerPtr);

    /* 创建补丁签名验证器 */
    PatchVerifierPtr = new FIrPatchVerifier();
    PatchVerifierPtr->SetVerificationMode(EIrVerificationMode::None);

    /* 设置补丁加载器的签名验证器和 AOT 哈希 */
    PatchLoaderPtr->SetPatchVerifier(PatchVerifierPtr);
    PatchLoaderPtr->SetCurrentAotHash(CurrentAotHash);

    /* 创建补丁栈管理器 */
    PatchStackPtr = new FIrPatchStack();
    PatchStackPtr->Initialize();

    /* 创建补丁压缩器 */
    PatchCompressorPtr = new FIrPatchCompressor();

    /* 设置补丁加载器的补丁栈引用 */
    PatchLoaderPtr->SetPatchStack(PatchStackPtr);

    /* 修复 P0-3：设置补丁加载器的 STW 读写锁
     *  PatchLoader 在 ApplyMethodChanges/RollbackMethodChanges 中持有写锁
     *  解释器在 Execute 方法中持有读锁，确保 IR 代码替换期间没有线程在执行旧代码 */
    PatchLoaderPtr->SetStwRwLock(&StwRwLock);

    /* Phase 6：创建 Safepoint 管理器（细粒度 STW 机制）
     *  替代粗粒度读写锁，减少长时间方法对补丁加载的阻塞
     *  解释器在循环回边/方法调用时检查 safepoint 状态
     *  PatchLoader 替换 IR 代码前调用 RequestSafepoint 等待所有线程进入 safepoint */
    SafepointManagerPtr = new FIrSafepointManager();
    SafepointManagerPtr->Initialize();
    FIrSafepointManager::SetSingleton(SafepointManagerPtr);

    /* Phase 6：设置补丁加载器的 Safepoint 管理器
     *  当 SafepointManagerPtr 有效时，PatchLoader 使用 Safepoint 机制替代读写锁 */
    PatchLoaderPtr->SetSafepointManager(SafepointManagerPtr);

    /* Phase 6：创建卡表（精确写屏障）
     *  参考 libil2cpp card_table 和 BoehmGC 的卡表机制
     *  将堆内存划分为固定大小的卡（512 字节），写屏障标记脏卡
     *  GC 只扫描脏卡中的对象引用字段，减少扫描范围
     *  相比 DirtyObjects 对象级标记，卡表是卡级（512 字节）细粒度标记
     *  大对象（如数组）只有发生写入的卡需要扫描 */
    CardTablePtr = new FIrCardTable();
    CardTablePtr->Initialize();

    /* 将卡表设置到 GC 集成模块，使写屏障能够标记脏卡 */
    FIrGCIntegration::Get().SetCardTable(CardTablePtr);

    /* Phase 7：将平台适配器设置到 GC 集成模块
     *  GC 注册内存压力回调，iOS 内存警告时自动触发 GC
     *  低内存压力触发增量 GC，高内存压力触发全量 GC，临界内存压力触发紧急 GC */
    FIrGCIntegration::Get().SetPlatformAdapter(PlatformAdapterPtr);

    /* 创建性能分析器 */
    ProfilerPtr = new FIrProfiler();

    /* 创建 UE Profiler 桥接器并初始化
     * 将 ir2cpp 性能数据桥接到 UE Trace/Profiler 系统 */
    UEProfilerBridgePtr = new FIrUEProfilerBridge();
    UEProfilerBridgePtr->Initialize();

    /* 将 UE Profiler 桥接器设置到 Profiler，建立同步通知通道 */
    ProfilerPtr->SetUEProfilerBridge(UEProfilerBridgePtr);

    /* 设置 DHE 引擎的 Profiler 引用 */
    DheEnginePtr->SetProfiler(ProfilerPtr);

    /* 设置 DHE 引擎的 UE Profiler 桥接器引用，使 DHE 引擎能够上报 trace 事件 */
    DheEnginePtr->SetUEProfilerBridge(UEProfilerBridgePtr);

    /* 设置对象迁移器的 UE Profiler 桥接器引用，使对象迁移能够上报 trace 事件 */
    if (ObjectMigratorPtr)
    {
        ObjectMigratorPtr->SetUEProfilerBridge(UEProfilerBridgePtr);
    }

    /* 设置解释器的 Profiler 引用 */
    InterpreterPtr->SetProfiler(ProfilerPtr);

    /* 修复 P0-3：设置解释器的 STW 读写锁
     *  解释器在 Execute 方法中持有读锁，PatchLoader 在替换 IR 代码时持有写锁
     *  确保 IR 代码替换期间没有线程在执行旧代码 */
    InterpreterPtr->SetStwRwLock(&StwRwLock);

    /* Phase 6：设置解释器的 Safepoint 管理器
     *  当 SafepointManagerPtr 有效时，解释器使用 Safepoint 机制替代读写锁
     *  解释器在 Execute 入口注册线程，在循环回边/方法调用时检查 safepoint 状态 */
    InterpreterPtr->SetSafepointManager(SafepointManagerPtr);

    /* 创建调试信息生成器 */
    DebugInfoGeneratorPtr = new FIrDebugInfoGenerator();

    /* 创建调试器 */
    DebuggerPtr = new FIrDebugger();
    DebuggerPtr->SetDebugInfoGenerator(DebugInfoGeneratorPtr);

    /* 设置解释器的调试器引用 */
    InterpreterPtr->SetDebugger(DebuggerPtr);

    /* 创建泛型实例化代码生成器 */
    GenericInstantiationGeneratorPtr = new FIrGenericInstantiationGenerator();
    GenericInstantiationGeneratorPtr->Initialize(nullptr);

    /* 创建 AOT 泛型补充管理器 */
    AotGenericSupplementPtr = new FIrAotGenericSupplement();
    AotGenericSupplementPtr->Initialize(nullptr, GenericInstantiationGeneratorPtr);

    return true;
}

void FIrHotUpdateManager::Shutdown()
{
    /* 卸载所有已加载模块 */
    TArray<FString> ModuleNames;
    LoadedModules.GetKeys(ModuleNames);

    for (const FString& ModuleName : ModuleNames)
    {
        UnloadDll(ModuleName);
    }

    /* 释放补丁加载器（先于 DHE 引擎和 AOT 桥接器释放，因为补丁回滚可能依赖这些组件） */
    if (PatchLoaderPtr)
    {
        PatchLoaderPtr->Shutdown();
        delete PatchLoaderPtr;
        PatchLoaderPtr = nullptr;
    }

    /* 释放补丁签名验证器 */
    if (PatchVerifierPtr)
    {
        delete PatchVerifierPtr;
        PatchVerifierPtr = nullptr;
    }

    /* 释放补丁栈管理器 */
    if (PatchStackPtr)
    {
        PatchStackPtr->Shutdown();
        delete PatchStackPtr;
        PatchStackPtr = nullptr;
    }

    /* 释放调试器（在解释器之前释放，因为调试器引用了解释器） */
    if (DebuggerPtr)
    {
        DebuggerPtr->Detach();
        delete DebuggerPtr;
        DebuggerPtr = nullptr;
    }

    /* 释放调试信息生成器 */
    if (DebugInfoGeneratorPtr)
    {
        DebugInfoGeneratorPtr->Clear();
        delete DebugInfoGeneratorPtr;
        DebugInfoGeneratorPtr = nullptr;
    }

    /* 释放 AOT 泛型补充管理器（在泛型实例化生成器之前释放，因为它引用了生成器） */
    if (AotGenericSupplementPtr)
    {
        AotGenericSupplementPtr->Shutdown();
        delete AotGenericSupplementPtr;
        AotGenericSupplementPtr = nullptr;
    }

    /* 释放泛型实例化代码生成器 */
    if (GenericInstantiationGeneratorPtr)
    {
        GenericInstantiationGeneratorPtr->Shutdown();
        delete GenericInstantiationGeneratorPtr;
        GenericInstantiationGeneratorPtr = nullptr;
    }

    /* 释放性能分析器（在 DHE 引擎和解释器之前释放，因为它们引用了 Profiler） */
    if (ProfilerPtr)
    {
        /* 先解除 Profiler 对 UE Profiler 桥接器的引用，避免悬空指针 */
        ProfilerPtr->SetUEProfilerBridge(nullptr);
        delete ProfilerPtr;
        ProfilerPtr = nullptr;
    }

    /* 释放 UE Profiler 桥接器（在 Profiler 之后释放，因为 Profiler 引用了桥接器） */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->Shutdown();
        delete UEProfilerBridgePtr;
        UEProfilerBridgePtr = nullptr;
    }

    /* 释放补丁压缩器 */
    if (PatchCompressorPtr)
    {
        delete PatchCompressorPtr;
        PatchCompressorPtr = nullptr;
    }

    /* 释放 DHE 引擎（在解释器之前释放，因为 DHE 引擎引用了解释器） */
    if (DheEnginePtr)
    {
        DheEnginePtr->Shutdown();
        delete DheEnginePtr;
        DheEnginePtr = nullptr;
    }

    /* 释放 AOT 桥接器（先重置回调避免悬空指针，再释放） */
    if (AotBridgePtr)
    {
        AotBridgePtr->SetReverseCallCallback(nullptr);
        AotBridgePtr->Shutdown();
        delete AotBridgePtr;
        AotBridgePtr = nullptr;
    }

    /* 释放调用分派器（在解释器之前释放，因为分派器引用了解释器） */
    if (CallDispatcherPtr)
    {
        delete CallDispatcherPtr;
        CallDispatcherPtr = nullptr;
    }

    /* 释放内联缓存管理器（在解释器之前释放，因为解释器引用了它） */
    if (InlineCacheManagerPtr)
    {
        InlineCacheManagerPtr->ClearAllCaches();
        delete InlineCacheManagerPtr;
        InlineCacheManagerPtr = nullptr;
    }

    /* Phase 6：释放 Safepoint 管理器（在解释器之前释放，因为解释器引用了它）
     *  SafepointManager::Shutdown 会唤醒所有阻塞在 safepoint 的线程，避免死锁 */
    if (SafepointManagerPtr)
    {
        SafepointManagerPtr->Shutdown();
        delete SafepointManagerPtr;
        SafepointManagerPtr = nullptr;
        FIrSafepointManager::SetSingleton(nullptr);
    }

    /* Phase 6：释放卡表（在 GC 集成模块之前释放，因为 GC 集成模块引用了它）
     *  先从 GC 集成模块解绑卡表指针，避免悬空指针 */
    if (CardTablePtr)
    {
        FIrGCIntegration::Get().SetCardTable(nullptr);
        CardTablePtr->Shutdown();
        delete CardTablePtr;
        CardTablePtr = nullptr;
    }

    /* Phase 7：释放平台适配器（在 DHE 引擎之后释放，因为 DHE 引擎引用了它）
     *  先从 DHE 引擎解绑平台适配器指针，避免悬空指针
     *  Phase 7 架构师审查 P1 修复：先调用 PlatformAdapter->Shutdown() 注销 iOS 内存通知观察者
     *  再从 GC 集成模块解绑，避免解绑和 Shutdown 之间 iOS 内存通知触发回调访问已解绑的 PlatformAdapter
     *  Shutdown 顺序：
     *  1. 从 DHE 引擎解绑（避免 DHE 引擎访问已释放的 PlatformAdapter）
     *  2. PlatformAdapter->Shutdown()（注销 iOS 内存通知观察者，停止接收新的内存压力事件）
     *  3. 从 GC 集成模块解绑（此时 PlatformAdapter 已不再接收内存压力通知，解绑安全）
     *  4. delete PlatformAdapter */
    if (PlatformAdapterPtr)
    {
        if (DheEnginePtr)
        {
            DheEnginePtr->SetPlatformAdapter(nullptr);
        }
        /* 先注销 iOS 内存通知观察者，确保不再有新的内存压力回调 */
        PlatformAdapterPtr->Shutdown();
        /* 再从 GC 集成模块解绑，此时 PlatformAdapter 已停止接收通知 */
        FIrGCIntegration::Get().SetPlatformAdapter(nullptr);
        delete PlatformAdapterPtr;
        PlatformAdapterPtr = nullptr;
    }

    /* 释放解释器实例（核心组件，多个组件依赖它，必须在最后释放） */
    if (InterpreterPtr)
    {
        delete InterpreterPtr;
        InterpreterPtr = nullptr;
    }

    /* 释放泛型共享管理器 */
    if (GenericSharingManagerPtr)
    {
        GenericSharingManagerPtr->Clear();
        delete GenericSharingManagerPtr;
        GenericSharingManagerPtr = nullptr;
    }

    /* 释放类型布局管理器 */
    if (TypeLayoutManagerPtr)
    {
        TypeLayoutManagerPtr->Shutdown();
        delete TypeLayoutManagerPtr;
        TypeLayoutManagerPtr = nullptr;
    }

    /* 释放对象迁移器 */
    if (ObjectMigratorPtr)
    {
        ObjectMigratorPtr->Shutdown();
        delete ObjectMigratorPtr;
        ObjectMigratorPtr = nullptr;
    }

    /* 释放跨域调用管理器 */
    if (CrossDomainCallManagerPtr)
    {
        CrossDomainCallManagerPtr->Shutdown();
        delete CrossDomainCallManagerPtr;
        CrossDomainCallManagerPtr = nullptr;
    }

    /* 释放虚函数表管理器 */
    if (VTableManagerPtr)
    {
        delete VTableManagerPtr;
        VTableManagerPtr = nullptr;
    }

    /* 释放 DLL 加载器 */
    if (DllLoaderPtr)
    {
        delete DllLoaderPtr;
        DllLoaderPtr = nullptr;
    }

    /* 释放版本校验器 */
    if (VersionCheckerPtr)
    {
        delete VersionCheckerPtr;
        VersionCheckerPtr = nullptr;
    }

    /* 释放元数据加载器 */
    if (MetadataLoaderPtr)
    {
        delete MetadataLoaderPtr;
        MetadataLoaderPtr = nullptr;
    }

    /* Phase 7：释放 AOT 类型注册器（在类型注册表和方法注册表之前释放，因为它引用了这两个注册表）
     *  AotTypeRegistrar 内部持有 TypeRegistry 和 MethodRegistry 的裸指针
     *  释放前不需要显式解绑，因为 AotTypeRegistrar 析构函数不操作注册表 */
    if (AotTypeRegistrarPtr)
    {
        delete AotTypeRegistrarPtr;
        AotTypeRegistrarPtr = nullptr;
    }

    /* 释放类型注册表 */
    if (TypeRegistryPtr)
    {
        TypeRegistryPtr->Clear();
        delete TypeRegistryPtr;
        TypeRegistryPtr = nullptr;
    }

    /* 释放方法注册表 */
    if (MethodRegistryPtr)
    {
        MethodRegistryPtr->Clear();
        delete MethodRegistryPtr;
        MethodRegistryPtr = nullptr;
    }

    /* 释放字段注册表 */
    if (FieldRegistryPtr)
    {
        FieldRegistryPtr->Clear();
        delete FieldRegistryPtr;
        FieldRegistryPtr = nullptr;
    }
}

EIrDllLoadResult FIrHotUpdateManager::LoadDll(const FString& DllPath)
{
    FIrScopeLock Lock(ManagerLock);
    /* 检查文件是否存在 */
    if (!FPaths::FileExists(DllPath))
    {
        return EIrDllLoadResult::FileNotFound;
    }

    /* 从路径提取模块名（文件名去掉扩展名） */
    FString ModuleName = FPaths::GetBaseFilename(DllPath);

    /* 检查是否已加载 */
    if (IsModuleLoaded(ModuleName))
    {
        return EIrDllLoadResult::AlreadyLoaded;
    }

    /* 读取 DLL 文件到原始数据缓冲区（保持 IR 代码指针有效） */
    TArray<uint8> RawData;
    if (!FFileHelper::LoadFileToArray(RawData, *DllPath))
    {
        return EIrDllLoadResult::FileNotFound;
    }

    if (RawData.Num() == 0)
    {
        return EIrDllLoadResult::InvalidFormat;
    }

    /* 校验 AOT 签名哈希 */
    uint64_t DllHash = 0;
    if (VersionCheckerPtr && VersionCheckerPtr->ReadSignatureFromDll(DllPath, DllHash))
    {
        if (DllHash != CurrentAotHash)
        {
            return EIrDllLoadResult::SignatureMismatch;
        }
    }

    /* 跨平台加载 DLL */
    void* PlatformHandle = nullptr;
    if (!LoadDllPlatform(DllPath, &PlatformHandle))
    {
        return EIrDllLoadResult::LoadFailed;
    }

    /* 解析元数据 */
    FIrMetadataContext* Metadata = new FIrMetadataContext();
    EIrMetadataLoadResult LoadResult = MetadataLoaderPtr->LoadFromMemory(
        RawData.GetData(), RawData.Num(), *Metadata);

    if (LoadResult != EIrMetadataLoadResult::Success)
    {
        UnloadDllPlatform(PlatformHandle);
        delete Metadata;
        return EIrDllLoadResult::InvalidFormat;
    }

    /* 更新 AOT 泛型补充组件的元数据上下文，使其能够访问新加载模块的类型和方法定义 */
    if (GenericInstantiationGeneratorPtr)
    {
        GenericInstantiationGeneratorPtr->SetMetadataContext(Metadata);
    }
    if (AotGenericSupplementPtr)
    {
        AotGenericSupplementPtr->SetMetadataContext(Metadata);
    }

    /* 更新解释器的元数据上下文，使其能够解析类型和方法引用 */
    if (InterpreterPtr)
    {
        InterpreterPtr->SetMetadataContext(Metadata);
    }

    /* 更新调用分派器的元数据上下文 */
    if (CallDispatcherPtr)
    {
        CallDispatcherPtr->SetMetadataContext(Metadata);
    }

    /* 更新泛型共享管理器的元数据上下文 */
    if (GenericSharingManagerPtr)
    {
        GenericSharingManagerPtr->Initialize(Metadata);
    }

    /* 注册类型到类型注册表 */
    if (TypeRegistryPtr)
    {
        for (FIrTypeDef* TypeDef : Metadata->TypeDefs)
        {
            if (TypeDef)
            {
                TypeRegistryPtr->RegisterType(TypeDef);
            }
        }
    }

    /* 注册方法到方法注册表 */
    if (MethodRegistryPtr)
    {
        for (FIrMethodDef* MethodDef : Metadata->MethodDefs)
        {
            if (MethodDef)
            {
                MethodRegistryPtr->RegisterMethod(MethodDef);
            }
        }
    }

    /* 注册字段到字段注册表 */
    if (FieldRegistryPtr)
    {
        for (FIrFieldDef* FieldDef : Metadata->FieldDefs)
        {
            if (FieldDef)
            {
                FieldRegistryPtr->RegisterField(FieldDef);
            }
        }
    }

    /* 构建已加载模块信息 */
    FLoadedModule Module;
    Module.ModuleName = ModuleName;
    Module.DllPath = DllPath;
    Module.PlatformHandle = PlatformHandle;
    Module.Metadata = Metadata;
    Module.AotSignatureHash = DllHash;
    Module.RawData = MoveTemp(RawData);

    /* 存入已加载模块映射 */
    LoadedModules.Add(ModuleName, Module);

    /* 热更新加载时清除内联缓存（因为方法可能被替换，缓存的指针可能失效） */
    if (InlineCacheManagerPtr)
    {
        InlineCacheManagerPtr->ClearAllCaches();
    }

    /* 通过 UE Profiler 桥接器记录热更新加载事件 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordHotUpdateEvent(ModuleName, true);
    }

    return EIrDllLoadResult::Success;
}

bool FIrHotUpdateManager::UnloadDll(const FString& ModuleName)
{
    FIrScopeLock Lock(ManagerLock);
    /* 查找模块 */
    FLoadedModule* FoundModule = LoadedModules.Find(ModuleName);
    if (!FoundModule)
    {
        return false;
    }

    /* 从注册表注销字段 */
    if (FieldRegistryPtr && FoundModule->Metadata)
    {
        for (FIrFieldDef* FieldDef : FoundModule->Metadata->FieldDefs)
        {
            if (FieldDef)
            {
                FieldRegistryPtr->UnregisterField(FieldDef->Name);
            }
        }
    }

    /* 从注册表注销方法 */
    if (MethodRegistryPtr && FoundModule->Metadata)
    {
        for (FIrMethodDef* MethodDef : FoundModule->Metadata->MethodDefs)
        {
            if (MethodDef)
            {
                MethodRegistryPtr->UnregisterMethod(MethodDef->Name);
            }
        }
    }

    /* 从注册表注销类型 */
    if (TypeRegistryPtr && FoundModule->Metadata)
    {
        for (FIrTypeDef* TypeDef : FoundModule->Metadata->TypeDefs)
        {
            if (TypeDef)
            {
                TypeRegistryPtr->UnregisterType(TypeDef->Name);
            }
        }
    }

    /* 释放元数据上下文（不释放 TypeDef/MethodDef/FieldDef 对象，它们由注册表管理） */
    if (FoundModule->Metadata)
    {
        /* 如果 AOT 泛型补充组件持有当前模块的元数据上下文指针，清除引用避免悬空指针 */
        if (GenericInstantiationGeneratorPtr)
        {
            GenericInstantiationGeneratorPtr->SetMetadataContext(nullptr);
        }
        if (AotGenericSupplementPtr)
        {
            AotGenericSupplementPtr->SetMetadataContext(nullptr);
        }

        /* 清空元数据上下文中的指针数组，避免重复释放 */
        FoundModule->Metadata->TypeDefs.Empty();
        FoundModule->Metadata->MethodDefs.Empty();
        FoundModule->Metadata->FieldDefs.Empty();
        delete FoundModule->Metadata;
        FoundModule->Metadata = nullptr;
    }

    /* 跨平台卸载 DLL */
    UnloadDllPlatform(FoundModule->PlatformHandle);

    /* 释放原始数据缓冲区 */
    FoundModule->RawData.Empty();

    /* 从映射中移除 */
    LoadedModules.Remove(ModuleName);

    /* 热更新卸载时清除内联缓存（因为方法已被注销，缓存的指针可能失效） */
    if (InlineCacheManagerPtr)
    {
        InlineCacheManagerPtr->ClearAllCaches();
    }

    /* 通过 UE Profiler 桥接器记录热更新卸载事件 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordHotUpdateEvent(ModuleName, false);
    }

    return true;
}

EIrDllLoadResult FIrHotUpdateManager::ReloadDll(const FString& DllPath)
{
    /* 从路径提取模块名 */
    FString ModuleName = FPaths::GetBaseFilename(DllPath);

    /* 如果已加载，先卸载旧版本 */
    if (IsModuleLoaded(ModuleName))
    {
        if (!UnloadDll(ModuleName))
        {
            return EIrDllLoadResult::LoadFailed;
        }
    }

    /* 加载新版本 */
    return LoadDll(DllPath);
}

TArray<FString> FIrHotUpdateManager::GetLoadedModules() const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ManagerLock));
    TArray<FString> ModuleNames;
    LoadedModules.GetKeys(ModuleNames);
    return ModuleNames;
}

bool FIrHotUpdateManager::IsModuleLoaded(const FString& ModuleName) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(ManagerLock));
    return LoadedModules.Contains(ModuleName);
}

bool FIrHotUpdateManager::VerifyAotSignature(const FString& DllPath, uint64_t ExpectedHash)
{
    if (!VersionCheckerPtr)
    {
        return false;
    }

    return VersionCheckerPtr->VerifySignature(DllPath, ExpectedHash);
}

bool FIrHotUpdateManager::LoadDllPlatform(const FString& DllPath, void** OutHandle)
{
    if (!DllLoaderPtr)
    {
        return false;
    }

    /* 调用跨平台 DLL 加载器 */
    FIrDllLoadResult Result = DllLoaderPtr->Load(DllPath);
    if (!Result.bSuccess)
    {
        return false;
    }

    *OutHandle = Result.Handle;
    return true;
}

void FIrHotUpdateManager::UnloadDllPlatform(void* Handle)
{
    if (!DllLoaderPtr || !Handle)
    {
        return;
    }

    /* 调用跨平台 DLL 卸载 */
    DllLoaderPtr->Unload(Handle);
}

EIrPatchLoadResult FIrHotUpdateManager::LoadPatchDll(const FString& PatchPath)
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchLoaderPtr)
    {
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 通过补丁加载器加载差分补丁 */
    EIrPatchLoadResult Result = PatchLoaderPtr->LoadPatch(PatchPath);

    if (Result == EIrPatchLoadResult::Success)
    {
        /* 修复 P0-1：补丁加载成功后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  原实现仅有注释，DHE 缓存永不失效，导致补丁加载后方法仍走旧路径
         *  修复方案：获取补丁中变更的方法列表，调用 BatchUpdateExecMode 更新缓存
         *  被补丁修改的方法应切换为解释器执行模式 */
        if (DheEnginePtr)
        {
            FString PatchName = FPaths::GetBaseFilename(PatchPath);
            TArray<FIrMethodDef*> ChangedMethods = PatchLoaderPtr->GetPatchChangedMethods(PatchName);
            if (ChangedMethods.Num() > 0)
            {
                /* 将所有变更方法切换为解释器执行模式 */
                DheEnginePtr->BatchUpdateExecMode(ChangedMethods, EIrMethodExecMode::Interpreter);
            }
        }

        /* 补丁加载时清除内联缓存（因为方法可能被替换，缓存的指针可能失效） */
        if (InlineCacheManagerPtr)
        {
            InlineCacheManagerPtr->ClearAllCaches();
        }

        /* 通过 UE Profiler 桥接器记录补丁应用成功事件 */
        if (UEProfilerBridgePtr)
        {
            FString PatchName = FPaths::GetBaseFilename(PatchPath);
            UEProfilerBridgePtr->RecordPatchEvent(PatchName, true);
        }
    }
    else
    {
        /* 通过 UE Profiler 桥接器记录补丁应用失败事件 */
        if (UEProfilerBridgePtr)
        {
            FString PatchName = FPaths::GetBaseFilename(PatchPath);
            UEProfilerBridgePtr->RecordPatchEvent(PatchName, false);
        }
    }

    return Result;
}

bool FIrHotUpdateManager::UnloadPatchDll(const FString& PatchName)
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchLoaderPtr)
    {
        return false;
    }

    /* 修复 P0-2：检查补丁栈顺序，禁止卸载非栈顶补丁
     *  多层补丁叠加时，补丁 B 可能备份了指向补丁 A 的 RawData 的指针（OriginalIrCodePtrBackup）
     *  如果直接卸载补丁 A（非栈顶），补丁 A 的 RawData 被释放
     *  补丁 B 的备份指针变成悬空指针，后续回滚补丁 B 时会导致 use-after-free
     *  修复方案：如果要卸载的补丁在补丁栈中但不是栈顶，拒绝卸载 */
    if (PatchStackPtr && PatchStackPtr->GetStackDepth() > 0)
    {
        TArray<FPatchChainInfo> PatchChain = PatchStackPtr->GetPatchChain();
        bool bIsInStack = false;
        bool bIsTopPatch = false;
        for (int32 i = 0; i < PatchChain.Num(); ++i)
        {
            FString ChainPatchName = FPaths::GetBaseFilename(PatchChain[i].PatchDllPath);
            if (ChainPatchName == PatchName)
            {
                bIsInStack = true;
                bIsTopPatch = (i == PatchChain.Num() - 1);
                break;
            }
        }
        if (bIsInStack && !bIsTopPatch)
        {
            UE_LOG(LogTemp, Error, TEXT("Ir2CppRuntime: 拒绝卸载非栈顶补丁（会破坏 LIFO 顺序导致悬空指针）: %s "), *PatchName);
            return false;
        }
    }

    /* 通过补丁加载器卸载差分补丁（自动回滚方法变更） */
    /* 修复 P0-1：卸载前先获取变更方法列表，卸载后通知 DHE 引擎更新缓存
     *  必须在卸载前获取，因为卸载后补丁信息会被释放 */
    TArray<FIrMethodDef*> RestoredMethods;
    TArray<FIrMethodDef*> RemovedMethods;
    if (DheEnginePtr)
    {
        RestoredMethods = PatchLoaderPtr->GetPatchRestoredMethods(PatchName);
        /* 修复 P0-2：收集 AddedMethods，回滚后这些方法被移除，需要清除 DHE 缓存
         *  避免 MethodExecModes 中残留已移除方法的指针，导致悬空引用 */
        RemovedMethods = PatchLoaderPtr->GetPatchRemovedMethods(PatchName);
    }

    bool bResult = PatchLoaderPtr->UnloadPatch(PatchName);

    if (bResult && DheEnginePtr)
    {
        /* 修复 P0-1：补丁卸载后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  修复 M-6：原实现将所有恢复的方法统一切换为 AOT 模式，但有些方法可能本身是热更新方法
         *  （原始 bIsHotUpdate=true 且有 IrCode），应该回到 Interpreter 模式
         *  修复方案：调用 InvalidateExecModeCache 失效缓存，让下次调用 DecideExecMode 时重新决策
         *  DecideExecMode 会根据方法当前的 bIsHotUpdate 和 IrCode 状态自动选择正确的模式 */
        if (RestoredMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(RestoredMethods);
        }
        /* 修复 P0-2：清除被移除方法（AddedMethods）的 DHE 缓存
         *  这些方法在回滚后已从方法注册表移除，缓存中的指针需要清除 */
        if (RemovedMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(RemovedMethods);
        }
    }

    /* 补丁卸载时清除内联缓存（因为方法可能被恢复，缓存的指针可能失效） */
    if (bResult && InlineCacheManagerPtr)
    {
        InlineCacheManagerPtr->ClearAllCaches();
    }

    /* 通过 UE Profiler 桥接器记录补丁卸载事件 */
    if (UEProfilerBridgePtr)
    {
        UEProfilerBridgePtr->RecordPatchEvent(PatchName, bResult);
    }

    return bResult;
}

FIrDheEngine* FIrHotUpdateManager::GetDheEngine() const
{
    return DheEnginePtr;
}

FIrAotBridge* FIrHotUpdateManager::GetAotBridge() const
{
    return AotBridgePtr;
}

FIrPatchLoader* FIrHotUpdateManager::GetPatchLoader() const
{
    return PatchLoaderPtr;
}

FIrCrossDomainCallManager* FIrHotUpdateManager::GetCrossDomainCallManager() const
{
    return CrossDomainCallManagerPtr;
}

/* 修复 P0-4：新增 GetTypeRegistry/GetMethodRegistry/GetFieldRegistry/GetModuleMetadata 实现
 *  让 Ir2CppRuntimeImpl 通过这些接口访问组件，避免重复创建导致的双重所有权冲突 */
FIrTypeRegistry* FIrHotUpdateManager::GetTypeRegistry() const
{
    return TypeRegistryPtr;
}

FIrMethodRegistry* FIrHotUpdateManager::GetMethodRegistry() const
{
    return MethodRegistryPtr;
}

FIrFieldRegistry* FIrHotUpdateManager::GetFieldRegistry() const
{
    return FieldRegistryPtr;
}

FIrMetadataContext* FIrHotUpdateManager::GetModuleMetadata(const FString& ModuleName) const
{
    /* 从已加载模块映射中查找指定模块的元数据上下文 */
    const FLoadedModule* Module = LoadedModules.Find(ModuleName);
    if (Module)
    {
        return Module->Metadata;
    }
    return nullptr;
}

bool FIrHotUpdateManager::PushPatchDll(uint64_t PatchVersion, const FString& PatchDllPath, uint64_t BasePatchVersion)
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchStackPtr || !PatchLoaderPtr)
    {
        return false;
    }

    /* 通过补丁栈管理器叠加新补丁 */
    bool bResult = PatchStackPtr->PushPatch(PatchVersion, PatchDllPath, BasePatchVersion, PatchLoaderPtr);

    if (bResult && DheEnginePtr)
    {
        /* 修复 P0-1：补丁叠加成功后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  原实现仅有注释，DHE 缓存不更新，导致叠加的补丁不生效 */
        FString PatchName = FPaths::GetBaseFilename(PatchDllPath);
        TArray<FIrMethodDef*> ChangedMethods = PatchLoaderPtr->GetPatchChangedMethods(PatchName);
        if (ChangedMethods.Num() > 0)
        {
            DheEnginePtr->BatchUpdateExecMode(ChangedMethods, EIrMethodExecMode::Interpreter);
        }
    }

    return bResult;
}

bool FIrHotUpdateManager::PopPatchDll()
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchStackPtr || !PatchLoaderPtr)
    {
        return false;
    }

    /* 修复 P0-1：回滚前先获取变更方法列表，回滚后通知 DHE 引擎更新缓存
     *  必须在回滚前获取，因为回滚后补丁信息会被释放 */
    /* 修复 M-3：原实现通过 PatchLoaderPtr->GetLoadedPatches() 的最后一个元素作为栈顶补丁名
     *  但 TMap<FString, FIrLoadedPatch> 的键迭代顺序由内部哈希表决定，不保证与插入顺序一致
     *  修复方案：通过 PatchStack::GetPatchChain 获取栈顶补丁的 DllPath，再提取补丁名
     *  GetPatchChain 返回从栈底到栈顶的有序列表，最后一个元素即为栈顶补丁 */
    TArray<FIrMethodDef*> RestoredMethods;
    TArray<FIrMethodDef*> RemovedMethods;
    if (DheEnginePtr && PatchStackPtr->GetStackDepth() > 0)
    {
        TArray<FPatchChainInfo> PatchChain = PatchStackPtr->GetPatchChain();
        if (PatchChain.Num() > 0)
        {
            /* 获取栈顶补丁的 DllPath，提取补丁名 */
            const FPatchChainInfo& TopPatch = PatchChain[PatchChain.Num() - 1];
            FString TopPatchName = FPaths::GetBaseFilename(TopPatch.PatchDllPath);
            RestoredMethods = PatchLoaderPtr->GetPatchRestoredMethods(TopPatchName);
            /* 修复 P0-2：收集 AddedMethods，回滚后这些方法被移除，需要清除 DHE 缓存 */
            RemovedMethods = PatchLoaderPtr->GetPatchRemovedMethods(TopPatchName);
        }
    }

    /* 通过补丁栈管理器回滚栈顶补丁 */
    bool bResult = PatchStackPtr->PopPatch(PatchLoaderPtr);

    if (bResult && DheEnginePtr)
    {
        /* 修复 P0-1：补丁回滚后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  修复 M-6：调用 InvalidateExecModeCache 失效缓存，让下次调用 DecideExecMode 时重新决策
         *  而非统一切换为 AOT，因为有些方法可能本身是热更新方法 */
        if (RestoredMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(RestoredMethods);
        }
        /* 修复 P0-2：清除被移除方法（AddedMethods）的 DHE 缓存 */
        if (RemovedMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(RemovedMethods);
        }
    }

    return bResult;
}

bool FIrHotUpdateManager::PopToVersion(uint64_t TargetVersion)
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchStackPtr || !PatchLoaderPtr)
    {
        return false;
    }

    /* 通过补丁栈管理器回滚到指定版本 */
    /* 修复 P0-1：回滚前先获取所有将被回滚的补丁的变更方法列表
     *  PopToVersion 会回滚多个补丁，需要收集所有受影响的方法 */
    /* 修复 M-4：原实现收集所有已加载补丁的 RestoredMethods，但 PopToVersion 只回滚
     *  从栈顶到目标版本之间的补丁，保留目标版本及以下的补丁
     *  收集范围过宽会导致未回滚的补丁的方法缓存也被失效，虽然不会导致错误
     *  但会造成不必要的缓存失效，影响性能
     *  修复方案：通过 PatchStack::GetPatchChain 确定将被回滚的补丁范围
     *  GetPatchChain 返回从栈底到栈顶的有序列表，目标版本之上的补丁将被回滚 */
    TArray<FIrMethodDef*> AllRestoredMethods;
    TArray<FIrMethodDef*> AllRemovedMethods;
    if (DheEnginePtr)
    {
        TArray<FPatchChainInfo> PatchChain = PatchStackPtr->GetPatchChain();

        /* 确定回滚范围：从栈顶开始，回滚到目标版本之上
         *  如果 TargetVersion == 0，回滚所有补丁
         *  否则回滚目标版本之上的所有补丁（保留目标版本） */
        int32 TargetIndex = -1;
        if (TargetVersion != 0)
        {
            for (int32 i = 0; i < PatchChain.Num(); ++i)
            {
                if (PatchChain[i].PatchVersion == TargetVersion)
                {
                    TargetIndex = i;
                    break;
                }
            }

            /* 修复 Min-1：目标版本未找到时，PopToVersion 必然失败
             *  无需收集方法，直接调用 PopToVersion 返回失败结果
             *  避免不必要的遍历和语义不清晰 */
            if (TargetIndex < 0)
            {
                return PatchStackPtr->PopToVersion(TargetVersion, PatchLoaderPtr);
            }
        }

        /* 收集将被回滚的补丁的方法（从 TargetIndex+1 到栈顶） */
        int32 StartIndex = (TargetVersion == 0) ? 0 : (TargetIndex + 1);
        /* 架构师审查 Min-6 修复：使用 TSet 去重替代 AddUnique，避免 O(n²) 复杂度
         *  原实现在循环中使用 AddUnique，每次 AddUnique 都是 O(n) 查找，
         *  当回滚多个补丁且方法数量较多时会导致性能问题
         *  修复方案：先用 TSet 去重，最后转换为 TArray */
        TSet<FIrMethodDef*> RestoredSet;
        TSet<FIrMethodDef*> RemovedSet;
        for (int32 i = StartIndex; i < PatchChain.Num(); ++i)
        {
            FString PatchName = FPaths::GetBaseFilename(PatchChain[i].PatchDllPath);
            TArray<FIrMethodDef*> PatchRestored = PatchLoaderPtr->GetPatchRestoredMethods(PatchName);
            for (FIrMethodDef* Method : PatchRestored)
            {
                if (Method)
                {
                    RestoredSet.Add(Method);
                }
            }
            /* 修复 P0-2：收集 AddedMethods，回滚后这些方法被移除，需要清除 DHE 缓存 */
            TArray<FIrMethodDef*> PatchRemoved = PatchLoaderPtr->GetPatchRemovedMethods(PatchName);
            for (FIrMethodDef* Method : PatchRemoved)
            {
                if (Method)
                {
                    RemovedSet.Add(Method);
                }
            }
        }
        AllRestoredMethods = RestoredSet.Array();
        AllRemovedMethods = RemovedSet.Array();
    }

    bool bResult = PatchStackPtr->PopToVersion(TargetVersion, PatchLoaderPtr);

    if (bResult && DheEnginePtr)
    {
        /* 修复 P0-1：补丁回滚后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  修复 M-6：调用 InvalidateExecModeCache 失效缓存，让下次调用 DecideExecMode 时重新决策
         *  而非统一切换为 AOT，因为有些方法可能本身是热更新方法 */
        if (AllRestoredMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(AllRestoredMethods);
        }
        /* 修复 P0-2：清除被移除方法（AddedMethods）的 DHE 缓存 */
        if (AllRemovedMethods.Num() > 0)
        {
            DheEnginePtr->InvalidateExecModeCache(AllRemovedMethods);
        }
    }

    return bResult;
}

FIrPatchStack* FIrHotUpdateManager::GetPatchStack() const
{
    return PatchStackPtr;
}

void FIrHotUpdateManager::SetVerificationPublicKey(const TArray<uint8>& PublicKey)
{
    if (PatchVerifierPtr)
    {
        PatchVerifierPtr->SetPublicKey(PublicKey);
    }
}

void FIrHotUpdateManager::SetVerificationHmacKey(const TArray<uint8>& Key)
{
    if (PatchVerifierPtr)
    {
        PatchVerifierPtr->SetHmacKey(Key);
    }
}

void FIrHotUpdateManager::SetVerificationMode(EIrVerificationMode Mode)
{
    if (PatchVerifierPtr)
    {
        PatchVerifierPtr->SetVerificationMode(Mode);
    }
}

FIrPatchVerifier* FIrHotUpdateManager::GetPatchVerifier() const
{
    return PatchVerifierPtr;
}

EIrPatchLoadResult FIrHotUpdateManager::LoadCompressedPatchDll(const FString& DllPath)
{
    FIrScopeLock Lock(ManagerLock);

    if (!PatchLoaderPtr)
    {
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 读取文件到内存 */
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *DllPath))
    {
        return EIrPatchLoadResult::FileNotFound;
    }

    if (FileData.Num() == 0)
    {
        return EIrPatchLoadResult::InvalidFormat;
    }

    /* 检测是否为压缩格式，如果是则先解压 */
    if (FIrPatchCompressor::IsCompressed(FileData.GetData(), FileData.Num()))
    {
        TArray<uint8> DecompressedData;
        if (!FIrPatchCompressor::Decompress(FileData.GetData(), FileData.Num(), 0, DecompressedData))
        {
            return EIrPatchLoadResult::InvalidFormat;
        }
        FileData = MoveTemp(DecompressedData);
    }

    /* 将解压后的数据写入临时文件，然后通过补丁加载器加载
     *  Phase 7 安全修复：使用随机 GUID 生成临时文件名，避免路径可预测风险
     *  原实现使用原始 DLL 文件名，路径可预测，存在以下安全风险：
     *  1. 符号链接攻击：攻击者预先创建符号链接指向敏感文件，临时文件写入覆盖目标
     *  2. TOCTOU 竞争条件：攻击者在文件写入和删除之间替换文件内容
     *  3. 路径预测：攻击者预测路径后提前占用或篡改临时文件
     *  修复方案：使用 FGuid::NewGuid() 生成随机文件名，确保每次加载路径不同 */
    FString TempDir = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("Ir2CppTemp"));

    /* 确保临时目录存在 */
    if (!FPaths::DirectoryExists(TempDir))
    {
        IFileManager::Get().MakeDirectory(*TempDir, true);
    }

    /* 生成随机临时文件名，包含 GUID 确保唯一性和不可预测性
     *  保留原始文件名前缀用于调试识别，但附加随机 GUID 防止路径预测 */
    FString OriginalName = FPaths::GetBaseFilename(DllPath);
    FString RandomName = FString::Printf(TEXT("%s_%s.ir2cpp"), *OriginalName, *FGuid::NewGuid().ToString());
    FString TempPath = FPaths::Combine(TempDir, RandomName);

    /* 检查临时文件是否已存在（理论上 GUID 不会重复，但防御性检查）
     *  如果存在则直接删除，避免覆盖问题 */
    if (FPaths::FileExists(TempPath))
    {
        IFileManager::Get().Delete(*TempPath);
    }

    if (!FFileHelper::SaveArrayToFile(FileData, *TempPath))
    {
        return EIrPatchLoadResult::LoadFailed;
    }

    /* 通过补丁加载器加载解压后的临时文件 */
    EIrPatchLoadResult Result = PatchLoaderPtr->LoadPatch(TempPath);

    /* 删除临时文件 */
    IFileManager::Get().Delete(*TempPath);

    if (Result == EIrPatchLoadResult::Success)
    {
        /* 修复 P0-1：补丁加载成功后，通知 DHE 引擎更新受影响方法的执行模式缓存
         *  原实现仅有注释，DHE 缓存不更新，导致补丁不生效
         *  Phase 7 架构师审查 P1 修复：补丁名必须与 PatchLoader 注册的名称一致
         *  PatchLoader::LoadPatch 使用 FPaths::GetBaseFilename(PatchPath) 作为补丁名
         *  此处传入的是 TempPath（文件名为 OriginalName_GUID.ir2cpp）
         *  所以 GetPatchChangedMethods 必须使用 FPaths::GetBaseFilename(TempPath)
         *  而非原始 DllPath 的 BaseFilename，否则补丁名不匹配导致 DHE 缓存更新失败 */
        if (DheEnginePtr)
        {
            FString PatchName = FPaths::GetBaseFilename(TempPath);
            TArray<FIrMethodDef*> ChangedMethods = PatchLoaderPtr->GetPatchChangedMethods(PatchName);
            if (ChangedMethods.Num() > 0)
            {
                DheEnginePtr->BatchUpdateExecMode(ChangedMethods, EIrMethodExecMode::Interpreter);
            }
        }
    }

    return Result;
}

FIrPatchCompressor* FIrHotUpdateManager::GetPatchCompressor() const
{
    return PatchCompressorPtr;
}

void FIrHotUpdateManager::EnableProfiler()
{
    if (ProfilerPtr)
    {
        ProfilerPtr->Enable();
    }
}

void FIrHotUpdateManager::DisableProfiler()
{
    if (ProfilerPtr)
    {
        ProfilerPtr->Disable();
    }
}

FIrProfiler* FIrHotUpdateManager::GetProfiler() const
{
    return ProfilerPtr;
}

FIrUEProfilerBridge* FIrHotUpdateManager::GetUEProfilerBridge() const
{
    return UEProfilerBridgePtr;
}

void FIrHotUpdateManager::AttachDebugger()
{
    FIrScopeLock Lock(ManagerLock);

    if (!DebuggerPtr)
    {
        return;
    }

    /* 设置调试器的元数据上下文 */
    if (MetadataLoaderPtr && InterpreterPtr)
    {
        DebuggerPtr->SetMetadataContext(InterpreterPtr->GetMetadataContext());
    }

    /* 附加调试器到解释器实例 */
    if (InterpreterPtr)
    {
        DebuggerPtr->Attach(InterpreterPtr);
    }
    else
    {
        /* 无解释器实例时仍标记为已附加状态（等待解释器创建后关联） */
        DebuggerPtr->Attach(nullptr);
    }
}

void FIrHotUpdateManager::DetachDebugger()
{
    FIrScopeLock Lock(ManagerLock);

    if (!DebuggerPtr)
    {
        return;
    }

    /* 分离调试器 */
    DebuggerPtr->Detach();
}

FIrDebugger* FIrHotUpdateManager::GetDebugger() const
{
    return DebuggerPtr;
}

FIrDebugInfoGenerator* FIrHotUpdateManager::GetDebugInfoGenerator() const
{
    return DebugInfoGeneratorPtr;
}

FIrAotGenericSupplement* FIrHotUpdateManager::GetAotGenericSupplement() const
{
    return AotGenericSupplementPtr;
}

FIrGenericInstantiationGenerator* FIrHotUpdateManager::GetGenericInstantiationGenerator() const
{
    return GenericInstantiationGeneratorPtr;
}

FIrInterpreter* FIrHotUpdateManager::GetInterpreter() const
{
    return InterpreterPtr;
}

FIrCallDispatcher* FIrHotUpdateManager::GetCallDispatcher() const
{
    return CallDispatcherPtr;
}

FIrInlineCacheManager* FIrHotUpdateManager::GetInlineCacheManager() const
{
    return InlineCacheManagerPtr;
}

FIrGenericSharingManager* FIrHotUpdateManager::GetGenericSharingManager() const
{
    return GenericSharingManagerPtr;
}

FIrObjectMigrator* FIrHotUpdateManager::GetObjectMigrator() const
{
    return ObjectMigratorPtr;
}

FIrTypeLayoutManager* FIrHotUpdateManager::GetTypeLayoutManager() const
{
    return TypeLayoutManagerPtr;
}

FIrCardTable* FIrHotUpdateManager::GetCardTable() const
{
    return CardTablePtr;
}

FIrPlatformAdapter* FIrHotUpdateManager::GetPlatformAdapter() const
{
    return PlatformAdapterPtr;
}
