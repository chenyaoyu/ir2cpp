#pragma once

#include "CoreMinimal.h"
#include "Profiler/IrBenchmark.h"

/**
 * 内置基准测试套件注册器
 * 提供注册 ir2cpp 运行时核心组件基准测试的功能
 */
class FIrBuiltinBenchmarks
{
public:
    /**
     * 创建并注册所有内置基准测试套件到框架
     * @param Framework 基准测试框架引用
     */
    static void RegisterAll(FIrBenchmarkFramework& Framework);

    /**
     * 创建 Safepoint 机制性能测试套件
     * 测试 Safepoint 检查点的开销和 STW 响应时间
     * @return 测试套件指针
     */
    static TUniquePtr<FIrBenchmarkSuite> CreateSafepointSuite();

    /**
     * 创建内联缓存性能测试套件
     * 测试单态/多态/超态内联缓存的命中率和查找开销
     * @return 测试套件指针
     */
    static TUniquePtr<FIrBenchmarkSuite> CreateInlineCacheSuite();

    /**
     * 创建 GC 写屏障性能测试套件
     * 测试写屏障的开销和对象追踪性能
     * @return 测试套件指针
     */
    static TUniquePtr<FIrBenchmarkSuite> CreateGCWriteBarrierSuite();

    /**
     * 创建对象分配性能测试套件
     * 测试对象分配和释放的性能
     * @return 测试套件指针
     */
    static TUniquePtr<FIrBenchmarkSuite> CreateObjectAllocationSuite();

    /**
     * 创建类型注册表查找性能测试套件
     * 测试类型/方法/字段注册表的查找性能
     * @return 测试套件指针
     */
    static TUniquePtr<FIrBenchmarkSuite> CreateRegistryLookupSuite();
};
