#include "Bridge/WrapperCodeGenerator.h"
#include "Bridge/CrossDomainCallManager.h"
#include "Interpreter/Interpreter.h"
#include "Interpreter/StackFrame.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

FIrWrapperCodeGenerator::FIrWrapperCodeGenerator()
    : Interpreter(nullptr)
    , MetadataContext(nullptr)
    , CrossDomainManager(nullptr)
    , bInitialized(false)
{
}

FIrWrapperCodeGenerator::~FIrWrapperCodeGenerator()
{
    Shutdown();
}

bool FIrWrapperCodeGenerator::Initialize()
{
    if (bInitialized)
    {
        return true;
    }

    AllocatedContexts.Empty();
    AllocatedMemoryBlocks.Empty();

    bInitialized = true;
    return true;
}

void FIrWrapperCodeGenerator::Shutdown()
{
    if (!bInitialized)
    {
        return;
    }

    /* 释放所有wrapper上下文 */
    FIrScopeLock Lock(GeneratorLock);
    for (FWrapperContext* Context : AllocatedContexts)
    {
        if (Context)
        {
            delete Context;
        }
    }
    AllocatedContexts.Empty();

    /* 释放所有可执行内存块 */
    for (auto& Pair : AllocatedMemoryBlocks)
    {
        if (Pair.Key)
        {
            FreeExecutableMemory(Pair.Key, Pair.Value);
        }
    }
    AllocatedMemoryBlocks.Empty();

    bInitialized = false;
}

void FIrWrapperCodeGenerator::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

void FIrWrapperCodeGenerator::SetMetadataContext(FIrMetadataContext* InContext)
{
    MetadataContext = InContext;
}

void FIrWrapperCodeGenerator::SetCrossDomainCallManager(FIrCrossDomainCallManager* InManager)
{
    CrossDomainManager = InManager;
}

FIrWrapperInfo FIrWrapperCodeGenerator::GenerateAotToHotUpdateWrapper(FIrMethodDef* MethodDef)
{
    FIrWrapperInfo WrapperInfo;

    if (!MethodDef)
    {
        LastError = TEXT("GenerateAotToHotUpdateWrapper: 方法定义为空");
        return WrapperInfo;
    }

    if (!MethodDef->bIsHotUpdate || !MethodDef->IrCode || MethodDef->IrCodeSize == 0)
    {
        LastError = FString::Printf(TEXT("GenerateAotToHotUpdateWrapper: 方法 %s 不是热更新方法或 IR 代码为空"), *MethodDef->Name);
        return WrapperInfo;
    }

    /* 创建wrapper上下文，携带方法定义和解释器引用 */
    FWrapperContext* Context = CreateWrapperContext(MethodDef, true, nullptr);
    if (!Context)
    {
        LastError = TEXT("GenerateAotToHotUpdateWrapper: 创建wrapper上下文失败");
        return WrapperInfo;
    }

    /* 填充wrapper信息
     * NativeFunctionPtr 指向上下文结构（包含静态thunk函数指针）
     * 调用时通过上下文中的解释器实例执行热更新方法 */
    WrapperInfo.Direction = EIrCallDirection::AotToHotUpdate;
    WrapperInfo.WrapperType = InferWrapperType(MethodDef, EIrCallDirection::AotToHotUpdate);
    WrapperInfo.MethodName = MethodDef->Name;
    WrapperInfo.NativeFunctionPtr = Context;
    WrapperInfo.ParamCount = MethodDef->ParamCount;
    WrapperInfo.bHasReturn = (MethodDef->ReturnType != EIrTypeKind::Void);
    WrapperInfo.bIsValueTypeReturn = IsValueTypeReturn(MethodDef);
    WrapperInfo.BoxedParamIndices = CollectBoxedParamIndices(MethodDef);

    return WrapperInfo;
}

FIrWrapperInfo FIrWrapperCodeGenerator::GenerateHotUpdateToAotWrapper(FIrMethodDef* MethodDef, void* NativePtr)
{
    FIrWrapperInfo WrapperInfo;

    if (!MethodDef)
    {
        LastError = TEXT("GenerateHotUpdateToAotWrapper: 方法定义为空");
        return WrapperInfo;
    }

    /* 允许 NativePtr 为 nullptr（延迟绑定模式）
     * 实际调用时通过 CrossDomainCallManager::FindAotMethodPtr 查找原生指针
     * 这使得 wrapper 生成时不需要预先注册 AOT 方法指针 */

    /* 创建wrapper上下文，携带方法定义和AOT原生函数指针
     * NativePtr 可为 nullptr，表示延迟绑定 */
    FWrapperContext* Context = CreateWrapperContext(MethodDef, false, NativePtr);
    if (!Context)
    {
        LastError = TEXT("GenerateHotUpdateToAotWrapper: 创建wrapper上下文失败");
        return WrapperInfo;
    }

    /* 填充wrapper信息
     * 热更新→AOT方向，wrapper从栈帧提取参数后调用原生函数指针 */
    WrapperInfo.Direction = EIrCallDirection::HotUpdateToAot;
    WrapperInfo.WrapperType = InferWrapperType(MethodDef, EIrCallDirection::HotUpdateToAot);
    WrapperInfo.MethodName = MethodDef->Name;
    WrapperInfo.NativeFunctionPtr = Context;
    WrapperInfo.ParamCount = MethodDef->ParamCount;
    WrapperInfo.bHasReturn = (MethodDef->ReturnType != EIrTypeKind::Void);
    WrapperInfo.bIsValueTypeReturn = IsValueTypeReturn(MethodDef);
    WrapperInfo.BoxedParamIndices = CollectBoxedParamIndices(MethodDef);

    return WrapperInfo;
}

FIrWrapperInfo FIrWrapperCodeGenerator::GenerateBoxThunk(int32_t TypeId)
{
    FIrWrapperInfo WrapperInfo;

    if (TypeId < 0)
    {
        LastError = TEXT("GenerateBoxThunk: 类型ID无效");
        return WrapperInfo;
    }

    /* 装箱thunk不需要方法定义，使用空上下文 */
    FWrapperContext* Context = CreateWrapperContext(nullptr, true, nullptr);
    if (!Context)
    {
        LastError = TEXT("GenerateBoxThunk: 创建wrapper上下文失败");
        return WrapperInfo;
    }

    WrapperInfo.Direction = EIrCallDirection::HotUpdateToAot;
    WrapperInfo.WrapperType = EIrWrapperType::BoxThunk;
    WrapperInfo.MethodId = TypeId;
    WrapperInfo.MethodName = TEXT("BoxThunk");
    WrapperInfo.NativeFunctionPtr = Context;
    WrapperInfo.ParamCount = 1;
    WrapperInfo.bHasReturn = true;
    WrapperInfo.bIsValueTypeReturn = false;

    return WrapperInfo;
}

FIrWrapperInfo FIrWrapperCodeGenerator::GenerateUnboxThunk(int32_t TypeId)
{
    FIrWrapperInfo WrapperInfo;

    if (TypeId < 0)
    {
        LastError = TEXT("GenerateUnboxThunk: 类型ID无效");
        return WrapperInfo;
    }

    /* 拆箱thunk不需要方法定义，使用空上下文 */
    FWrapperContext* Context = CreateWrapperContext(nullptr, true, nullptr);
    if (!Context)
    {
        LastError = TEXT("GenerateUnboxThunk: 创建wrapper上下文失败");
        return WrapperInfo;
    }

    WrapperInfo.Direction = EIrCallDirection::AotToHotUpdate;
    WrapperInfo.WrapperType = EIrWrapperType::UnboxThunk;
    WrapperInfo.MethodId = TypeId;
    WrapperInfo.MethodName = TEXT("UnboxThunk");
    WrapperInfo.NativeFunctionPtr = Context;
    WrapperInfo.ParamCount = 1;
    WrapperInfo.bHasReturn = true;
    WrapperInfo.bIsValueTypeReturn = true;

    return WrapperInfo;
}

void* FIrWrapperCodeGenerator::AllocateExecutableMemory(int32_t Size)
{
    if (Size <= 0)
    {
        LastError = TEXT("AllocateExecutableMemory: 大小无效");
        return nullptr;
    }

#if PLATFORM_IOS
    /* iOS 平台受 W^X（Write XOR Execute）限制，禁止同时拥有可写和可执行权限的内存
     * mmap PROT_EXEC 在 iOS 上会失败，无法生成 JIT 代码
     * fallback 到解释执行模式，返回 nullptr 让调用方走解释器路径 */
    LastError = TEXT("AllocateExecutableMemory: iOS 平台不支持 JIT，fallback 到解释执行");
    return nullptr;
#else
    void* Ptr = nullptr;

#if PLATFORM_WINDOWS
    /* Windows 使用 VirtualAlloc 申请可执行内存 */
    Ptr = VirtualAlloc(nullptr, Size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!Ptr)
    {
        LastError = TEXT("AllocateExecutableMemory: VirtualAlloc 失败");
        return nullptr;
    }
#else
    /* POSIX 平台使用 mmap 申请可执行内存
     * 注意：iOS 上 W^X 限制，需要先申请 PROT_WRITE 写入代码，再 mprotect 改为 PROT_EXEC
     * 这里直接申请 RWX 权限，iOS 上会失败，需要 fallback 到解释执行 */
    Ptr = mmap(nullptr, Size, PROT_READ | PROT_WRITE | PROT_EXEC,
               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Ptr == MAP_FAILED)
    {
        LastError = TEXT("AllocateExecutableMemory: mmap 失败");
        return nullptr;
    }
#endif

    /* 记录已分配的内存块，用于析构时清理 */
    FIrScopeLock Lock(GeneratorLock);
    AllocatedMemoryBlocks.Add(Ptr, Size);

    return Ptr;
#endif
}

void FIrWrapperCodeGenerator::FreeExecutableMemory(void* Ptr, int32_t Size)
{
    if (!Ptr || Size <= 0)
    {
        return;
    }

#if PLATFORM_WINDOWS
    VirtualFree(Ptr, 0, MEM_RELEASE);
#else
    munmap(Ptr, Size);
#endif
}

FString FIrWrapperCodeGenerator::GetLastError() const
{
    return LastError;
}

void FIrWrapperCodeGenerator::AotToHotUpdateThunk(FWrapperContext* Context, void** Args, int32_t ArgCount, void* RetValue)
{
    /* AOT→热更新wrapper入口
     * 从上下文获取方法定义和解释器，调用解释器执行热更新方法 */
    if (!Context || !Context->MethodDef || !Context->Interpreter)
    {
        return;
    }

    /* 通过解释器执行热更新方法
     * 解释器内部会设置StackFrame，将参数压入栈，执行IR代码 */
    EIrExecResult Result = Context->Interpreter->Execute(
        Context->MethodDef, Args, ArgCount, RetValue);

    if (Result != EIrExecResult::Success)
    {
        /* 异常已在解释器的全局异常状态中，保留异常对象供上层方法处理 */
    }
}

void FIrWrapperCodeGenerator::HotUpdateToAotThunk(FWrapperContext* Context, void** Args, int32_t ArgCount, void* RetValue)
{
    /* 热更新→AOTwrapper入口
     * 从上下文获取AOT原生函数指针，直接调用原生方法 */
    if (!Context || !Context->NativePtr)
    {
        return;
    }

    /* AOT 方法的函数签名为 void(*)(void**, void**)
     * 第一个参数是参数指针数组，第二个参数是返回值指针
     * 这与 CallDispatcher::CallAotMethod 保持一致 */
    typedef void(*AotMethodGeneric)(void**, void**);
    AotMethodGeneric AotFn = reinterpret_cast<AotMethodGeneric>(Context->NativePtr);

    /* 执行 AOT 方法 */
    AotFn(Args, RetValue);
}

void* FIrWrapperCodeGenerator::BoxThunk(FWrapperContext* Context, void* Value, int32_t Size)
{
    /* 装箱thunk入口
     * 将值类型数据装箱为引用类型对象
     * 通过跨域调用管理器的BoxValue接口完成实际装箱 */
    if (!Context || !Context->Manager || !Value || Size <= 0)
    {
        return nullptr;
    }

    /* 使用跨域调用管理器进行装箱
     * TypeId存储在上下文的方法定义中（装箱thunk复用MethodDef字段存储TypeId） */
    int32_t TypeId = Context->MethodDef ? reinterpret_cast<intptr_t>(Context->MethodDef) : 0;
    return Context->Manager->BoxValue(Value, TypeId, Size);
}

void FIrWrapperCodeGenerator::UnboxThunk(FWrapperContext* Context, void* BoxedPtr, void* OutValue, int32_t Size)
{
    /* 拆箱thunk入口
     * 将引用类型对象拆箱为值类型数据
     * 通过跨域调用管理器的UnboxValue接口完成实际拆箱 */
    if (!Context || !Context->Manager || !BoxedPtr || !OutValue || Size <= 0)
    {
        return;
    }

    /* 使用跨域调用管理器进行拆箱 */
    int32_t TypeId = Context->MethodDef ? reinterpret_cast<intptr_t>(Context->MethodDef) : 0;
    Context->Manager->UnboxValue(BoxedPtr, TypeId, OutValue, Size);
}

FIrWrapperCodeGenerator::FWrapperContext* FIrWrapperCodeGenerator::CreateWrapperContext(
    FIrMethodDef* MethodDef, bool bIsAotToHotUpdate, void* NativePtr)
{
    FWrapperContext* Context = new FWrapperContext();
    Context->MethodDef = MethodDef;
    Context->Interpreter = Interpreter;
    Context->Manager = CrossDomainManager;
    Context->bIsAotToHotUpdate = bIsAotToHotUpdate;
    Context->NativePtr = NativePtr;

    FIrScopeLock Lock(GeneratorLock);
    AllocatedContexts.Add(Context);

    return Context;
}

void FIrWrapperCodeGenerator::DestroyWrapperContext(FWrapperContext* Context)
{
    if (!Context)
    {
        return;
    }

    FIrScopeLock Lock(GeneratorLock);
    AllocatedContexts.Remove(Context);
    delete Context;
}

EIrWrapperType FIrWrapperCodeGenerator::InferWrapperType(FIrMethodDef* MethodDef, EIrCallDirection Direction) const
{
    if (!MethodDef)
    {
        return EIrWrapperType::DirectCall;
    }

    /* 检查是否有值类型参数需要装箱 */
    bool bHasValueTypeParam = false;
    for (int32_t i = 0; i < MethodDef->ParamTypes.Num(); ++i)
    {
        if (MethodDef->ParamTypes[i] == EIrTypeKind::ValueType)
        {
            bHasValueTypeParam = true;
            break;
        }
    }

    /* 检查返回值是否为值类型 */
    bool bIsValueTypeReturn = IsValueTypeReturn(MethodDef);

    /* 如果有值类型参数或值类型返回，需要装箱/拆箱thunk */
    if (bHasValueTypeParam || bIsValueTypeReturn)
    {
        return EIrWrapperType::BoxThunk;
    }

    /* AOT与热更新调用约定不同时使用适配器调用 */
    if (Direction == EIrCallDirection::AotToHotUpdate ||
        Direction == EIrCallDirection::HotUpdateToAot)
    {
        return EIrWrapperType::AdapterCall;
    }

    return EIrWrapperType::DirectCall;
}

TArray<int32_t> FIrWrapperCodeGenerator::CollectBoxedParamIndices(FIrMethodDef* MethodDef) const
{
    TArray<int32_t> Indices;

    if (!MethodDef)
    {
        return Indices;
    }

    /* 收集所有值类型参数的索引 */
    for (int32_t i = 0; i < MethodDef->ParamTypes.Num(); ++i)
    {
        if (MethodDef->ParamTypes[i] == EIrTypeKind::ValueType)
        {
            Indices.Add(i);
        }
    }

    return Indices;
}

bool FIrWrapperCodeGenerator::IsValueTypeReturn(FIrMethodDef* MethodDef) const
{
    if (!MethodDef)
    {
        return false;
    }

    /* 返回值为值类型时需要拆箱处理 */
    return (MethodDef->ReturnType == EIrTypeKind::ValueType);
}
