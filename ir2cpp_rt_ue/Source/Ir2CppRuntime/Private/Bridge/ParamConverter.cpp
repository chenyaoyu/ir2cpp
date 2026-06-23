#include "Bridge/ParamConverter.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

FIrParamConverter::FIrParamConverter() = default;

FIrParamConverter::~FIrParamConverter() = default;

bool FIrParamConverter::ConvertIrToFProperty(EIrTypeKind IrType, const void* IrValue, FProperty* Property, void* Buffer)
{
    if (!IrValue || !Property || !Buffer)
    {
        LastError = TEXT("参数不能为空");
        return false;
    }

    uint8* DstPtr = static_cast<uint8*>(Buffer);
    const uint8* SrcPtr = static_cast<const uint8*>(IrValue);

    /* 根据属性类型进行转换 */
    if (Property->IsA<FIntProperty>())
    {
        int32_t IrInt = 0;
        switch (IrType)
        {
        case EIrTypeKind::I4:
            IrInt = *reinterpret_cast<const int32_t*>(SrcPtr);
            break;
        case EIrTypeKind::I8:
            IrInt = static_cast<int32_t>(*reinterpret_cast<const int64_t*>(SrcPtr));
            break;
        default:
            IrInt = static_cast<int32_t>(*reinterpret_cast<const int64_t*>(SrcPtr));
            break;
        }
        *reinterpret_cast<int32_t*>(DstPtr) = IrInt;
    }
    else if (Property->IsA<FInt64Property>())
    {
        int64_t IrInt64 = 0;
        switch (IrType)
        {
        case EIrTypeKind::I4:
            IrInt64 = static_cast<int64_t>(*reinterpret_cast<const int32_t*>(SrcPtr));
            break;
        case EIrTypeKind::I8:
            IrInt64 = *reinterpret_cast<const int64_t*>(SrcPtr);
            break;
        default:
            IrInt64 = *reinterpret_cast<const int64_t*>(SrcPtr);
            break;
        }
        *reinterpret_cast<int64_t*>(DstPtr) = IrInt64;
    }
    else if (Property->IsA<FFloatProperty>())
    {
        float IrFloat = 0.0f;
        switch (IrType)
        {
        case EIrTypeKind::R4:
            IrFloat = *reinterpret_cast<const float*>(SrcPtr);
            break;
        case EIrTypeKind::R8:
            IrFloat = static_cast<float>(*reinterpret_cast<const double*>(SrcPtr));
            break;
        case EIrTypeKind::I4:
            IrFloat = static_cast<float>(*reinterpret_cast<const int32_t*>(SrcPtr));
            break;
        default:
            IrFloat = static_cast<float>(*reinterpret_cast<const double*>(SrcPtr));
            break;
        }
        *reinterpret_cast<float*>(DstPtr) = IrFloat;
    }
    else if (Property->IsA<FDoubleProperty>())
    {
        double IrDouble = 0.0;
        switch (IrType)
        {
        case EIrTypeKind::R4:
            IrDouble = static_cast<double>(*reinterpret_cast<const float*>(SrcPtr));
            break;
        case EIrTypeKind::R8:
            IrDouble = *reinterpret_cast<const double*>(SrcPtr);
            break;
        case EIrTypeKind::I4:
            IrDouble = static_cast<double>(*reinterpret_cast<const int32_t*>(SrcPtr));
            break;
        default:
            IrDouble = *reinterpret_cast<const double*>(SrcPtr);
            break;
        }
        *reinterpret_cast<double*>(DstPtr) = IrDouble;
    }
    else if (Property->IsA<FBoolProperty>())
    {
        /* 布尔值从 int32 转换 */
        bool IrBool = false;
        if (IrType == EIrTypeKind::I4)
        {
            IrBool = (*reinterpret_cast<const int32_t*>(SrcPtr)) != 0;
        }
        else
        {
            IrBool = (*reinterpret_cast<const int64_t*>(SrcPtr)) != 0;
        }
        FBoolProperty* BoolProp = CastField<FBoolProperty>(Property);
        BoolProp->SetPropertyValue(DstPtr, IrBool);
    }
    else if (Property->IsA<FByteProperty>())
    {
        uint8 IrByte = 0;
        if (IrType == EIrTypeKind::I4)
        {
            IrByte = static_cast<uint8>(*reinterpret_cast<const int32_t*>(SrcPtr));
        }
        else
        {
            IrByte = static_cast<uint8>(*reinterpret_cast<const int64_t*>(SrcPtr));
        }
        *reinterpret_cast<uint8*>(DstPtr) = IrByte;
    }
    else if (Property->IsA<FObjectProperty>())
    {
        /* 对象引用：IR 侧存储为指针 */
        UObject* IrObj = *reinterpret_cast<UObject* const*>(SrcPtr);
        FObjectProperty* ObjProp = CastField<FObjectProperty>(Property);
        ObjProp->SetObjectPropertyValue(DstPtr, IrObj);
    }
    else if (Property->IsA<FStructProperty>())
    {
        /* 结构体：直接内存拷贝 */
        FStructProperty* StructProp = CastField<FStructProperty>(Property);
        int32_t CopySize = StructProp->Struct->GetStructureSize();
        FMemory::Memcpy(DstPtr, SrcPtr, CopySize);
    }
    else if (Property->IsA<FStrProperty>())
    {
        /* 字符串：IR 侧为 FString 指针 */
        const FString* IrStr = reinterpret_cast<const FString*>(SrcPtr);
        if (IrStr)
        {
            *reinterpret_cast<FString*>(DstPtr) = *IrStr;
        }
    }
    else if (Property->IsA<FNameProperty>())
    {
        /* 名称：IR 侧为 FName 指针 */
        const FName* IrName = reinterpret_cast<const FName*>(SrcPtr);
        if (IrName)
        {
            *reinterpret_cast<FName*>(DstPtr) = *IrName;
        }
    }
    else if (Property->IsA<FArrayProperty>())
    {
        /* 数组：直接拷贝指针 */
        FMemory::Memcpy(DstPtr, SrcPtr, sizeof(void*));
    }
    else
    {
        /* 其他类型：按属性大小拷贝 */
        int32_t PropSize = Property->GetSize();
        FMemory::Memcpy(DstPtr, SrcPtr, PropSize);
    }

    return true;
}

bool FIrParamConverter::ConvertFPropertyToIr(FProperty* Property, const void* Buffer, EIrTypeKind IrType, void* OutIrValue)
{
    if (!Property || !Buffer || !OutIrValue)
    {
        LastError = TEXT("参数不能为空");
        return false;
    }

    const uint8* SrcPtr = static_cast<const uint8*>(Buffer);
    uint8* DstPtr = static_cast<uint8*>(OutIrValue);

    /* 根据属性类型进行转换 */
    if (Property->IsA<FIntProperty>())
    {
        int32_t PropValue = *reinterpret_cast<const int32_t*>(SrcPtr);
        switch (IrType)
        {
        case EIrTypeKind::I4:
            *reinterpret_cast<int32_t*>(DstPtr) = PropValue;
            break;
        case EIrTypeKind::I8:
            *reinterpret_cast<int64_t*>(DstPtr) = static_cast<int64_t>(PropValue);
            break;
        default:
            *reinterpret_cast<int64_t*>(DstPtr) = static_cast<int64_t>(PropValue);
            break;
        }
    }
    else if (Property->IsA<FInt64Property>())
    {
        int64_t PropValue = *reinterpret_cast<const int64_t*>(SrcPtr);
        switch (IrType)
        {
        case EIrTypeKind::I4:
            *reinterpret_cast<int32_t*>(DstPtr) = static_cast<int32_t>(PropValue);
            break;
        case EIrTypeKind::I8:
            *reinterpret_cast<int64_t*>(DstPtr) = PropValue;
            break;
        default:
            *reinterpret_cast<int64_t*>(DstPtr) = PropValue;
            break;
        }
    }
    else if (Property->IsA<FFloatProperty>())
    {
        float PropValue = *reinterpret_cast<const float*>(SrcPtr);
        switch (IrType)
        {
        case EIrTypeKind::R4:
            *reinterpret_cast<float*>(DstPtr) = PropValue;
            break;
        case EIrTypeKind::R8:
            *reinterpret_cast<double*>(DstPtr) = static_cast<double>(PropValue);
            break;
        default:
            *reinterpret_cast<float*>(DstPtr) = PropValue;
            break;
        }
    }
    else if (Property->IsA<FDoubleProperty>())
    {
        double PropValue = *reinterpret_cast<const double*>(SrcPtr);
        switch (IrType)
        {
        case EIrTypeKind::R4:
            *reinterpret_cast<float*>(DstPtr) = static_cast<float>(PropValue);
            break;
        case EIrTypeKind::R8:
            *reinterpret_cast<double*>(DstPtr) = PropValue;
            break;
        default:
            *reinterpret_cast<double*>(DstPtr) = PropValue;
            break;
        }
    }
    else if (Property->IsA<FBoolProperty>())
    {
        FBoolProperty* BoolProp = CastField<FBoolProperty>(Property);
        bool PropValue = BoolProp->GetPropertyValue(SrcPtr);
        if (IrType == EIrTypeKind::I4)
        {
            *reinterpret_cast<int32_t*>(DstPtr) = PropValue ? 1 : 0;
        }
        else
        {
            *reinterpret_cast<int64_t*>(DstPtr) = PropValue ? 1 : 0;
        }
    }
    else if (Property->IsA<FByteProperty>())
    {
        uint8 PropValue = *reinterpret_cast<const uint8*>(SrcPtr);
        if (IrType == EIrTypeKind::I4)
        {
            *reinterpret_cast<int32_t*>(DstPtr) = static_cast<int32_t>(PropValue);
        }
        else
        {
            *reinterpret_cast<int64_t*>(DstPtr) = static_cast<int64_t>(PropValue);
        }
    }
    else if (Property->IsA<FObjectProperty>())
    {
        FObjectProperty* ObjProp = CastField<FObjectProperty>(Property);
        UObject* PropValue = ObjProp->GetObjectPropertyValue(SrcPtr);
        *reinterpret_cast<UObject**>(DstPtr) = PropValue;
    }
    else if (Property->IsA<FStructProperty>())
    {
        FStructProperty* StructProp = CastField<FStructProperty>(Property);
        int32_t CopySize = StructProp->Struct->GetStructureSize();
        FMemory::Memcpy(DstPtr, SrcPtr, CopySize);
    }
    else if (Property->IsA<FStrProperty>())
    {
        const FString* PropStr = reinterpret_cast<const FString*>(SrcPtr);
        *reinterpret_cast<FString*>(DstPtr) = *PropStr;
    }
    else if (Property->IsA<FNameProperty>())
    {
        const FName* PropName = reinterpret_cast<const FName*>(SrcPtr);
        *reinterpret_cast<FName*>(DstPtr) = *PropName;
    }
    else if (Property->IsA<FArrayProperty>())
    {
        /* 数组：直接拷贝指针 */
        FMemory::Memcpy(DstPtr, SrcPtr, sizeof(void*));
    }
    else
    {
        /* 其他类型：按属性大小拷贝 */
        int32_t PropSize = Property->GetSize();
        FMemory::Memcpy(DstPtr, SrcPtr, PropSize);
    }

    return true;
}

void* FIrParamConverter::AllocateIrValue(EIrTypeKind Type)
{
    int32_t Size = GetIrTypeSize(Type);
    if (Size <= 0)
    {
        return nullptr;
    }
    return FMemory::Malloc(Size);
}

void FIrParamConverter::FreeIrValue(void* Value, EIrTypeKind Type)
{
    if (Value)
    {
        FMemory::Free(Value);
    }
}

int32_t FIrParamConverter::GetIrTypeSize(EIrTypeKind Type) const
{
    switch (Type)
    {
    case EIrTypeKind::Void:
        return 0;
    case EIrTypeKind::I4:
    case EIrTypeKind::R4:
        return 4;
    case EIrTypeKind::I8:
    case EIrTypeKind::R8:
        return 8;
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::ByRef:
    case EIrTypeKind::FnPtr:
        return sizeof(void*);
    case EIrTypeKind::ValueType:
        return sizeof(void*); /* 值类型按引用传递 */
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::GenericInst:
        return sizeof(void*);
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return sizeof(void*);
    default:
        return sizeof(void*);
    }
}

FString FIrParamConverter::GetLastError() const
{
    return LastError;
}
