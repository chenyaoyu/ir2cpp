#include "IrMemoryManager.h"
#include "IrTypeRegistry.h"
#include "IrRuntimeTypes.h"

/** 构造函数 */
FIrMemoryManager::FIrMemoryManager()
    : TypeRegistry(nullptr)
    , TotalAllocatedBytes(0)
{
}

/** 析构函数 */
FIrMemoryManager::~FIrMemoryManager()
{
    // 释放所有已分配的对象内存
    for (auto& Pair : AllocatedObjects)
    {
        void* DataPtr = Pair.Key;
        // 数据指针前面对象头的位置才是真正的分配起始地址
        FIrRuntimeObjectHeader* Header = GetObjectHeader(DataPtr);
        if (Header != nullptr)
        {
            FMemory::Free(Header);
        }
    }

    AllocatedObjects.Empty();
    Errors.Empty();
    TypeRegistry = nullptr;
    TotalAllocatedBytes = 0;
}

/** 设置类型注册表引用 */
void FIrMemoryManager::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

/** 分配对象内存（含对象头） */
void* FIrMemoryManager::AllocateObject(int32_t TypeDefIndex, int32_t Size)
{
    // 计算总分配大小：对象头 + 数据区
    int32_t TotalSize = sizeof(FIrRuntimeObjectHeader) + Size;

    // 使用 FMemory::Malloc 分配内存
    void* RawPtr = FMemory::Malloc(TotalSize);
    if (RawPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("AllocateObject: 分配类型索引 %d 的对象内存失败，请求大小 %d"), TypeDefIndex, TotalSize));
        return nullptr;
    }

    // 初始化对象头
    FIrRuntimeObjectHeader* Header = static_cast<FIrRuntimeObjectHeader*>(RawPtr);
    Header->TypeDefIndex = TypeDefIndex;
    Header->VTablePtr = nullptr;
    Header->MonitorLock = 0;
    Header->RefCount = 1;

    // 从类型注册表获取虚函数表指针
    if (TypeRegistry != nullptr)
    {
        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(TypeDefIndex);
        if (TypeInfo != nullptr && TypeInfo->VTable.Num() > 0)
        {
            // 将 VTable 数组的数据指针赋值给对象头
            // 注意：VTable 数组由类型注册表持有生命周期
            Header->VTablePtr = const_cast<int32_t*>(TypeInfo->VTable.GetData());
            // VTable 存储的是方法索引（int32），需要转换为 void* 数组
            // 这里暂存原始指针，实际使用时需要进一步转换
        }
    }

    // 零填充数据区（对象头之后的部分）
    uint8* DataPtr = reinterpret_cast<uint8*>(RawPtr) + sizeof(FIrRuntimeObjectHeader);
    FMemory::Memzero(DataPtr, Size);

    // 追踪已分配对象（以数据指针为键）
    AllocatedObjects.Add(DataPtr, TotalSize);
    TotalAllocatedBytes += TotalSize;

    // 返回数据区指针（跳过对象头）
    return DataPtr;
}

/** 分配值类型内存（无对象头） */
void* FIrMemoryManager::AllocateValueType(int32_t Size)
{
    if (Size <= 0)
    {
        Errors.Add(TEXT("AllocateValueType: 请求分配的大小无效"));
        return nullptr;
    }

    void* Ptr = FMemory::Malloc(Size);
    if (Ptr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("AllocateValueType: 分配值类型内存失败，请求大小 %d"), Size));
        return nullptr;
    }

    // 零填充
    FMemory::Memzero(Ptr, Size);

    return Ptr;
}

/** 分配数组内存 */
void* FIrMemoryManager::AllocateArray(int32_t ElementTypeIndex, int32_t Length)
{
    // 从类型注册表获取元素类型的大小
    int32_t ElementSize = 0;
    if (TypeRegistry != nullptr)
    {
        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(ElementTypeIndex);
        if (TypeInfo != nullptr)
        {
            ElementSize = TypeInfo->InstanceSize;
        }
    }

    if (ElementSize <= 0)
    {
        // 默认使用指针大小作为元素大小
        ElementSize = sizeof(void*);
    }

    // 计算总大小：对象头 + 数组长度字段(int32) + 元素大小 * 数组长度
    int32_t TotalSize = sizeof(FIrRuntimeObjectHeader) + sizeof(int32_t) + ElementSize * Length;

    // 分配内存
    void* RawPtr = FMemory::Malloc(TotalSize);
    if (RawPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("AllocateArray: 分配数组内存失败，元素类型索引 %d，长度 %d"), ElementTypeIndex, Length));
        return nullptr;
    }

    // 初始化对象头
    FIrRuntimeObjectHeader* Header = static_cast<FIrRuntimeObjectHeader*>(RawPtr);
    Header->TypeDefIndex = ElementTypeIndex;
    Header->VTablePtr = nullptr;
    Header->MonitorLock = 0;
    Header->RefCount = 1;

    // 从类型注册表获取虚函数表指针
    if (TypeRegistry != nullptr)
    {
        const FIrRuntimeTypeInfo* TypeInfo = TypeRegistry->GetTypeInfo(ElementTypeIndex);
        if (TypeInfo != nullptr && TypeInfo->VTable.Num() > 0)
        {
            Header->VTablePtr = const_cast<int32_t*>(TypeInfo->VTable.GetData());
        }
    }

    // 数据区起始地址
    uint8* DataPtr = reinterpret_cast<uint8*>(RawPtr) + sizeof(FIrRuntimeObjectHeader);

    // 在数据区开头存储数组长度
    int32_t* LengthPtr = reinterpret_cast<int32_t*>(DataPtr);
    *LengthPtr = Length;

    // 零填充数组元素区域
    uint8* ElementsPtr = DataPtr + sizeof(int32_t);
    FMemory::Memzero(ElementsPtr, ElementSize * Length);

    // 追踪已分配对象
    AllocatedObjects.Add(DataPtr, TotalSize);
    TotalAllocatedBytes += TotalSize;

    // 返回数据区指针
    return DataPtr;
}

/** 释放对象内存 */
void FIrMemoryManager::FreeObject(void* ObjPtr)
{
    if (ObjPtr == nullptr)
    {
        return;
    }

    // 获取对象头（对象头在数据指针之前）
    FIrRuntimeObjectHeader* Header = GetObjectHeader(ObjPtr);
    if (Header == nullptr)
    {
        Errors.Add(TEXT("FreeObject: 无法获取对象头，指针可能无效"));
        return;
    }

    // 从追踪映射中移除
    int32_t* SizePtr = AllocatedObjects.Find(ObjPtr);
    if (SizePtr != nullptr)
    {
        TotalAllocatedBytes -= *SizePtr;
        AllocatedObjects.Remove(ObjPtr);
    }

    // 释放原始分配的内存（对象头指针，而非数据指针）
    FMemory::Free(Header);
}

/** 获取对象的类型索引 */
int32_t FIrMemoryManager::GetObjectTypeIndex(void* ObjPtr) const
{
    if (ObjPtr == nullptr)
    {
        return INDEX_NONE;
    }

    FIrRuntimeObjectHeader* Header = GetObjectHeader(ObjPtr);
    if (Header == nullptr)
    {
        return INDEX_NONE;
    }

    return Header->TypeDefIndex;
}

/** 获取对象头 */
FIrRuntimeObjectHeader* FIrMemoryManager::GetObjectHeader(void* ObjPtr) const
{
    if (ObjPtr == nullptr)
    {
        return nullptr;
    }

    // 对象头位于数据指针之前，向前偏移一个对象头的大小
    return reinterpret_cast<FIrRuntimeObjectHeader*>(
        reinterpret_cast<uint8*>(ObjPtr) - sizeof(FIrRuntimeObjectHeader)
    );
}

/** 从对象指针获取数据区起始地址（跳过对象头） */
uint8* FIrMemoryManager::GetObjectData(void* ObjPtr) const
{
    // 数据区直接从 ObjPtr 开始（ObjPtr 本身就是跳过对象头后的地址）
    return static_cast<uint8*>(ObjPtr);
}

/** 初始化对象内存（零填充） */
void FIrMemoryManager::InitObjectMemory(void* ObjPtr, int32_t Size)
{
    if (ObjPtr == nullptr || Size <= 0)
    {
        return;
    }

    // 零填充数据区
    FMemory::Memzero(ObjPtr, Size);
}

/** 增加引用计数 */
void FIrMemoryManager::AddRef(void* ObjPtr)
{
    if (ObjPtr == nullptr)
    {
        return;
    }

    FIrRuntimeObjectHeader* Header = GetObjectHeader(ObjPtr);
    if (Header == nullptr)
    {
        return;
    }

    // 原子递增引用计数
    FPlatformAtomics::InterlockedIncrement(&Header->RefCount);
}

/** 减少引用计数（引用计数为0时释放） */
void FIrMemoryManager::Release(void* ObjPtr)
{
    if (ObjPtr == nullptr)
    {
        return;
    }

    FIrRuntimeObjectHeader* Header = GetObjectHeader(ObjPtr);
    if (Header == nullptr)
    {
        return;
    }

    // 原子递减引用计数
    int32_t NewRefCount = FPlatformAtomics::InterlockedDecrement(&Header->RefCount);

    // 引用计数降为0时释放对象
    if (NewRefCount <= 0)
    {
        FreeObject(ObjPtr);
    }
}

/** 执行垃圾回收（标记-清除） */
void FIrMemoryManager::CollectGarbage()
{
    // 遍历所有已分配对象，释放引用计数 <= 0 的对象
    // 需要先收集待释放的指针，避免在迭代过程中修改映射
    TArray<void*> ObjectsToFree;

    for (auto& Pair : AllocatedObjects)
    {
        void* DataPtr = Pair.Key;
        FIrRuntimeObjectHeader* Header = GetObjectHeader(DataPtr);
        if (Header != nullptr && Header->RefCount <= 0)
        {
            ObjectsToFree.Add(DataPtr);
        }
    }

    // 执行释放
    for (void* ObjPtr : ObjectsToFree)
    {
        FreeObject(ObjPtr);
    }
}

/** 获取已分配对象数量 */
int32_t FIrMemoryManager::GetAllocatedObjectCount() const
{
    return AllocatedObjects.Num();
}

/** 获取已分配内存总量（字节） */
int64_t FIrMemoryManager::GetTotalAllocatedBytes() const
{
    return TotalAllocatedBytes;
}

/** 获取内存管理错误信息 */
const TArray<FString>& FIrMemoryManager::GetErrors() const
{
    return Errors;
}
