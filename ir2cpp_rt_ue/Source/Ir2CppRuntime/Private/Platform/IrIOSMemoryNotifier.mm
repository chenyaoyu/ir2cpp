// IrIOSMemoryNotifier.mm - iOS 内存压力通知桥接实现
// 使用 Objective-C++ 监听 UIApplicationDidReceiveMemoryWarningNotification
// 将 iOS 内存警告事件转换为 ir2cpp 运行时的内存压力级别回调
//
// 编译说明：
// 1. 此文件仅在 iOS/Mac 平台编译（.mm 扩展名触发 Objective-C++ 编译）
// 2. 非 iOS 平台不会编译此文件，PlatformAdapter.cpp 中的条件编译会使用空实现
// 3. iOS 构建时需将此文件加入 Build.cs 的 SourceFiles 列表

#include "Platform/IrIOSMemoryNotifier.h"

// 仅在 iOS 平台编译 Objective-C++ 实现
// Mac 平台不使用 UIKit（只有 AppKit），不注册内存压力通知
#if PLATFORM_IOS

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

/**
 * iOS 内存压力通知观察者封装类
 * 持有 NSNotificationCenter 观察者 token 和回调信息
 * 当收到内存警告通知时，调用注册的 C 回调函数
 */
@interface IrIOSMemoryObserver : NSObject
{
@private
    /* 内存压力回调函数指针 */
    IrMemoryPressureCallback Callback;
    /* 用户数据指针，回调时透传 */
    void* UserData;
    /* NSNotificationCenter 观察者对象 */
    id<NSObject> WarningObserver;
    /* 后台进入观察者对象（后台时触发低内存压力） */
    id<NSObject> BackgroundObserver;
}

/**
 * 初始化观察者
 * @param InCallback 内存压力回调函数指针
 * @param InUserData 用户数据指针
 * @return 初始化成功的观察者对象
 */
- (instancetype)initWithCallback:(IrMemoryPressureCallback)InCallback userData:(void*)InUserData;

/**
 * 注销所有通知观察者并释放资源
 */
- (void)unregister;

@end

@implementation IrIOSMemoryObserver

- (instancetype)initWithCallback:(IrMemoryPressureCallback)InCallback userData:(void*)InUserData
{
    self = [super init];
    if (self)
    {
        Callback = InCallback;
        UserData = InUserData;
        WarningObserver = nil;
        BackgroundObserver = nil;

        NSNotificationCenter* Center = [NSNotificationCenter defaultCenter];

        /* Phase 7 架构师审查 P1 修复：使用后台队列而非主队列处理内存压力回调
         *  原实现使用 [NSOperationQueue mainQueue]，回调在主线程触发
         *  PlatformAdapter::NotifyMemoryPressure 会调用 GC 回调，GC 回调内部获取 GCLock
         *  如果游戏线程持有 GCLock 执行 GC 操作时，主线程触发内存压力回调也尝试获取 GCLock
         *  会导致死锁（游戏线程等待主线程完成某操作时）
         *  修复方案：使用后台队列异步处理，避免阻塞主线程
         *  PlatformAdapter::NotifyMemoryPressure 内部使用 AdapterLock 保证线程安全 */
        NSOperationQueue* BackgroundQueue = [[NSOperationQueue alloc] init];
        [BackgroundQueue setMaxConcurrentOperationCount:1];
        [BackgroundQueue setQualityOfService:NSQualityOfServiceUtility];

        /* 监听 UIApplicationDidReceiveMemoryWarningNotification
         *  iOS 系统在内存紧张时发送此通知，应用应释放非必要资源
         *  根据系统文档，此通知表示内存压力已达到较高级别 */
        if (Center)
        {
            WarningObserver = [Center addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
                                                  object:nil
                                                   queue:BackgroundQueue
                                              usingBlock:^(NSNotification* Note)
            {
                (void)Note;
                /* iOS 内存警告对应 High 级别内存压力
                 *  触发全量 GC 释放内存 */
                if (Callback)
                {
                    Callback(IrMemoryPressureLevel_High, UserData);
                }
            }];

            /* 监听 UIApplicationDidEnterBackgroundNotification
             *  应用进入后台时触发 Low 级别内存压力
             *  主动释放缓存，降低被系统杀死的概率 */
            BackgroundObserver = [Center addObserverForName:UIApplicationDidEnterBackgroundNotification
                                                     object:nil
                                                      queue:BackgroundQueue
                                                 usingBlock:^(NSNotification* Note)
            {
                (void)Note;
                /* 应用进入后台，触发 Low 级别内存压力
                 *  执行增量 GC 释放非必要资源 */
                if (Callback)
                {
                    Callback(IrMemoryPressureLevel_Low, UserData);
                }
            }];
        }

        /* 释放后台队列所有权，NSNotificationCenter 会持有队列直到观察者被移除 */
        [BackgroundQueue release];
    }
    return self;
}

- (void)unregister
{
    NSNotificationCenter* Center = [NSNotificationCenter defaultCenter];
    if (Center)
    {
        if (WarningObserver)
        {
            [Center removeObserver:WarningObserver];
            WarningObserver = nil;
        }
        if (BackgroundObserver)
        {
            [Center removeObserver:BackgroundObserver];
            BackgroundObserver = nil;
        }
    }
    Callback = nil;
    UserData = nil;
}

- (void)dealloc
{
    [self unregister];
    [super dealloc];
}

@end

/* extern "C" 接口实现 */

void* IrRegisterIOSMemoryPressureNotification(IrMemoryPressureCallback Callback, void* UserData)
{
    if (!Callback)
    {
        return nullptr;
    }

    /* 创建并初始化观察者对象
     *  使用 autoreleasepool 确保临时对象被释放 */
    @autoreleasepool
    {
        IrIOSMemoryObserver* Observer = [[IrIOSMemoryObserver alloc] initWithCallback:Callback userData:UserData];
        if (Observer)
        {
            /* 返回不透明指针，调用方不感知 Objective-C 类型 */
            return (__bridge void*)Observer;
        }
    }
    return nullptr;
}

void IrUnregisterIOSMemoryPressureNotification(void* Observer)
{
    if (!Observer)
    {
        return;
    }

    @autoreleasepool
    {
        IrIOSMemoryObserver* Obj = (__bridge_transfer IrIOSMemoryObserver*)Observer;
        if (Obj)
        {
            /* unregister 后 release，释放对象所有权 */
            [Obj unregister];
            [Obj release];
        }
    }
}

#else /* PLATFORM_IOS */

/* 非 iOS 平台的空实现
 *  Mac 平台不使用 UIKit，不注册内存压力通知
 *  其他平台（Windows/Android/Linux）不会编译此 .mm 文件
 *  此处仅为完整性保留，确保链接器能找到符号 */

void* IrRegisterIOSMemoryPressureNotification(IrMemoryPressureCallback Callback, void* UserData)
{
    (void)Callback;
    (void)UserData;
    return nullptr;
}

void IrUnregisterIOSMemoryPressureNotification(void* Observer)
{
    (void)Observer;
}

#endif /* PLATFORM_IOS */
