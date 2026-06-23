#include "Reflection/ReflectionRegistry.h"
#include "Reflection/IrReflection.h"
#include "Reflection/IrReflectionExtended.h"

/** 构造函数 */
FIrReflectionRegistry::FIrReflectionRegistry()
{
}

/** 析构函数 */
FIrReflectionRegistry::~FIrReflectionRegistry()
{
    Clear();
}

/** 注册类型句柄 */
bool FIrReflectionRegistry::RegisterType(FIrTypeHandle* Type)
{
    if (!Type)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrTypeHandlePtr TypePtr = MakeShareable(Type);

    /* 检查是否已注册 */
    FString FullName = Type->GetFullName();
    if (TypeNameToHandle.Contains(FullName))
    {
        /* 已存在同名类型，更新映射 */
        TypeNameToHandle[FullName] = TypePtr;
    }
    else
    {
        TypeNameToHandle.Add(FullName, TypePtr);
        AllTypeHandles.Add(TypePtr);
    }

    /* 更新ID映射 */
    int32_t TypeId = Type->GetTypeId();
    if (TypeId >= 0)
    {
        TypeIdToHandle.Add(TypeId, TypePtr);
    }

    return true;
}

/** 注册方法句柄 */
bool FIrReflectionRegistry::RegisterMethod(FIrMethodHandle* Method)
{
    if (!Method)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrMethodHandlePtr MethodPtr = MakeShareable(Method);

    FString MethodName = Method->GetName();

    /* 添加到方法名映射（支持重载） */
    TArray<FIrMethodHandlePtr>* Handles = MethodNameToHandles.Find(MethodName);
    if (Handles)
    {
        /* 检查是否已存在 */
        bool bFound = false;
        for (const FIrMethodHandlePtr& Existing : *Handles)
        {
            if (Existing.Get() == Method)
            {
                bFound = true;
                break;
            }
        }
        if (!bFound)
        {
            Handles->Add(MethodPtr);
        }
    }
    else
    {
        TArray<FIrMethodHandlePtr> NewHandles;
        NewHandles.Add(MethodPtr);
        MethodNameToHandles.Add(MethodName, NewHandles);
    }

    /* 添加限定名映射（类型名.方法名） */
    FIrTypeHandle* DeclaringType = Method->GetDeclaringType();
    if (DeclaringType)
    {
        FString QualifiedName = DeclaringType->GetFullName() + TEXT(".") + MethodName;
        QualifiedMethodToHandle.Add(QualifiedName, MethodPtr);
    }

    AllMethodHandles.Add(MethodPtr);
    return true;
}

/** 注册字段句柄 */
bool FIrReflectionRegistry::RegisterField(FIrFieldHandle* Field)
{
    if (!Field)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrFieldHandlePtr FieldPtr = MakeShareable(Field);

    FString FieldName = Field->GetName();

    /* 添加到字段名映射 */
    TArray<FIrFieldHandlePtr>* Handles = FieldNameToHandles.Find(FieldName);
    if (Handles)
    {
        bool bFound = false;
        for (const FIrFieldHandlePtr& Existing : *Handles)
        {
            if (Existing.Get() == Field)
            {
                bFound = true;
                break;
            }
        }
        if (!bFound)
        {
            Handles->Add(FieldPtr);
        }
    }
    else
    {
        TArray<FIrFieldHandlePtr> NewHandles;
        NewHandles.Add(FieldPtr);
        FieldNameToHandles.Add(FieldName, NewHandles);
    }

    /* 添加限定名映射（类型名.字段名） */
    FIrTypeHandle* DeclaringType = Field->GetDeclaringType();
    if (DeclaringType)
    {
        FString QualifiedName = DeclaringType->GetFullName() + TEXT(".") + FieldName;
        QualifiedFieldToHandle.Add(QualifiedName, FieldPtr);
    }

    AllFieldHandles.Add(FieldPtr);
    return true;
}

/** 注册程序集句柄 */
bool FIrReflectionRegistry::RegisterAssembly(FIrAssemblyHandle* Assembly)
{
    if (!Assembly)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrAssemblyHandlePtr AssemblyPtr = MakeShareable(Assembly);

    FString ModuleName = Assembly->GetModuleName();
    if (ModuleNameToAssembly.Contains(ModuleName))
    {
        /* 已存在同名程序集，更新映射 */
        ModuleNameToAssembly[ModuleName] = AssemblyPtr;
        /* 更新列表中的引用 */
        for (int32_t i = 0; i < AllAssemblyHandles.Num(); ++i)
        {
            if (AllAssemblyHandles[i]->GetModuleName() == ModuleName)
            {
                AllAssemblyHandles[i] = AssemblyPtr;
                break;
            }
        }
    }
    else
    {
        ModuleNameToAssembly.Add(ModuleName, AssemblyPtr);
        AllAssemblyHandles.Add(AssemblyPtr);
    }

    return true;
}

/** 注册特性句柄 */
bool FIrReflectionRegistry::RegisterAttribute(FIrAttributeHandle* Attribute)
{
    if (!Attribute)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrAttributeHandlePtr AttributePtr = MakeShareable(Attribute);

    int32_t AttributeId = Attribute->GetAttributeId();
    if (AttributeId >= 0)
    {
        AttributeIdToHandle.Add(AttributeId, AttributePtr);
    }

    AllAttributeHandles.Add(AttributePtr);
    return true;
}

/** 注册事件句柄 */
bool FIrReflectionRegistry::RegisterEvent(FIrEventHandle* Event)
{
    if (!Event)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrEventHandlePtr EventPtr = MakeShareable(Event);

    FString EventName = Event->GetName();

    /* 添加到事件名映射 */
    TArray<FIrEventHandlePtr>* Handles = EventNameToHandles.Find(EventName);
    if (Handles)
    {
        bool bFound = false;
        for (const FIrEventHandlePtr& Existing : *Handles)
        {
            if (Existing.Get() == Event)
            {
                bFound = true;
                break;
            }
        }
        if (!bFound)
        {
            Handles->Add(EventPtr);
        }
    }
    else
    {
        TArray<FIrEventHandlePtr> NewHandles;
        NewHandles.Add(EventPtr);
        EventNameToHandles.Add(EventName, NewHandles);
    }

    /* 添加限定名映射（类型名.事件名） */
    FIrTypeHandle* DeclaringType = Event->GetDeclaringType();
    if (DeclaringType)
    {
        FString QualifiedName = DeclaringType->GetFullName() + TEXT(".") + EventName;
        QualifiedEventToHandle.Add(QualifiedName, EventPtr);
    }

    AllEventHandles.Add(EventPtr);
    return true;
}

/** 注册属性句柄 */
bool FIrReflectionRegistry::RegisterProperty(FIrPropertyHandle* Property)
{
    if (!Property)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrPropertyHandlePtr PropertyPtr = MakeShareable(Property);

    FString PropertyName = Property->GetName();

    /* 添加到属性名映射 */
    TArray<FIrPropertyHandlePtr>* Handles = PropertyNameToHandles.Find(PropertyName);
    if (Handles)
    {
        bool bFound = false;
        for (const FIrPropertyHandlePtr& Existing : *Handles)
        {
            if (Existing.Get() == Property)
            {
                bFound = true;
                break;
            }
        }
        if (!bFound)
        {
            Handles->Add(PropertyPtr);
        }
    }
    else
    {
        TArray<FIrPropertyHandlePtr> NewHandles;
        NewHandles.Add(PropertyPtr);
        PropertyNameToHandles.Add(PropertyName, NewHandles);
    }

    /* 添加限定名映射（类型名.属性名） */
    FIrTypeHandle* DeclaringType = Property->GetDeclaringType();
    if (DeclaringType)
    {
        FString QualifiedName = DeclaringType->GetFullName() + TEXT(".") + PropertyName;
        QualifiedPropertyToHandle.Add(QualifiedName, PropertyPtr);
    }

    AllPropertyHandles.Add(PropertyPtr);
    return true;
}

/** 注册构造函数句柄 */
bool FIrReflectionRegistry::RegisterConstructor(FIrConstructorHandle* Constructor)
{
    if (!Constructor)
    {
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 创建共享指针管理句柄生命周期 */
    FIrConstructorHandlePtr ConstructorPtr = MakeShareable(Constructor);

    int32_t ConstructorId = Constructor->GetConstructorId();
    if (ConstructorId >= 0)
    {
        ConstructorIdToHandle.Add(ConstructorId, ConstructorPtr);
    }

    AllConstructorHandles.Add(ConstructorPtr);
    return true;
}

/** 按名查找类型句柄（返回共享指针，安全持有） */
FIrTypeHandlePtr FIrReflectionRegistry::FindTypeByNameShared(const FString& Name) const
{
    FIrScopeLock Lock(RegistryLock);

    const FIrTypeHandlePtr* Found = TypeNameToHandle.Find(Name);
    if (Found)
    {
        return *Found;
    }
    return nullptr;
}

/** 按名查找方法句柄（返回共享指针，安全持有） */
FIrMethodHandlePtr FIrReflectionRegistry::FindMethodByNameShared(const FString& TypeName, const FString& MethodName) const
{
    FIrScopeLock Lock(RegistryLock);

    /* 优先使用限定名查找 */
    FString QualifiedName = TypeName + TEXT(".") + MethodName;
    const FIrMethodHandlePtr* Found = QualifiedMethodToHandle.Find(QualifiedName);
    if (Found)
    {
        return *Found;
    }

    /* 回退：仅按方法名查找，返回第一个匹配 */
    const TArray<FIrMethodHandlePtr>* Handles = MethodNameToHandles.Find(MethodName);
    if (Handles && Handles->Num() > 0)
    {
        /* 尝试匹配声明类型 */
        for (const FIrMethodHandlePtr& Handle : *Handles)
        {
            if (Handle.IsValid())
            {
                FIrTypeHandle* DeclType = Handle->GetDeclaringType();
                if (DeclType && DeclType->GetFullName() == TypeName)
                {
                    return Handle;
                }
            }
        }
        /* 未找到精确匹配，返回第一个 */
        return (*Handles)[0];
    }

    return nullptr;
}

/** 按名查找字段句柄（返回共享指针，安全持有） */
FIrFieldHandlePtr FIrReflectionRegistry::FindFieldByNameShared(const FString& TypeName, const FString& FieldName) const
{
    FIrScopeLock Lock(RegistryLock);

    /* 优先使用限定名查找 */
    FString QualifiedName = TypeName + TEXT(".") + FieldName;
    const FIrFieldHandlePtr* Found = QualifiedFieldToHandle.Find(QualifiedName);
    if (Found)
    {
        return *Found;
    }

    /* 回退：仅按字段名查找 */
    const TArray<FIrFieldHandlePtr>* Handles = FieldNameToHandles.Find(FieldName);
    if (Handles && Handles->Num() > 0)
    {
        for (const FIrFieldHandlePtr& Handle : *Handles)
        {
            if (Handle.IsValid())
            {
                FIrTypeHandle* DeclType = Handle->GetDeclaringType();
                if (DeclType && DeclType->GetFullName() == TypeName)
                {
                    return Handle;
                }
            }
        }
        return (*Handles)[0];
    }

    return nullptr;
}

/** 按特性ID查找特性句柄（返回共享指针，安全持有） */
FIrAttributeHandlePtr FIrReflectionRegistry::FindAttributeShared(int32_t AttributeId) const
{
    FIrScopeLock Lock(RegistryLock);

    const FIrAttributeHandlePtr* Found = AttributeIdToHandle.Find(AttributeId);
    if (Found)
    {
        return *Found;
    }
    return nullptr;
}

/** 按名查找事件句柄（返回共享指针，安全持有） */
FIrEventHandlePtr FIrReflectionRegistry::FindEventByNameShared(const FString& TypeName, const FString& EventName) const
{
    FIrScopeLock Lock(RegistryLock);

    /* 优先使用限定名查找 */
    FString QualifiedName = TypeName + TEXT(".") + EventName;
    const FIrEventHandlePtr* Found = QualifiedEventToHandle.Find(QualifiedName);
    if (Found)
    {
        return *Found;
    }

    /* 回退：仅按事件名查找 */
    const TArray<FIrEventHandlePtr>* Handles = EventNameToHandles.Find(EventName);
    if (Handles && Handles->Num() > 0)
    {
        for (const FIrEventHandlePtr& Handle : *Handles)
        {
            if (Handle.IsValid())
            {
                FIrTypeHandle* DeclType = Handle->GetDeclaringType();
                if (DeclType && DeclType->GetFullName() == TypeName)
                {
                    return Handle;
                }
            }
        }
        return (*Handles)[0];
    }

    return nullptr;
}

/** 按名查找属性句柄（返回共享指针，安全持有） */
FIrPropertyHandlePtr FIrReflectionRegistry::FindPropertyByNameShared(const FString& TypeName, const FString& PropertyName) const
{
    FIrScopeLock Lock(RegistryLock);

    /* 优先使用限定名查找 */
    FString QualifiedName = TypeName + TEXT(".") + PropertyName;
    const FIrPropertyHandlePtr* Found = QualifiedPropertyToHandle.Find(QualifiedName);
    if (Found)
    {
        return *Found;
    }

    /* 回退：仅按属性名查找 */
    const TArray<FIrPropertyHandlePtr>* Handles = PropertyNameToHandles.Find(PropertyName);
    if (Handles && Handles->Num() > 0)
    {
        for (const FIrPropertyHandlePtr& Handle : *Handles)
        {
            if (Handle.IsValid())
            {
                FIrTypeHandle* DeclType = Handle->GetDeclaringType();
                if (DeclType && DeclType->GetFullName() == TypeName)
                {
                    return Handle;
                }
            }
        }
        return (*Handles)[0];
    }

    return nullptr;
}

/** 按构造函数ID查找构造函数句柄（返回共享指针，安全持有） */
FIrConstructorHandlePtr FIrReflectionRegistry::FindConstructorShared(int32_t ConstructorId) const
{
    FIrScopeLock Lock(RegistryLock);

    const FIrConstructorHandlePtr* Found = ConstructorIdToHandle.Find(ConstructorId);
    if (Found)
    {
        return *Found;
    }
    return nullptr;
}

/** 按名查找类型句柄 */
FIrTypeHandle* FIrReflectionRegistry::FindTypeByName(const FString& Name) const
{
    FIrTypeHandlePtr SharedPtr = FindTypeByNameShared(Name);
    return SharedPtr.Get();
}

/** 按名查找方法句柄 */
FIrMethodHandle* FIrReflectionRegistry::FindMethodByName(const FString& TypeName, const FString& MethodName) const
{
    FIrMethodHandlePtr SharedPtr = FindMethodByNameShared(TypeName, MethodName);
    return SharedPtr.Get();
}

/** 按名查找字段句柄 */
FIrFieldHandle* FIrReflectionRegistry::FindFieldByName(const FString& TypeName, const FString& FieldName) const
{
    FIrFieldHandlePtr SharedPtr = FindFieldByNameShared(TypeName, FieldName);
    return SharedPtr.Get();
}

/** 按特性ID查找特性句柄 */
FIrAttributeHandle* FIrReflectionRegistry::FindAttribute(int32_t AttributeId) const
{
    FIrAttributeHandlePtr SharedPtr = FindAttributeShared(AttributeId);
    return SharedPtr.Get();
}

/** 按名查找事件句柄 */
FIrEventHandle* FIrReflectionRegistry::FindEventByName(const FString& TypeName, const FString& EventName) const
{
    FIrEventHandlePtr SharedPtr = FindEventByNameShared(TypeName, EventName);
    return SharedPtr.Get();
}

/** 按名查找属性句柄 */
FIrPropertyHandle* FIrReflectionRegistry::FindPropertyByName(const FString& TypeName, const FString& PropertyName) const
{
    FIrPropertyHandlePtr SharedPtr = FindPropertyByNameShared(TypeName, PropertyName);
    return SharedPtr.Get();
}

/** 按构造函数ID查找构造函数句柄 */
FIrConstructorHandle* FIrReflectionRegistry::FindConstructor(int32_t ConstructorId) const
{
    FIrConstructorHandlePtr SharedPtr = FindConstructorShared(ConstructorId);
    return SharedPtr.Get();
}

/** 获取所有已注册类型句柄 */
TArray<FIrTypeHandle*> FIrReflectionRegistry::GetAllTypes() const
{
    FIrScopeLock Lock(RegistryLock);

    TArray<FIrTypeHandle*> Result;
    Result.Reserve(AllTypeHandles.Num());
    for (const FIrTypeHandlePtr& Ptr : AllTypeHandles)
    {
        if (Ptr.IsValid())
        {
            Result.Add(Ptr.Get());
        }
    }
    return Result;
}

/** 获取所有已注册程序集句柄 */
TArray<FIrAssemblyHandle*> FIrReflectionRegistry::GetAllAssemblies() const
{
    FIrScopeLock Lock(RegistryLock);

    TArray<FIrAssemblyHandle*> Result;
    Result.Reserve(AllAssemblyHandles.Num());
    for (const FIrAssemblyHandlePtr& Ptr : AllAssemblyHandles)
    {
        if (Ptr.IsValid())
        {
            Result.Add(Ptr.Get());
        }
    }
    return Result;
}

/** 注销程序集（卸载时调用，从注册表移除但不立即释放句柄） */
bool FIrReflectionRegistry::UnregisterAssembly(const FString& ModuleName)
{
    FIrScopeLock Lock(RegistryLock);

    /* 查找程序集句柄 */
    FIrAssemblyHandlePtr* AssemblyPtr = ModuleNameToAssembly.Find(ModuleName);
    if (!AssemblyPtr || !AssemblyPtr->IsValid())
    {
        return false;
    }

    FIrAssemblyHandlePtr Assembly = *AssemblyPtr;

    /* 移除程序集中的类型相关句柄（从注册表映射中移除，但不delete，由TSharedPtr管理生命周期） */
    if (Assembly.IsValid())
    {
        TArray<FIrTypeHandle*> Types = Assembly->GetTypes();
        for (FIrTypeHandle* TypeHandle : Types)
        {
            if (!TypeHandle)
            {
                continue;
            }

            FString TypeName = TypeHandle->GetFullName();

            /* 移除类型名映射 */
            TypeNameToHandle.Remove(TypeName);

            /* 移除类型ID映射 */
            int32_t TypeId = TypeHandle->GetTypeId();
            if (TypeId >= 0)
            {
                TypeIdToHandle.Remove(TypeId);
            }

            /* 移除该类型的方法映射 */
            TArray<FIrMethodHandle*> Methods = TypeHandle->GetMethods();
            for (FIrMethodHandle* MethodHandle : Methods)
            {
                if (!MethodHandle)
                {
                    continue;
                }

                FString MethodName = MethodHandle->GetName();
                FString QualifiedMethodName = TypeName + TEXT(".") + MethodName;
                QualifiedMethodToHandle.Remove(QualifiedMethodName);

                TArray<FIrMethodHandlePtr>* MethodHandles = MethodNameToHandles.Find(MethodName);
                if (MethodHandles)
                {
                    /* 按裸指针查找并移除对应的共享指针 */
                    for (int32_t i = MethodHandles->Num() - 1; i >= 0; --i)
                    {
                        if ((*MethodHandles)[i].Get() == MethodHandle)
                        {
                            MethodHandles->RemoveAt(i);
                            break;
                        }
                    }
                    if (MethodHandles->Num() == 0)
                    {
                        MethodNameToHandles.Remove(MethodName);
                    }
                }

                /* 从列表中移除对应的共享指针 */
                for (int32_t i = AllMethodHandles.Num() - 1; i >= 0; --i)
                {
                    if (AllMethodHandles[i].Get() == MethodHandle)
                    {
                        AllMethodHandles.RemoveAt(i);
                        break;
                    }
                }
            }

            /* 移除该类型的字段映射 */
            TArray<FIrFieldHandle*> Fields = TypeHandle->GetFields();
            for (FIrFieldHandle* FieldHandle : Fields)
            {
                if (!FieldHandle)
                {
                    continue;
                }

                FString FieldName = FieldHandle->GetName();
                FString QualifiedFieldName = TypeName + TEXT(".") + FieldName;
                QualifiedFieldToHandle.Remove(QualifiedFieldName);

                TArray<FIrFieldHandlePtr>* FieldHandles = FieldNameToHandles.Find(FieldName);
                if (FieldHandles)
                {
                    for (int32_t i = FieldHandles->Num() - 1; i >= 0; --i)
                    {
                        if ((*FieldHandles)[i].Get() == FieldHandle)
                        {
                            FieldHandles->RemoveAt(i);
                            break;
                        }
                    }
                    if (FieldHandles->Num() == 0)
                    {
                        FieldNameToHandles.Remove(FieldName);
                    }
                }

                /* 从列表中移除对应的共享指针 */
                for (int32_t i = AllFieldHandles.Num() - 1; i >= 0; --i)
                {
                    if (AllFieldHandles[i].Get() == FieldHandle)
                    {
                        AllFieldHandles.RemoveAt(i);
                        break;
                    }
                }
            }

            /* 从列表中移除类型句柄的共享指针 */
            for (int32_t i = AllTypeHandles.Num() - 1; i >= 0; --i)
            {
                if (AllTypeHandles[i].Get() == TypeHandle)
                {
                    AllTypeHandles.RemoveAt(i);
                    break;
                }
            }
        }
    }

    /* 移除程序集映射 */
    ModuleNameToAssembly.Remove(ModuleName);

    /* 从列表中移除程序集句柄的共享指针 */
    for (int32_t i = AllAssemblyHandles.Num() - 1; i >= 0; --i)
    {
        if (AllAssemblyHandles[i].Get() == Assembly.Get())
        {
            AllAssemblyHandles.RemoveAt(i);
            break;
        }
    }

    /* 不再直接delete，由TSharedPtr管理生命周期
     * 外部持有的TSharedPtr仍然有效，直到所有引用释放 */

    return true;
}

/** 获取已注册类型数量 */
int32_t FIrReflectionRegistry::GetTypeCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllTypeHandles.Num();
}

/** 获取已注册方法数量 */
int32_t FIrReflectionRegistry::GetMethodCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllMethodHandles.Num();
}

/** 获取已注册字段数量 */
int32_t FIrReflectionRegistry::GetFieldCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllFieldHandles.Num();
}

/** 获取已注册程序集数量 */
int32_t FIrReflectionRegistry::GetAssemblyCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllAssemblyHandles.Num();
}

/** 获取已注册特性数量 */
int32_t FIrReflectionRegistry::GetAttributeCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllAttributeHandles.Num();
}

/** 获取已注册事件数量 */
int32_t FIrReflectionRegistry::GetEventCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllEventHandles.Num();
}

/** 获取已注册属性数量 */
int32_t FIrReflectionRegistry::GetPropertyCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllPropertyHandles.Num();
}

/** 获取已注册构造函数数量 */
int32_t FIrReflectionRegistry::GetConstructorCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return AllConstructorHandles.Num();
}

/** 清空所有注册数据 */
void FIrReflectionRegistry::Clear()
{
    FIrScopeLock Lock(RegistryLock);

    /* TSharedPtr自动管理内存，无需手动delete
     * 当所有TSharedPtr引用释放后，句柄对象自动销毁 */

    TypeNameToHandle.Empty();
    TypeIdToHandle.Empty();
    MethodNameToHandles.Empty();
    QualifiedMethodToHandle.Empty();
    QualifiedFieldToHandle.Empty();
    FieldNameToHandles.Empty();
    ModuleNameToAssembly.Empty();
    AttributeIdToHandle.Empty();
    QualifiedEventToHandle.Empty();
    EventNameToHandles.Empty();
    QualifiedPropertyToHandle.Empty();
    PropertyNameToHandles.Empty();
    ConstructorIdToHandle.Empty();
    AllTypeHandles.Empty();
    AllMethodHandles.Empty();
    AllFieldHandles.Empty();
    AllAssemblyHandles.Empty();
    AllAttributeHandles.Empty();
    AllEventHandles.Empty();
    AllPropertyHandles.Empty();
    AllConstructorHandles.Empty();
}
