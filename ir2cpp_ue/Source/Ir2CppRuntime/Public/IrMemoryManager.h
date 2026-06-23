#pragma once

#include "CoreMinimal.h"
#include "IrRuntimeTypes.h"

/**
 * 运行时内存管理器
 * 管理 IR 运行时创建的对象的内存分配和回收
 * 参考 il2cpp 的 gc::GarbageCollector 和 vm::Object
 */
class IR2CPPRUNTIME_API FIrMemoryManager
{
public:
    /** 构造函数 */
    FIrMemoryManager();
    /** 析构函数 */
    ~FIrMemoryManager();

    /** 设置类型注册表引用 */
    void SetTypeRegistry(class FIrTypeRegistry* InRegistry);

    /** 分配对象内存（含对象头） */
    void* AllocateObject(int32_t TypeDefIndex, int32_t Size);

    /** 分配值类型内存（无对象头） */
    void* AllocateValueType(int32_t Size);

    /** 分配数组内存 */
    void* AllocateArray(int32_t ElementTypeIndex, int32_t Length);

    /** 释放对象内存 */
    void FreeObject(void* ObjPtr);

    /** 获取对象的类型索引 */
    int32_t GetObjectTypeIndex(void* ObjPtr) const;

    /** 获取对象头 */
    FIrRuntimeObjectHeader* GetObjectHeader(void* ObjPtr) const;

    /** 从对象指针获取数据区起始地址（跳过对象头） */
    uint8* GetObjectData(void* ObjPtr) const;

    /** 初始化对象内存（零填充） */
    void InitObjectMemory(void* ObjPtr, int32_t Size);

    /** 增加引用计数 */
    void AddRef(void* ObjPtr);

    /** 减少引用计数（引用计数为0时释放） */
    void Release(void* ObjPtr);

    /** 执行垃圾回收（标记-清除） */
    void CollectGarbage();

    /** 获取已分配对象数量 */
    int32_t GetAllocatedObjectCount() const;

    /** 获取已分配内存总量（字节） */
    int64_t GetTotalAllocatedBytes() const;

    /** 获取内存管理错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** 已分配对象追踪（对象指针→分配大小） */
    TMap<void*, int32_t> AllocatedObjects;
    /** 已分配内存总量 */
    int64_t TotalAllocatedBytes;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
