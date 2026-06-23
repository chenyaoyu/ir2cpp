#include "Metadata/TypeRegistry.h"
#include "Metadata/MetadataTypes.h"

FIrTypeRegistry::FIrTypeRegistry()
{
}

FIrTypeRegistry::~FIrTypeRegistry()
{
    Clear();
}

bool FIrTypeRegistry::RegisterType(FIrTypeDef* TypeDef)
{
    FIrScopeLock Lock(RegistryLock);
    if (!TypeDef)
    {
        return false;
    }

    /* 检查是否已注册（按名称） */
    if (NameToType.Contains(TypeDef->Name))
    {
        return false;
    }

    /* 分配类型 ID（如果尚未分配） */
    if (TypeDef->TypeId < 0)
    {
        TypeDef->TypeId = AllocateTypeId();
    }

    /* 添加到名称映射 */
    NameToType.Add(TypeDef->Name, TypeDef);

    /* 添加到 ID 映射 */
    IdToType.Add(TypeDef->TypeId, TypeDef);

    /* 如果有关联的 UClass，添加到 UClass 映射 */
    if (TypeDef->UeClass != nullptr)
    {
        UeClassToType.Add(TWeakObjectPtr<UClass>(TypeDef->UeClass), TypeDef);
    }

    /* 添加到列表 */
    AllTypes.Add(TypeDef);

    return true;
}

bool FIrTypeRegistry::UnregisterType(const FString& TypeName)
{
    FIrScopeLock Lock(RegistryLock);
    /* 查找类型定义 */
    FIrTypeDef** Found = NameToType.Find(TypeName);
    if (!Found)
    {
        return false;
    }

    FIrTypeDef* TypeDef = *Found;

    /* 从名称映射移除 */
    NameToType.Remove(TypeName);

    /* 从 ID 映射移除 */
    IdToType.Remove(TypeDef->TypeId);

    /* 从 UClass 映射移除 */
    if (TypeDef->UeClass != nullptr)
    {
        UeClassToType.Remove(TWeakObjectPtr<UClass>(TypeDef->UeClass));
    }

    /* 从列表移除 */
    AllTypes.Remove(TypeDef);

    return true;
}

FIrTypeDef* FIrTypeRegistry::FindByName(const FString& TypeName) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RegistryLock));
    FIrTypeDef* const* Found = NameToType.Find(TypeName);
    return Found ? *Found : nullptr;
}

FIrTypeDef* FIrTypeRegistry::FindById(int32_t TypeId) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RegistryLock));
    FIrTypeDef* const* Found = IdToType.Find(TypeId);
    return Found ? *Found : nullptr;
}

FIrTypeDef* FIrTypeRegistry::FindByUClass(UClass* Class) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RegistryLock));
    if (!Class)
    {
        return nullptr;
    }

    FIrTypeDef* const* Found = UeClassToType.Find(TWeakObjectPtr<UClass>(Class));
    return Found ? *Found : nullptr;
}

int32_t FIrTypeRegistry::GetCount() const
{
    return AllTypes.Num();
}

const TArray<FIrTypeDef*>& FIrTypeRegistry::GetAllTypes() const
{
    return AllTypes;
}

void FIrTypeRegistry::Clear()
{
    /* 释放所有类型定义的内存 */
    for (FIrTypeDef* TypeDef : AllTypes)
    {
        if (TypeDef)
        {
            /* 释放静态字段存储 */
            if (TypeDef->StaticFields)
            {
                FMemory::Free(TypeDef->StaticFields);
                TypeDef->StaticFields = nullptr;
            }
            delete TypeDef;
        }
    }

    NameToType.Empty();
    IdToType.Empty();
    UeClassToType.Empty();
    AllTypes.Empty();
    NextTypeId = 0;
}

int32_t FIrTypeRegistry::AllocateTypeId()
{
    return NextTypeId++;
}
