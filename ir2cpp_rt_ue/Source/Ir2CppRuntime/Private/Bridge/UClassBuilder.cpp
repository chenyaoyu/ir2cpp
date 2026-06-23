#include "Bridge/UClassBuilder.h"
#include "Bridge/UFunctionStub.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"
#include "UObject/Package.h"

FIrUClassBuilder::FIrUClassBuilder() = default;

FIrUClassBuilder::~FIrUClassBuilder()
{
    DestroyAllUClasses();
}

UClass* FIrUClassBuilder::BuildUClass(FIrTypeDef* IrType)
{
    if (!IrType)
    {
        return nullptr;
    }

    /* 检查是否已构建 */
    UClass* ExistingClass = FindUClass(IrType->Name);
    if (ExistingClass)
    {
        return ExistingClass;
    }

    /* 第一步：创建 UClass 骨架 */
    UClass* NewClass = CreateUClassSkeleton(IrType);
    if (!NewClass)
    {
        return nullptr;
    }

    /* 第二步：设置继承关系 */
    SetSuperClass(NewClass, IrType);

    /* 第三步：添加属性 */
    AddProperties(NewClass, IrType);

    /* 第四步：添加函数 */
    AddFunctions(NewClass, IrType);

    /* 第五步：完成类构建 */
    NewClass->Bind();
    NewClass->StaticLink(true);

    /* 注册到映射表 */
    BuiltClasses.Add(IrType->Name, NewClass);

    return NewClass;
}

void FIrUClassBuilder::DestroyUClass(const FString& TypeName)
{
    TWeakObjectPtr<UClass>* Found = BuiltClasses.Find(TypeName);
    if (Found && Found->IsValid())
    {
        UClass* Class = Found->Get();
        Class->ClearFlags(RF_Public);
        Class->MarkAsGarbage();
    }
    BuiltClasses.Remove(TypeName);
}

void FIrUClassBuilder::DestroyAllUClasses()
{
    for (auto& Pair : BuiltClasses)
    {
        if (Pair.Value.IsValid())
        {
            UClass* Class = Pair.Value.Get();
            Class->ClearFlags(RF_Public);
            Class->MarkAsGarbage();
        }
    }
    BuiltClasses.Empty();
}

UClass* FIrUClassBuilder::FindUClass(const FString& TypeName) const
{
    const TWeakObjectPtr<UClass>* Found = BuiltClasses.Find(TypeName);
    if (Found && Found->IsValid())
    {
        return Found->Get();
    }
    return nullptr;
}

int32_t FIrUClassBuilder::GetUClassCount() const
{
    return BuiltClasses.Num();
}

UClass* FIrUClassBuilder::CreateUClassSkeleton(FIrTypeDef* IrType)
{
    if (!IrType)
    {
        return nullptr;
    }

    /* 使用 transient 包作为 Outer */
    UPackage* TransientPackage = GetTransientPackage();
    if (!TransientPackage)
    {
        return nullptr;
    }

    /* 创建 UClass 对象 */
    FName ClassName(*IrType->Name);
    UClass* NewClass = NewObject<UClass>(TransientPackage, ClassName, RF_Public | RF_Transient | RF_MarkAsRootSet);

    if (!NewClass)
    {
        return nullptr;
    }

    /* 设置类属性标志 */
    NewClass->ClassFlags |= CLASS_Transient;

    /* 设置实例大小（UIrObject 头部 + 字段数据） */
    int32_t InstanceSize = sizeof(UIrObject) + IrType->Size;
    NewClass->PropertiesSize = InstanceSize;

    /* 设置类构造函数标记 */
    NewClass->ClassConstructor = nullptr;
    NewClass->ClassAddReferencedObjects = nullptr;

    return NewClass;
}

void FIrUClassBuilder::AddProperties(UClass* Class, FIrTypeDef* IrType)
{
    if (!Class || !IrType)
    {
        return;
    }

    /* UIrObject 头部之后的偏移作为起始 */
    int32_t CurrentOffset = sizeof(UIrObject);

    for (FIrFieldDef* Field : IrType->Fields)
    {
        if (!Field || Field->bIsStatic)
        {
            continue;
        }

        FName PropName(*Field->Name);
        EObjectFlags ObjFlags = RF_Public | RF_Transient;

        /* 根据字段类型创建 FProperty */
        FProperty* Prop = nullptr;

        /* 简化实现：根据字段标志判断类型 */
        if (Field->bIsReference)
        {
            /* 引用类型字段 */
            FObjectProperty* ObjProp = NewObject<FObjectProperty>(Class, PropName, ObjFlags);
            ObjProp->SetPropertyClass(UObject::StaticClass());
            Prop = ObjProp;
        }
        else
        {
            /* 值类型字段，按 int64 存储 */
            FInt64Property* IntProp = NewObject<FInt64Property>(Class, PropName, ObjFlags);
            Prop = IntProp;
        }

        if (Prop)
        {
            /* 使用 IrFieldDef 中计算的偏移，或自动递增 */
            if (Field->Offset >= 0)
            {
                Prop->SetOffset_Internal(sizeof(UIrObject) + Field->Offset);
            }
            else
            {
                Prop->SetOffset_Internal(CurrentOffset);
                CurrentOffset = Align(CurrentOffset + Prop->GetSize(), sizeof(void*));
            }
        }
    }
}

void FIrUClassBuilder::AddFunctions(UClass* Class, FIrTypeDef* IrType)
{
    if (!Class || !IrType)
    {
        return;
    }

    FIrUFunctionStub StubManager;

    for (FIrMethodDef* Method : IrType->Methods)
    {
        if (!Method)
        {
            continue;
        }

        /* 为每个方法创建 UFunction 桩 */
        UFunction* Stub = StubManager.CreateStub(Method, Class);
        if (Stub)
        {
            /* 将函数添加到类的函数列表中 */
            Class->AddFunctionToFunctionMap(Stub, *Method->Name);
        }
    }
}

void FIrUClassBuilder::SetSuperClass(UClass* Class, FIrTypeDef* IrType)
{
    if (!Class || !IrType)
    {
        return;
    }

    /* 检查是否有父类型 */
    if (IrType->Parent)
    {
        /* 如果父类型有对应的 UClass，设置继承关系 */
        if (IrType->Parent->UeClass)
        {
            Class->SetSuperStruct(IrType->Parent->UeClass);
        }
        else
        {
            /* 默认继承 UIrObject 的 UObject 基类 */
            Class->SetSuperStruct(UIrObject::StaticClass());
        }
    }
    else
    {
        /* 没有父类型，继承 UIrObject */
        Class->SetSuperStruct(UIrObject::StaticClass());
    }
}
