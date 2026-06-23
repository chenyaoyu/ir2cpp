#include "Bridge/UFunctionStub.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

FIrUFunctionStub::FIrUFunctionStub() = default;

FIrUFunctionStub::~FIrUFunctionStub()
{
    DestroyAllStubs();
}

UFunction* FIrUFunctionStub::CreateStub(FIrMethodDef* IrMethod, UClass* OuterClass)
{
    if (!IrMethod || !OuterClass)
    {
        return nullptr;
    }

    /* 检查是否已存在同名桩 */
    UFunction* ExistingStub = FindStub(IrMethod->Name);
    if (ExistingStub)
    {
        return ExistingStub;
    }

    /* 计算 UFunction 参数结构体大小 */
    int32_t ParamsSize = 0;

    /* 为每个参数预留空间 */
    for (int32_t i = 0; i < IrMethod->ParamTypes.Num(); ++i)
    {
        int32_t ParamSize = 0;
        switch (IrMethod->ParamTypes[i])
        {
        case EIrTypeKind::I4:
        case EIrTypeKind::R4:
            ParamSize = 4;
            break;
        case EIrTypeKind::I8:
        case EIrTypeKind::R8:
            ParamSize = 8;
            break;
        case EIrTypeKind::Ptr:
        case EIrTypeKind::Ref:
        case EIrTypeKind::FnPtr:
        case EIrTypeKind::ByRef:
            ParamSize = sizeof(void*);
            break;
        case EIrTypeKind::Class:
        case EIrTypeKind::Array:
        case EIrTypeKind::SzArray:
        case EIrTypeKind::GenericInst:
            ParamSize = sizeof(void*);
            break;
        case EIrTypeKind::ValueType:
            ParamSize = sizeof(void*); /* 值类型按引用传递 */
            break;
        default:
            ParamSize = sizeof(void*);
            break;
        }
        /* 对齐到指针大小 */
        ParamsSize = Align(ParamsSize + ParamSize, sizeof(void*));
    }

    /* 返回值空间 */
    if (IrMethod->ReturnType != EIrTypeKind::Void)
    {
        int32_t RetSize = 0;
        switch (IrMethod->ReturnType)
        {
        case EIrTypeKind::I4:
        case EIrTypeKind::R4:
            RetSize = 4;
            break;
        case EIrTypeKind::I8:
        case EIrTypeKind::R8:
            RetSize = 8;
            break;
        default:
            RetSize = sizeof(void*);
            break;
        }
        ParamsSize = Align(ParamsSize + RetSize, sizeof(void*));
    }

    /* 创建 UFunction 对象 */
    FName FuncName(*IrMethod->Name);
    UFunction* Function = NewObject<UFunction>(OuterClass, FuncName, RF_Public | RF_Transient | RF_MarkAsRootSet);

    if (!Function)
    {
        return nullptr;
    }

    /* 设置函数标志 */
    EFunctionFlags FuncFlags = FUNC_Public;
    if (IrMethod->bIsStatic)
    {
        FuncFlags |= FUNC_Static;
    }
    if (IrMethod->bIsVirtual)
    {
        FuncFlags |= FUNC_Native;
    }
    Function->FunctionFlags = FuncFlags;
    Function->ParmsSize = ParamsSize;

    /* 创建参数 FProperty */
    CreateParameterProperties(IrMethod, Function);

    /* 创建返回值 FProperty */
    CreateReturnProperty(IrMethod, Function);

    /* 绑定函数指针为热更新分发入口（后续由解释器执行） */
    Function->FunctionFlags |= FUNC_Native;
    Function->SetNativeFunc(&UObject::ProcessEvent);

    /* 标记为已构造完成 */
    Function->StaticLink(true);

    /* 注册到映射表 */
    Stubs.Add(IrMethod->Name, Function);

    return Function;
}

void FIrUFunctionStub::DestroyStub(const FString& MethodName)
{
    TWeakObjectPtr<UFunction>* Found = Stubs.Find(MethodName);
    if (Found && Found->IsValid())
    {
        UFunction* Func = Found->Get();
        /* 标记为待销毁，由 GC 回收 */
        Func->ClearFlags(RF_Public);
        Func->MarkAsGarbage();
    }
    Stubs.Remove(MethodName);
}

void FIrUFunctionStub::DestroyAllStubs()
{
    for (auto& Pair : Stubs)
    {
        if (Pair.Value.IsValid())
        {
            UFunction* Func = Pair.Value.Get();
            Func->ClearFlags(RF_Public);
            Func->MarkAsGarbage();
        }
    }
    Stubs.Empty();
}

UFunction* FIrUFunctionStub::FindStub(const FString& MethodName) const
{
    const TWeakObjectPtr<UFunction>* Found = Stubs.Find(MethodName);
    if (Found && Found->IsValid())
    {
        return Found->Get();
    }
    return nullptr;
}

int32_t FIrUFunctionStub::GetStubCount() const
{
    return Stubs.Num();
}

void FIrUFunctionStub::CreateParameterProperties(FIrMethodDef* IrMethod, UFunction* Function)
{
    if (!IrMethod || !Function)
    {
        return;
    }

    int32_t CurrentOffset = 0;

    for (int32_t i = 0; i < IrMethod->ParamTypes.Num(); ++i)
    {
        EIrTypeKind ParamType = IrMethod->ParamTypes[i];
        FString ParamName = FString::Printf(TEXT("Param_%d"), i);

        FProperty* Prop = CreatePropertyForType(ParamType, ParamName, Function);
        if (Prop)
        {
            /* 设置参数偏移 */
            Prop->SetOffset_Internal(CurrentOffset);
            Prop->SetPropertyFlags(CPF_Parm);

            /* 按引用传递的参数标记为引用 */
            if (ParamType == EIrTypeKind::ByRef || ParamType == EIrTypeKind::Ref)
            {
                Prop->SetPropertyFlags(CPF_ReferenceParm);
            }

            /* 计算下一个参数的偏移 */
            int32_t PropSize = Prop->GetSize();
            CurrentOffset = Align(CurrentOffset + PropSize, sizeof(void*));
        }
    }
}

void FIrUFunctionStub::CreateReturnProperty(FIrMethodDef* IrMethod, UFunction* Function)
{
    if (!IrMethod || !Function)
    {
        return;
    }

    if (IrMethod->ReturnType == EIrTypeKind::Void)
    {
        return;
    }

    FString RetName(TEXT("ReturnValue"));
    FProperty* RetProp = CreatePropertyForType(IrMethod->ReturnType, RetName, Function);
    if (RetProp)
    {
        /* 返回值偏移在所有参数之后 */
        int32_t RetOffset = Function->ParmsSize;
        RetProp->SetOffset_Internal(RetOffset);
        RetProp->SetPropertyFlags(CPF_Parm | CPF_OutParm | CPF_ReturnParm);
    }
}

FProperty* FIrUFunctionStub::CreatePropertyForType(EIrTypeKind TypeKind, const FString& Name, UFunction* Outer)
{
    if (!Outer)
    {
        return nullptr;
    }

    FName PropName(*Name);
    EObjectFlags ObjFlags = RF_Public | RF_Transient;

    switch (TypeKind)
    {
    case EIrTypeKind::I4:
    {
        FIntProperty* Prop = NewObject<FIntProperty>(Outer, PropName, ObjFlags);
        return Prop;
    }
    case EIrTypeKind::I8:
    {
        FInt64Property* Prop = NewObject<FInt64Property>(Outer, PropName, ObjFlags);
        return Prop;
    }
    case EIrTypeKind::R4:
    {
        FFloatProperty* Prop = NewObject<FFloatProperty>(Outer, PropName, ObjFlags);
        return Prop;
    }
    case EIrTypeKind::R8:
    {
        FDoubleProperty* Prop = NewObject<FDoubleProperty>(Outer, PropName, ObjFlags);
        return Prop;
    }
    case EIrTypeKind::Ptr:
    {
        /* 指针类型使用 FInt64Property 存储 */
        FInt64Property* Prop = NewObject<FInt64Property>(Outer, PropName, ObjFlags);
        return Prop;
    }
    case EIrTypeKind::Ref:
    case EIrTypeKind::ByRef:
    {
        /* 引用类型使用 UObject 指针属性 */
        FObjectProperty* Prop = NewObject<FObjectProperty>(Outer, PropName, ObjFlags);
        Prop->SetPropertyClass(UObject::StaticClass());
        return Prop;
    }
    case EIrTypeKind::Class:
    case EIrTypeKind::GenericInst:
    {
        /* 类类型使用 UObject 指针属性 */
        FObjectProperty* Prop = NewObject<FObjectProperty>(Outer, PropName, ObjFlags);
        Prop->SetPropertyClass(UObject::StaticClass());
        return Prop;
    }
    case EIrTypeKind::ValueType:
    {
        /* 值类型按引用传递 */
        FObjectProperty* Prop = NewObject<FObjectProperty>(Outer, PropName, ObjFlags);
        Prop->SetPropertyClass(UObject::StaticClass());
        return Prop;
    }
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    {
        /* 数组类型使用 TArray 属性 */
        FObjectProperty* Prop = NewObject<FObjectProperty>(Outer, PropName, ObjFlags);
        Prop->SetPropertyClass(UObject::StaticClass());
        return Prop;
    }
    case EIrTypeKind::FnPtr:
    {
        /* 函数指针使用 FInt64Property 存储 */
        FInt64Property* Prop = NewObject<FInt64Property>(Outer, PropName, ObjFlags);
        return Prop;
    }
    default:
    {
        /* 未知类型默认使用指针大小 */
        FInt64Property* Prop = NewObject<FInt64Property>(Outer, PropName, ObjFlags);
        return Prop;
    }
    }
}
