#include "Metadata/MethodRegistry.h"
#include "Metadata/MetadataTypes.h"

FIrMethodRegistry::FIrMethodRegistry()
{
}

FIrMethodRegistry::~FIrMethodRegistry()
{
    Clear();
}

bool FIrMethodRegistry::RegisterMethod(FIrMethodDef* MethodDef)
{
    FIrScopeLock Lock(RegistryLock);
    if (!MethodDef)
    {
        return false;
    }

    /* 检查是否已注册（按名称） */
    if (NameToMethod.Contains(MethodDef->Name))
    {
        return false;
    }

    /* 添加到名称映射 */
    NameToMethod.Add(MethodDef->Name, MethodDef);

    /* 添加到 ID 映射（使用方法在列表中的索引作为 ID） */
    int32_t MethodId = AllocateMethodId();
    IdToMethod.Add(MethodId, MethodDef);

    /* 添加到声明类型映射：使用声明类型名称作为键 */
    FString DeclaringTypeName = MethodDef->DeclaringType ? MethodDef->DeclaringType->Name : FString();
    TypeToMethods.FindOrAdd(DeclaringTypeName).Add(MethodDef);

    /* 添加到列表 */
    AllMethods.Add(MethodDef);

    return true;
}

bool FIrMethodRegistry::UnregisterMethod(const FString& MethodName)
{
    FIrScopeLock Lock(RegistryLock);
    /* 查找方法定义 */
    FIrMethodDef** Found = NameToMethod.Find(MethodName);
    if (!Found)
    {
        return false;
    }

    FIrMethodDef* MethodDef = *Found;

    /* 从名称映射移除 */
    NameToMethod.Remove(MethodName);

    /* 从 ID 映射移除 */
    for (auto It = IdToMethod.CreateIterator(); It; ++It)
    {
        if (It.Value() == MethodDef)
        {
            It.RemoveCurrent();
            break;
        }
    }

    /* 从声明类型映射移除 */
    for (auto& Pair : TypeToMethods)
    {
        Pair.Value.Remove(MethodDef);
    }

    /* 从列表移除 */
    AllMethods.Remove(MethodDef);

    return true;
}

FIrMethodDef* FIrMethodRegistry::FindByName(const FString& MethodName) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RegistryLock));
    FIrMethodDef* const* Found = NameToMethod.Find(MethodName);
    return Found ? *Found : nullptr;
}

FIrMethodDef* FIrMethodRegistry::FindById(int32_t MethodId) const
{
    FIrScopeLock Lock(const_cast<FCriticalSection&>(RegistryLock));
    FIrMethodDef* const* Found = IdToMethod.Find(MethodId);
    return Found ? *Found : nullptr;
}

TArray<FIrMethodDef*> FIrMethodRegistry::FindByDeclaringType(const FString& TypeName) const
{
    const TArray<FIrMethodDef*>* Found = TypeToMethods.Find(TypeName);
    return Found ? *Found : TArray<FIrMethodDef*>();
}

int32_t FIrMethodRegistry::GetCount() const
{
    return AllMethods.Num();
}

const TArray<FIrMethodDef*>& FIrMethodRegistry::GetAllMethods() const
{
    return AllMethods;
}

void FIrMethodRegistry::Clear()
{
    /* 释放所有方法定义的内存 */
    for (FIrMethodDef* MethodDef : AllMethods)
    {
        if (MethodDef)
        {
            delete MethodDef;
        }
    }

    NameToMethod.Empty();
    IdToMethod.Empty();
    TypeToMethods.Empty();
    AllMethods.Empty();
    NextMethodId = 0;
}

int32_t FIrMethodRegistry::AllocateMethodId()
{
    return NextMethodId++;
}
