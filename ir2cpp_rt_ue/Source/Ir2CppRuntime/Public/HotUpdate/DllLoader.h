#pragma once

#include "CoreMinimal.h"

/**
 * 跨平台 DLL 加载结果
 */
struct FIrDllLoadResult
{
    /** 平台句柄 */
    void* Handle = nullptr;
    /** DLL 数据指针（iOS 平台使用，直接映射到内存） */
    const uint8* DataPtr = nullptr;
    /** DLL 数据大小 */
    int32_t DataSize = 0;
    /** 是否成功加载 */
    bool bSuccess = false;
};

/**
 * 跨平台 DLL 加载器
 * Windows: LoadLibrary
 * Android: dlopen
 * iOS: 资源文件读取（不使用 dlopen）
 */
class FIrDllLoader
{
public:
    /** 构造函数 */
    FIrDllLoader();
    /** 析构函数 */
    ~FIrDllLoader();

    /** 加载 DLL（跨平台） */
    FIrDllLoadResult Load(const FString& DllPath);

    /** 卸载 DLL（跨平台） */
    void Unload(void* Handle);

    /** 获取 DLL 中的函数指针 */
    void* GetFunction(void* Handle, const FString& FunctionName);

    /** 判断当前平台是否支持动态库加载 */
    static bool IsDynamicLoadSupported();

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /** Windows 平台加载 */
    FIrDllLoadResult LoadWindows(const FString& DllPath);
    /** Android/Linux 平台加载 */
    FIrDllLoadResult LoadUnix(const FString& DllPath);
    /** iOS 平台加载（读取资源文件） */
    FIrDllLoadResult LoadIOS(const FString& DllPath);

    /** 最后的错误信息 */
    FString LastError;
};
