#include "Metadata/AotTypeRegistrar.h"
#include "Metadata/TypeRegistry.h"
#include "Metadata/MethodRegistry.h"
#include "Metadata/MetadataTypes.h"
#include "UObject/GCGlobals.h"

FIrAotTypeRegistrar::FIrAotTypeRegistrar()
{
}

FIrAotTypeRegistrar::~FIrAotTypeRegistrar()
{
}

void FIrAotTypeRegistrar::SetTypeRegistry(FIrTypeRegistry* InTypeRegistry)
{
    TypeRegistry = InTypeRegistry;
}

void FIrAotTypeRegistrar::SetMethodRegistry(FIrMethodRegistry* InMethodRegistry)
{
    MethodRegistry = InMethodRegistry;
}

bool FIrAotTypeRegistrar::RegisterAllAotTypes()
{
    if (!TypeRegistry)
    {
        Errors.Add(TEXT("RegisterAllAotTypes: 类型注册表未设置 "));
        return false;
    }

    int32_t RegisteredCount = 0;

    /* Phase 7 架构师审查 P1 修复：使用 FGCScopeGuard 保护 TObjectIterator 迭代
     *  TObjectIterator<UClass> 遍历所有 UClass，如果其他线程同时进行 GC
     *  可能创建或销毁 UObject，导致迭代器失效
     *  FGCScopeGuard 在作用域内禁止 GC，确保迭代安全
     *  注意：FGCScopeGuard 会使当前线程阻塞等待 GC 完成，应在游戏线程调用 */
    FGCScopeGuard GCGuard;

    /* 遍历所有 UObject 派生类 */
    for (TObjectIterator<UClass> It; It; ++It)
    {
        UClass* Class = *It;

        /* 跳过无效类 */
        if (!Class || Class->HasAnyClassFlags(CLASS_NewerVersionCreated))
        {
            continue;
        }

        /* 跳过已注册的类型 */
        if (RegisteredAotTypes.Contains(TWeakObjectPtr<UClass>(Class)))
        {
            continue;
        }

        /* 跳过热更新类型（已在类型注册表中的类型） */
        if (TypeRegistry->FindByUClass(Class) != nullptr)
        {
            continue;
        }

        /* 注册 AOT 类型 */
        if (RegisterAotType(Class))
        {
            ++RegisteredCount;
        }
    }

    return RegisteredCount > 0 || Errors.Num() == 0;
}

bool FIrAotTypeRegistrar::RegisterAotType(UClass* Class)
{
    if (!Class)
    {
        Errors.Add(TEXT("RegisterAotType: UClass 为空 "));
        return false;
    }

    if (!TypeRegistry)
    {
        Errors.Add(TEXT("RegisterAotType: 类型注册表未设置 "));
        return false;
    }

    /* 检查是否已注册 */
    TWeakObjectPtr<UClass> WeakClass(Class);
    if (RegisteredAotTypes.Contains(WeakClass))
    {
        return true;
    }

    /* 检查类型注册表中是否已存在同名类型 */
    FString TypeName = Class->GetName();
    if (TypeRegistry->FindByName(TypeName) != nullptr)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotType: 类型 %s 已存在于注册表中 "), *TypeName));
        return false;
    }

    /* 创建 FIrTypeDef 并注册 */
    FIrTypeDef* TypeDef = CreateIrTypeDefForUClass(Class);
    if (!TypeDef)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotType: 创建类型定义失败 %s "), *TypeName));
        return false;
    }

    /* 注册到类型注册表 */
    if (!TypeRegistry->RegisterType(TypeDef))
    {
        delete TypeDef;
        Errors.Add(FString::Printf(TEXT("RegisterAotType: 注册类型失败 %s "), *TypeName));
        return false;
    }

    /* 标记为已注册 */
    RegisteredAotTypes.Add(WeakClass);

    /* 注册该类的所有 UFunction 为 AOT 方法 */
    if (MethodRegistry)
    {
        for (TFieldIterator<UFunction> FuncIt(Class); FuncIt; ++FuncIt)
        {
            UFunction* Function = *FuncIt;
            if (Function && !RegisteredAotMethods.Contains(TWeakObjectPtr<UFunction>(Function)))
            {
                RegisterAotMethod(Function, TypeName);
            }
        }
    }

    return true;
}

bool FIrAotTypeRegistrar::RegisterAotMethod(UFunction* Function, const FString& DeclaringTypeName)
{
    if (!Function)
    {
        Errors.Add(TEXT("RegisterAotMethod: UFunction 为空 "));
        return false;
    }

    if (!MethodRegistry)
    {
        Errors.Add(TEXT("RegisterAotMethod: 方法注册表未设置 "));
        return false;
    }

    /* 检查是否已注册 */
    TWeakObjectPtr<UFunction> WeakFunc(Function);
    if (RegisteredAotMethods.Contains(WeakFunc))
    {
        return true;
    }

    /* 创建 FIrMethodDef 并注册 */
    FIrMethodDef* MethodDef = CreateIrMethodDefForUFunction(Function, DeclaringTypeName);
    if (!MethodDef)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotMethod: 创建方法定义失败 %s "), *Function->GetName()));
        return false;
    }

    /* 注册到方法注册表 */
    if (!MethodRegistry->RegisterMethod(MethodDef))
    {
        delete MethodDef;
        Errors.Add(FString::Printf(TEXT("RegisterAotMethod: 注册方法失败 %s "), *Function->GetName()));
        return false;
    }

    /* 标记为已注册 */
    RegisteredAotMethods.Add(WeakFunc);

    return true;
}

const TArray<FString>& FIrAotTypeRegistrar::GetErrors() const
{
    return Errors;
}

int32_t FIrAotTypeRegistrar::GetRegisteredTypeCount() const
{
    return RegisteredAotTypes.Num();
}

int32_t FIrAotTypeRegistrar::GetRegisteredMethodCount() const
{
    return RegisteredAotMethods.Num();
}

FIrTypeDef* FIrAotTypeRegistrar::CreateIrTypeDefForUClass(UClass* Class)
{
    if (!Class)
    {
        return nullptr;
    }

    /* 创建运行时类型定义 */
    FIrTypeDef* TypeDef = new FIrTypeDef();

    /* 设置类型名 */
    TypeDef->Name = Class->GetName();

    /* 设置父类型 */
    UClass* SuperClass = Class->GetSuperClass();
    if (SuperClass)
    {
        /* 查找父类型是否已注册 */
        TypeDef->Parent = TypeRegistry->FindByName(SuperClass->GetName());
    }
    else
    {
        TypeDef->Parent = nullptr;
    }

    /* 设置实例大小 */
    TypeDef->Size = Class->GetPropertiesSize();

    /* 设置类型标志 */
    TypeDef->Flags = 0;
    if (Class->HasAnyClassFlags(CLASS_Abstract))
    {
        TypeDef->Flags |= 0x0001;
    }
    if (Class->HasAnyClassFlags(CLASS_Interface))
    {
        TypeDef->Flags |= 0x0002;
    }

    /* 设置对齐要求 */
    TypeDef->Alignment = Class->GetMinAlignment();

    /* 设置类型属性 */
    TypeDef->bIsValueType = false;
    TypeDef->bIsAbstract = Class->HasAnyClassFlags(CLASS_Abstract);
    TypeDef->bIsInterface = Class->HasAnyClassFlags(CLASS_Interface);

    /* Phase 7 架构师审查 P1 修复：完善布尔标志设置，与编译器端签名对齐
     *  原实现未设置 bIsSealed、bIsEnum、bIsDelegate（默认为 false）
     *  导致运行时端签名计算使用错误的布尔标志值
     *  UE UClass 没有直接的 sealed/enum/delegate 概念，需要根据类特征推断：
     *  - bIsSealed：UE 中 CLASS_Final 类似 sealed 语义
     *  - bIsEnum：UEnum 是独立的反射类型，不通过 UClass 注册，此处恒为 false
     *  - bIsDelegate：UE 委托是模板类，无法通过类标志直接判断，此处恒为 false */
    TypeDef->bIsSealed = Class->HasAnyClassFlags(CLASS_Final);
    TypeDef->bIsEnum = false;
    TypeDef->bIsDelegate = false;

    TypeDef->bIsInitialized = true;

    /* 关联 UClass */
    TypeDef->UeClass = Class;

    /* AOT 类型无 GC 描述符和静态字段 */
    TypeDef->GCDesc = nullptr;
    TypeDef->StaticFields = nullptr;

    /* 收集接口列表 */
    for (const FImplementedInterface& ImplInterface : Class->Interfaces)
    {
        if (ImplInterface.Class)
        {
            FIrTypeDef* InterfaceTypeDef = TypeRegistry->FindByName(ImplInterface.Class->GetName());
            if (InterfaceTypeDef)
            {
                TypeDef->Interfaces.Add(InterfaceTypeDef);
            }
        }
    }

    /* 收集字段定义 */
    for (TFieldIterator<FProperty> PropIt(Class); PropIt; ++PropIt)
    {
        FProperty* Property = *PropIt;
        if (!Property) continue;

        FIrFieldDef* FieldDef = new FIrFieldDef();
        FieldDef->Name = Property->GetName();
        FieldDef->DeclaringType = TypeDef;
        FieldDef->FieldTypeIndex = -1;
        FieldDef->Offset = Property->GetOffset_ForInternal();
        FieldDef->Flags = Property->PropertyFlags;
        FieldDef->bIsStatic = Property->HasAnyPropertyFlags(CPF_Static);
        FieldDef->bIsReference = Property->IsA<FObjectProperty>();

        TypeDef->Fields.Add(FieldDef);
    }

    /* Phase 7 架构师审查 P0 修复：填充 VTable.Slots
     *  原实现未填充 VTable.Slots，导致 VersionChecker 计算虚方法数恒为 0
     *  与编译器端 VersionSigner 使用 VirtualMethodCount 计算的签名不匹配
     *  此处遍历 UClass 的函数，为每个虚函数创建一个 VTableSlot
     *  Method 指针暂时为 nullptr，后续在 RegisterAotMethod 中根据 Slot 填充 */
    int32_t VirtualSlotIndex = 0;
    for (TFieldIterator<UFunction> FuncIt(Class); FuncIt; ++FuncIt)
    {
        UFunction* Function = *FuncIt;
        if (!Function)
        {
            continue;
        }

        /* 跳过静态函数，静态函数不占用虚表槽位 */
        if (Function->HasAnyFunctionFlags(FUNC_Static))
        {
            continue;
        }

        /* 虚函数判定：非 Final 的非静态函数视为虚函数
         *  与编译器端 TypeExtractor 的虚方法统计逻辑一致 */
        bool bIsVirtual = !Function->HasAnyFunctionFlags(FUNC_Final);
        if (!bIsVirtual)
        {
            continue;
        }

        FIrVTableSlot Slot;
        Slot.Method = nullptr;  /* 后续在 RegisterAotMethod 中填充 */
        Slot.Impl.IrCode = nullptr;
        Slot.Impl.FnPtr = nullptr;
        Slot.bIsHotUpdate = false;
        TypeDef->VTable.Slots.Add(Slot);

        /* 建立方法名到槽位索引的映射 */
        TypeDef->VTable.EntryMap.Add(Function->GetName(), VirtualSlotIndex);
        ++VirtualSlotIndex;
    }

    /* 方法在 RegisterAotMethod 中单独注册，此处不重复创建 */

    return TypeDef;
}

FIrMethodDef* FIrAotTypeRegistrar::CreateIrMethodDefForUFunction(UFunction* Function, const FString& DeclaringTypeName)
{
    if (!Function)
    {
        return nullptr;
    }

    /* 创建运行时方法定义 */
    FIrMethodDef* MethodDef = new FIrMethodDef();

    /* 设置方法名 */
    MethodDef->Name = Function->GetName();

    /* 设置签名索引（使用声明类型索引） */
    FIrTypeDef* DeclaringType = TypeRegistry ? TypeRegistry->FindByName(DeclaringTypeName) : nullptr;
    MethodDef->SignatureIndex = DeclaringType ? DeclaringType->TypeId : -1;

    /* AOT 方法无 IR 代码 */
    MethodDef->IrCode = nullptr;
    MethodDef->IrCodeSize = 0;

    /* 计算参数数量（排除返回值属性） */
    int32_t ParamCount = 0;
    int32_t LocalCount = 0;
    for (TFieldIterator<FProperty> ParamIt(Function); ParamIt; ++ParamIt)
    {
        FProperty* Param = *ParamIt;
        if (Param->HasAnyPropertyFlags(CPF_ReturnParm))
        {
            continue;
        }
        ++ParamCount;
    }

    MethodDef->ParamCount = static_cast<uint16_t>(ParamCount);
    MethodDef->LocalCount = static_cast<uint16_t>(LocalCount);
    MethodDef->RegCount = static_cast<uint16_t>(ParamCount + LocalCount);

    /* 设置虚表槽位 */
    MethodDef->Slot = -1;

    /* 设置方法标志 */
    MethodDef->Flags = 0;
    if (Function->HasAnyFunctionFlags(FUNC_Static))
    {
        MethodDef->Flags |= 0x0010;
    }
    if (Function->HasAnyFunctionFlags(FUNC_Final) == false)
    {
        MethodDef->Flags |= 0x0040;
    }

    /* 设置方法属性 */
    MethodDef->bIsStatic = Function->HasAnyFunctionFlags(FUNC_Static);
    MethodDef->bIsVirtual = !Function->HasAnyFunctionFlags(FUNC_Static) && !Function->HasAnyFunctionFlags(FUNC_Final);
    MethodDef->bIsHotUpdate = false;

    /* 设置返回类型 */
    FProperty* ReturnProp = Function->GetReturnProperty();
    if (ReturnProp)
    {
        if (ReturnProp->IsA<FIntProperty>() || ReturnProp->IsA<FBoolProperty>())
        {
            MethodDef->ReturnType = EIrTypeKind::I4;
        }
        else if (ReturnProp->IsA<FInt64Property>())
        {
            MethodDef->ReturnType = EIrTypeKind::I8;
        }
        else if (ReturnProp->IsA<FFloatProperty>())
        {
            MethodDef->ReturnType = EIrTypeKind::R4;
        }
        else if (ReturnProp->IsA<FDoubleProperty>())
        {
            MethodDef->ReturnType = EIrTypeKind::R8;
        }
        else if (ReturnProp->IsA<FObjectProperty>() || ReturnProp->IsA<FWeakObjectProperty>())
        {
            MethodDef->ReturnType = EIrTypeKind::Class;
        }
        else if (ReturnProp->IsA<FStructProperty>())
        {
            MethodDef->ReturnType = EIrTypeKind::ValueType;
        }
        else
        {
            MethodDef->ReturnType = EIrTypeKind::Void;
        }
    }
    else
    {
        MethodDef->ReturnType = EIrTypeKind::Void;
    }

    /* 收集参数类型 */
    for (TFieldIterator<FProperty> ParamIt(Function); ParamIt; ++ParamIt)
    {
        FProperty* Param = *ParamIt;
        if (Param->HasAnyPropertyFlags(CPF_ReturnParm))
        {
            continue;
        }

        EIrTypeKind ParamType = EIrTypeKind::Void;
        if (Param->IsA<FIntProperty>() || Param->IsA<FBoolProperty>())
        {
            ParamType = EIrTypeKind::I4;
        }
        else if (Param->IsA<FInt64Property>())
        {
            ParamType = EIrTypeKind::I8;
        }
        else if (Param->IsA<FFloatProperty>())
        {
            ParamType = EIrTypeKind::R4;
        }
        else if (Param->IsA<FDoubleProperty>())
        {
            ParamType = EIrTypeKind::R8;
        }
        else if (Param->IsA<FObjectProperty>() || Param->IsA<FWeakObjectProperty>())
        {
            ParamType = EIrTypeKind::Class;
        }
        else if (Param->IsA<FStructProperty>())
        {
            ParamType = EIrTypeKind::ValueType;
        }

        MethodDef->ParamTypes.Add(ParamType);
    }

    return MethodDef;
}
