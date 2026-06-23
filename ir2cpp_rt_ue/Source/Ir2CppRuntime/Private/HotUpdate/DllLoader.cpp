#include "HotUpdate/DllLoader.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformMemory.h"

FIrDllLoader::FIrDllLoader()
{
}

FIrDllLoader::~FIrDllLoader()
{
}

FIrDllLoadResult FIrDllLoader::Load(const FString& DllPath)
{
    LastError.Empty();

#if PLATFORM_WINDOWS
    return LoadWindows(DllPath);
#elif PLATFORM_ANDROID || PLATFORM_LINUX
    return LoadUnix(DllPath);
#elif PLATFORM_IOS
    return LoadIOS(DllPath);
#else
    LastError = TEXT("不支持的平台 ");
    FIrDllLoadResult Result;
    return Result;
#endif
}

void FIrDllLoader::Unload(void* Handle)
{
    if (!Handle)
    {
        return;
    }

#if PLATFORM_IOS
    /* iOS 平台：释放之前 new[] 分配的内存 */
    uint8* DataPtr = static_cast<uint8*>(Handle);
    delete[] DataPtr;
#else
    /* Windows/Android/Linux 平台：使用 UE 封装释放动态库句柄 */
    FPlatformProcess::FreeDllHandle(Handle);
#endif
}

void* FIrDllLoader::GetFunction(void* Handle, const FString& FunctionName)
{
    if (!Handle)
    {
        return nullptr;
    }

#if PLATFORM_IOS
    /* iOS 平台不支持动态库加载，无法获取函数指针 */
    LastError = TEXT("iOS 平台不支持获取动态库函数指针 ");
    return nullptr;
#else
    /* Windows/Android/Linux 平台：使用 UE 封装获取导出函数 */
    return FPlatformProcess::GetDllExport(Handle, *FunctionName);
#endif
}

bool FIrDllLoader::IsDynamicLoadSupported()
{
#if PLATFORM_IOS
    return false;
#else
    return true;
#endif
}

FString FIrDllLoader::GetLastError() const
{
    return LastError;
}

FIrDllLoadResult FIrDllLoader::LoadWindows(const FString& DllPath)
{
    FIrDllLoadResult Result;

    /* 使用 UE 封装的 LoadLibrary 加载 DLL */
    void* Handle = FPlatformProcess::GetDllHandle(*DllPath);
    if (!Handle)
    {
        LastError = FString::Printf(TEXT("Windows: 无法加载 DLL %s "), *DllPath);
        Result.bSuccess = false;
        return Result;
    }

    Result.Handle = Handle;
    Result.bSuccess = true;
    return Result;
}

FIrDllLoadResult FIrDllLoader::LoadUnix(const FString& DllPath)
{
    FIrDllLoadResult Result;

    /* 使用 UE 封装的 dlopen 加载动态库 */
    void* Handle = FPlatformProcess::GetDllHandle(*DllPath);
    if (!Handle)
    {
        LastError = FString::Printf(TEXT("Unix: 无法加载动态库 %s "), *DllPath);
        Result.bSuccess = false;
        return Result;
    }

    Result.Handle = Handle;
    Result.bSuccess = true;
    return Result;
}

FIrDllLoadResult FIrDllLoader::LoadIOS(const FString& DllPath)
{
    FIrDllLoadResult Result;

    /* iOS 平台不支持 dlopen，读取文件到内存 */
    TArray<uint8> FileData;
    if (!FFileHelper::LoadFileToArray(FileData, *DllPath))
    {
        LastError = FString::Printf(TEXT("iOS: 无法读取文件 %s "), *DllPath);
        Result.bSuccess = false;
        return Result;
    }

    if (FileData.Num() == 0)
    {
        LastError = TEXT("iOS: 文件内容为空 ");
        Result.bSuccess = false;
        return Result;
    }

    /* 分配持久内存并拷贝数据，保持数据生命周期直到 Unload 调用 */
    int32_t DataSize = FileData.Num();
    uint8* DataCopy = new uint8[DataSize];
    FMemory::Memcpy(DataCopy, FileData.GetData(), DataSize);

    Result.DataPtr = DataCopy;
    Result.DataSize = DataSize;
    Result.Handle = DataCopy;
    Result.bSuccess = true;
    return Result;
}
