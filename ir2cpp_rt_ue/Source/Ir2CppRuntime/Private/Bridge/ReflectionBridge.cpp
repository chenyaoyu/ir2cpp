#include "Bridge/ReflectionBridge.h"
#include "Bridge/UFunctionStub.h"
#include "Bridge/UClassBuilder.h"
#include "Bridge/ParamConverter.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

FIrReflectionBridge::FIrReflectionBridge() = default;

FIrReflectionBridge::~FIrReflectionBridge()
{
    Shutdown();
}

bool FIrReflectionBridge::Initialize()
{
    /* 初始化时清空映射表 */
    IrTypeToUeClass.Empty();
    UeClassToIrType.Empty();
    return true;
}

void FIrReflectionBridge::Shutdown()
{
    /* 清理所有映射关系，但不销毁 UClass/UFunction（由 GC 管理） */
    IrTypeToUeClass.Empty();
    UeClassToIrType.Empty();
}

UClass* FIrReflectionBridge::RegisterIrType(FIrTypeDef* IrType)
{
    if (!IrType)
    {
        return nullptr;
    }

    /* 检查是否已注册 */
    UClass* ExistingClass = FindUClass(IrType);
    if (ExistingClass)
    {
        return ExistingClass;
    }

    /* 动态构建 UClass */
    UClass* NewClass = BuildUClass(IrType);
    if (!NewClass)
    {
        return nullptr;
    }

    /* 建立双向映射 */
    IrTypeToUeClass.Add(IrType, NewClass);
    UeClassToIrType.Add(NewClass, IrType);

    /* 在 IrTypeDef 上记录关联的 UClass */
    IrType->UeClass = NewClass;

    return NewClass;
}

UClass* FIrReflectionBridge::FindUClass(FIrTypeDef* IrType) const
{
    if (!IrType)
    {
        return nullptr;
    }

    const TWeakObjectPtr<UClass>* Found = IrTypeToUeClass.Find(IrType);
    if (Found && Found->IsValid())
    {
        return Found->Get();
    }

    /* 回退：检查 IrTypeDef 上缓存的 UeClass */
    if (IrType->UeClass)
    {
        return IrType->UeClass;
    }

    return nullptr;
}

FIrTypeDef* FIrReflectionBridge::FindIrType(UClass* Class) const
{
    if (!Class)
    {
        return nullptr;
    }

    /* 遍历映射查找 */
    for (auto& Pair : UeClassToIrType)
    {
        if (Pair.Key.Get() == Class)
        {
            return Pair.Value;
        }
    }

    return nullptr;
}

UFunction* FIrReflectionBridge::CreateUFunctionStub(FIrMethodDef* IrMethod, UClass* OuterClass)
{
    if (!IrMethod || !OuterClass)
    {
        return nullptr;
    }

    /* 使用 UFunctionStub 管理器创建桩 */
    FIrUFunctionStub StubManager;
    return StubManager.CreateStub(IrMethod, OuterClass);
}

UClass* FIrReflectionBridge::BuildUClass(FIrTypeDef* IrType)
{
    if (!IrType)
    {
        return nullptr;
    }

    /* 使用 UClassBuilder 动态构建 */
    FIrUClassBuilder ClassBuilder;
    return ClassBuilder.BuildUClass(IrType);
}

bool FIrReflectionBridge::ConvertIrParamToFProperty(void* IrValue, FProperty* Property, void* OutBuffer)
{
    if (!IrValue || !Property || !OutBuffer)
    {
        return false;
    }

    /* 使用参数转换器进行转换 */
    FIrParamConverter Converter;

    /* 根据属性类型推断 EIrTypeKind */
    EIrTypeKind IrType = EIrTypeKind::Void;

    if (Property->IsA<FIntProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FInt64Property>())
    {
        IrType = EIrTypeKind::I8;
    }
    else if (Property->IsA<FFloatProperty>())
    {
        IrType = EIrTypeKind::R4;
    }
    else if (Property->IsA<FDoubleProperty>())
    {
        IrType = EIrTypeKind::R8;
    }
    else if (Property->IsA<FObjectProperty>() || Property->IsA<FClassProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FStructProperty>())
    {
        IrType = EIrTypeKind::ValueType;
    }
    else if (Property->IsA<FArrayProperty>())
    {
        IrType = EIrTypeKind::SzArray;
    }
    else if (Property->IsA<FBoolProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FByteProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FEnumProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FStrProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FNameProperty>())
    {
        IrType = EIrTypeKind::ValueType;
    }
    else if (Property->IsA<FTextProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FWeakObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FLazyObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FSoftObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FInterfaceProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FDelegateProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FMulticastDelegateProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else
    {
        /* 未知属性类型，按指针处理 */
        IrType = EIrTypeKind::Ptr;
    }

    return Converter.ConvertIrToFProperty(IrType, IrValue, Property, OutBuffer);
}

bool FIrReflectionBridge::ConvertFPropertyToIrParam(FProperty* Property, void* InBuffer, void* OutIrValue)
{
    if (!Property || !InBuffer || !OutIrValue)
    {
        return false;
    }

    /* 使用参数转换器进行转换 */
    FIrParamConverter Converter;

    /* 根据属性类型推断 EIrTypeKind */
    EIrTypeKind IrType = EIrTypeKind::Void;

    if (Property->IsA<FIntProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FInt64Property>())
    {
        IrType = EIrTypeKind::I8;
    }
    else if (Property->IsA<FFloatProperty>())
    {
        IrType = EIrTypeKind::R4;
    }
    else if (Property->IsA<FDoubleProperty>())
    {
        IrType = EIrTypeKind::R8;
    }
    else if (Property->IsA<FObjectProperty>() || Property->IsA<FClassProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FStructProperty>())
    {
        IrType = EIrTypeKind::ValueType;
    }
    else if (Property->IsA<FArrayProperty>())
    {
        IrType = EIrTypeKind::SzArray;
    }
    else if (Property->IsA<FBoolProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FByteProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FEnumProperty>())
    {
        IrType = EIrTypeKind::I4;
    }
    else if (Property->IsA<FStrProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FNameProperty>())
    {
        IrType = EIrTypeKind::ValueType;
    }
    else if (Property->IsA<FTextProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FWeakObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FLazyObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FSoftObjectProperty>())
    {
        IrType = EIrTypeKind::Ref;
    }
    else if (Property->IsA<FInterfaceProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FDelegateProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else if (Property->IsA<FMulticastDelegateProperty>())
    {
        IrType = EIrTypeKind::Class;
    }
    else
    {
        /* 未知属性类型，按指针处理 */
        IrType = EIrTypeKind::Ptr;
    }

    return Converter.ConvertFPropertyToIr(Property, InBuffer, IrType, OutIrValue);
}

bool FIrReflectionBridge::CallUFunction(UFunction* Function, void* Params, void* RetValue)
{
    if (!Function)
    {
        return false;
    }

    /* 调用 UFunction，参考 UObject::ProcessEvent */
    UObject* DefaultObject = Function->GetOuterUClass()->GetDefaultObject();
    if (!DefaultObject)
    {
        return false;
    }

    /* 使用 ProcessEvent 调用 */
    DefaultObject->ProcessEvent(Function, Params);

    /* 提取返回值（如果需要） */
    if (RetValue && Function->ReturnValueOffset != MAX_uint16)
    {
        /* 返回值在 Params 缓冲区中的偏移位置 */
        uint8* RetPtr = static_cast<uint8*>(Params) + Function->ReturnValueOffset;
        FProperty* ReturnProp = Function->GetReturnProperty();
        if (ReturnProp)
        {
            ReturnProp->CopyCompleteValue(RetValue, RetPtr);
        }
    }

    return true;
}
