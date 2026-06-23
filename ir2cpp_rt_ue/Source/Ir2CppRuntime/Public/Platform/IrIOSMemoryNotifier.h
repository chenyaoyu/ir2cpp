#pragma once

#include "CoreMinimal.h"

/**
 * iOS 内存压力通知桥接接口
 * 提供纯 C 接口，使 PlatformAdapter.cpp 可以在非 iOS 环境下也能编译
 * 实际实现在 IrIOSMemoryNotifier.mm 中，使用 Objective-C++ 监听
 * UIApplicationDidReceiveMemoryWarningNotification
 *
 * 设计要点：
 * 1. 纯 C 接口（extern "C"），避免 C++ name mangling 问题
 * 2. 回调函数指针传递内存压力级别，与 EIrMemoryPressureLevel 对齐
 * 3. 返回不透明指针（void*）作为观察者句柄，用于注销时识别
 * 4. 非 iOS 平台编译时，这些函数为空实现，不影响其他平台
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 内存压力级别枚举（与 EIrMemoryPressureLevel 对齐）
 * 必须保持与 PlatformAdapter.h 中 EIrMemoryPressureLevel 的数值一致
 */
typedef enum IrMemoryPressureLevel
{
    IrMemoryPressureLevel_None = 0,        /* 无内存压力 */
    IrMemoryPressureLevel_Low = 1,         /* 低内存压力，建议增量 GC */
    IrMemoryPressureLevel_High = 2,        /* 高内存压力，触发全量 GC */
    IrMemoryPressureLevel_Critical = 3,    /* 临界内存压力，触发全量 GC 并释放缓存 */
} IrMemoryPressureLevel;

/**
 * 内存压力回调函数类型
 * @param Level 内存压力级别
 * @param UserData 用户数据指针，注册时传入，回调时透传
 */
typedef void (*IrMemoryPressureCallback)(IrMemoryPressureLevel Level, void* UserData);

/**
 * 注册 iOS 内存压力通知
 * 监听 UIApplicationDidReceiveMemoryWarningNotification 和
 * UIApplicationDidEnterBackgroundNotification（后台时降低内存压力）
 *
 * @param Callback 内存压力回调函数指针
 * @param UserData 用户数据指针，回调时透传
 * @return 观察者句柄（不透明指针），注销时使用；nullptr 表示注册失败或非 iOS 平台
 */
void* IrRegisterIOSMemoryPressureNotification(IrMemoryPressureCallback Callback, void* UserData);

/**
 * 注销 iOS 内存压力通知
 * @param Observer 观察者句柄（IrRegisterIOSMemoryPressureNotification 返回值）
 */
void IrUnregisterIOSMemoryPressureNotification(void* Observer);

#ifdef __cplusplus
} /* extern "C" */
#endif
