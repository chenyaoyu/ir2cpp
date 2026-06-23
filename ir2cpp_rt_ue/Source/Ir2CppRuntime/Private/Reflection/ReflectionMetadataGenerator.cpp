#include "Reflection/ReflectionMetadataGenerator.h"
#include "Reflection/ReflectionRegistry.h"
#include "Interpreter/Interpreter.h"
#include "Metadata/MetadataTypes.h"

/** 构造函数 */
FIrReflectionMetadataGenerator::FIrReflectionMetadataGenerator()
    : Registry(nullptr)
    , Interpreter(nullptr)
    , bCached(false)
{
}

/** 析构函数 */
FIrReflectionMetadataGenerator::~FIrReflectionMetadataGenerator()
{
    ClearCache();
}

/** 设置反射注册表 */
void FIrReflectionMetadataGenerator::SetReflectionRegistry(FIrReflectionRegistry* InRegistry)
{
    Registry = InRegistry;
}

/** 设置解释器实例 */
void FIrReflectionMetadataGenerator::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

/** 从类型定义生成反射元数据 */
FIrTypeHandle* FIrReflectionMetadataGenerator::GenerateTypeMetadata(FIrTypeDef* TypeDef)
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrTypeHandlePtr* Cached = TypeDefToHandle.Find(TypeDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建类型句柄 */
    FIrTypeHandle* TypeHandle = new FIrTypeHandle(TypeDef);
    TypeHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrTypeHandlePtr TypePtr = MakeShareable(TypeHandle);
    TypeDefToHandle.Add(TypeDef, TypePtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterType(TypeHandle);
    }

    /* 递归生成字段和方法元数据 */
    for (FIrFieldDef* FieldDef : TypeDef->Fields)
    {
        if (FieldDef)
        {
            GenerateFieldMetadata(FieldDef);
        }
    }

    for (FIrMethodDef* MethodDef : TypeDef->Methods)
    {
        if (MethodDef)
        {
            GenerateMethodMetadata(MethodDef);
        }
    }

    /* 递归生成事件元数据 */
    for (FIrEventDef* EventDef : TypeDef->Events)
    {
        if (EventDef)
        {
            GenerateEventMetadata(EventDef);
        }
    }

    /* 递归生成属性元数据 */
    for (FIrPropertyDef* PropertyDef : TypeDef->Properties)
    {
        if (PropertyDef)
        {
            GeneratePropertyMetadata(PropertyDef);
        }
    }

    /* 递归生成构造函数元数据 */
    for (FIrConstructorDef* CtorDef : TypeDef->Constructors)
    {
        if (CtorDef)
        {
            GenerateConstructorMetadata(CtorDef);
        }
    }

    /* 递归生成类型上的特性元数据 */
    for (FIrAttributeDef* AttrDef : TypeDef->TypeAttributes)
    {
        if (AttrDef)
        {
            GenerateAttributeMetadata(AttrDef);
        }
    }

    return TypeHandle;
}

/** 从方法定义生成反射元数据 */
FIrMethodHandle* FIrReflectionMetadataGenerator::GenerateMethodMetadata(FIrMethodDef* MethodDef)
{
    if (!MethodDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrMethodHandlePtr* Cached = MethodDefToHandle.Find(MethodDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建方法句柄 */
    FIrMethodHandle* MethodHandle = new FIrMethodHandle(MethodDef);
    MethodHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrMethodHandlePtr MethodPtr = MakeShareable(MethodHandle);
    MethodDefToHandle.Add(MethodDef, MethodPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterMethod(MethodHandle);
    }

    /* 递归生成方法上的特性元数据 */
    for (FIrAttributeDef* AttrDef : MethodDef->MethodAttributes)
    {
        if (AttrDef)
        {
            GenerateAttributeMetadata(AttrDef);
        }
    }

    return MethodHandle;
}

/** 从字段定义生成反射元数据 */
FIrFieldHandle* FIrReflectionMetadataGenerator::GenerateFieldMetadata(FIrFieldDef* FieldDef)
{
    if (!FieldDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrFieldHandlePtr* Cached = FieldDefToHandle.Find(FieldDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建字段句柄 */
    FIrFieldHandle* FieldHandle = new FIrFieldHandle(FieldDef);

    /* 缓存（共享指针） */
    FIrFieldHandlePtr FieldPtr = MakeShareable(FieldHandle);
    FieldDefToHandle.Add(FieldDef, FieldPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterField(FieldHandle);
    }

    /* 递归生成字段上的特性元数据 */
    for (FIrAttributeDef* AttrDef : FieldDef->FieldAttributes)
    {
        if (AttrDef)
        {
            GenerateAttributeMetadata(AttrDef);
        }
    }

    return FieldHandle;
}

/** 从特性定义生成反射元数据 */
FIrAttributeHandle* FIrReflectionMetadataGenerator::GenerateAttributeMetadata(FIrAttributeDef* AttributeDef)
{
    if (!AttributeDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrAttributeHandlePtr* Cached = AttributeDefToHandle.Find(AttributeDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建特性句柄 */
    FIrAttributeHandle* AttributeHandle = new FIrAttributeHandle(AttributeDef);
    AttributeHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrAttributeHandlePtr AttributePtr = MakeShareable(AttributeHandle);
    AttributeDefToHandle.Add(AttributeDef, AttributePtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterAttribute(AttributeHandle);
    }

    return AttributeHandle;
}

/** 从事件定义生成反射元数据 */
FIrEventHandle* FIrReflectionMetadataGenerator::GenerateEventMetadata(FIrEventDef* EventDef)
{
    if (!EventDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrEventHandlePtr* Cached = EventDefToHandle.Find(EventDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建事件句柄 */
    FIrEventHandle* EventHandle = new FIrEventHandle(EventDef);
    EventHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrEventHandlePtr EventPtr = MakeShareable(EventHandle);
    EventDefToHandle.Add(EventDef, EventPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterEvent(EventHandle);
    }

    return EventHandle;
}

/** 从属性定义生成反射元数据 */
FIrPropertyHandle* FIrReflectionMetadataGenerator::GeneratePropertyMetadata(FIrPropertyDef* PropertyDef)
{
    if (!PropertyDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrPropertyHandlePtr* Cached = PropertyDefToHandle.Find(PropertyDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建属性句柄 */
    FIrPropertyHandle* PropertyHandle = new FIrPropertyHandle(PropertyDef);
    PropertyHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrPropertyHandlePtr PropertyPtr = MakeShareable(PropertyHandle);
    PropertyDefToHandle.Add(PropertyDef, PropertyPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterProperty(PropertyHandle);
    }

    return PropertyHandle;
}

/** 从构造函数定义生成反射元数据 */
FIrConstructorHandle* FIrReflectionMetadataGenerator::GenerateConstructorMetadata(FIrConstructorDef* ConstructorDef)
{
    if (!ConstructorDef)
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrConstructorHandlePtr* Cached = ConstructorDefToHandle.Find(ConstructorDef);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建构造函数句柄 */
    FIrConstructorHandle* ConstructorHandle = new FIrConstructorHandle(ConstructorDef);
    ConstructorHandle->SetInterpreter(Interpreter);

    /* 缓存（共享指针） */
    FIrConstructorHandlePtr ConstructorPtr = MakeShareable(ConstructorHandle);
    ConstructorDefToHandle.Add(ConstructorDef, ConstructorPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterConstructor(ConstructorHandle);
    }

    return ConstructorHandle;
}

/** 从参数定义生成参数信息 */
FIrParameterInfo FIrReflectionMetadataGenerator::GenerateParameterMetadata(const FIrParameterDef* ParamDef)
{
    if (!ParamDef)
    {
        return FIrParameterInfo();
    }
    return FIrParameterInfo(ParamDef);
}

/** 生成程序集元数据 */
FIrAssemblyHandle* FIrReflectionMetadataGenerator::GenerateAssemblyMetadata(const FString& ModuleName, FIrMetadataContext* Context)
{
    if (ModuleName.IsEmpty())
    {
        return nullptr;
    }

    /* 检查缓存 */
    FIrAssemblyHandlePtr* Cached = ModuleToAssembly.Find(ModuleName);
    if (Cached && Cached->IsValid())
    {
        return Cached->Get();
    }

    /* 创建程序集句柄 */
    FIrAssemblyHandle* AssemblyHandle = new FIrAssemblyHandle(ModuleName);
    AssemblyHandle->SetMetadataContext(Context);
    AssemblyHandle->SetInterpreter(Interpreter);

    /* 从元数据上下文中提取所有类型定义并生成反射元数据 */
    if (Context)
    {
        for (FIrTypeDef* TypeDef : Context->TypeDefs)
        {
            if (TypeDef)
            {
                /* 生成类型元数据 */
                GenerateTypeMetadata(TypeDef);

                /* 将类型添加到程序集 */
                AssemblyHandle->AddTypeDef(TypeDef);
            }
        }
    }

    /* 缓存（共享指针） */
    FIrAssemblyHandlePtr AssemblyPtr = MakeShareable(AssemblyHandle);
    ModuleToAssembly.Add(ModuleName, AssemblyPtr);

    /* 注册到反射注册表 */
    if (Registry)
    {
        Registry->RegisterAssembly(AssemblyHandle);
    }

    return AssemblyHandle;
}

/** 缓存反射数据避免重复生成 */
void FIrReflectionMetadataGenerator::CacheReflectionData()
{
    /* 当前实现已在Generate方法中即时缓存，此方法标记缓存完成状态 */
    bCached = true;
}

/** 清除缓存 */
void FIrReflectionMetadataGenerator::ClearCache()
{
    /* 注意：句柄的内存由TSharedPtr管理，此处清除映射关系即可
     * 当所有TSharedPtr引用释放后，句柄对象自动销毁 */
    TypeDefToHandle.Empty();
    MethodDefToHandle.Empty();
    FieldDefToHandle.Empty();
    AttributeDefToHandle.Empty();
    EventDefToHandle.Empty();
    PropertyDefToHandle.Empty();
    ConstructorDefToHandle.Empty();

    /* 清理程序集句柄缓存 */
    ModuleToAssembly.Empty();

    bCached = false;
}

/** 获取已生成的类型句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedTypeCount() const
{
    return TypeDefToHandle.Num();
}

/** 获取已生成的方法句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedMethodCount() const
{
    return MethodDefToHandle.Num();
}

/** 获取已生成的字段句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedFieldCount() const
{
    return FieldDefToHandle.Num();
}

/** 获取已生成的特性句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedAttributeCount() const
{
    return AttributeDefToHandle.Num();
}

/** 获取已生成的事件句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedEventCount() const
{
    return EventDefToHandle.Num();
}

/** 获取已生成的属性句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedPropertyCount() const
{
    return PropertyDefToHandle.Num();
}

/** 获取已生成的构造函数句柄数量 */
int32_t FIrReflectionMetadataGenerator::GetCachedConstructorCount() const
{
    return ConstructorDefToHandle.Num();
}
