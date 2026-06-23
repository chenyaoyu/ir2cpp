#include "Reflection/IrReflectionExtended.h"
#include "Reflection/IrReflection.h"
#include "Interpreter/Interpreter.h"

// ============================================================
// FIrParameterInfo 实现
// ============================================================

/** 构造函数 */
FIrParameterInfo::FIrParameterInfo()
    : ParamDef(nullptr)
{
}

/** 带参数定义的构造函数 */
FIrParameterInfo::FIrParameterInfo(const FIrParameterDef* InParamDef)
    : ParamDef(InParamDef)
{
}

/** 析构函数 */
FIrParameterInfo::~FIrParameterInfo()
{
}

/** 获取参数名 */
FString FIrParameterInfo::GetName() const
{
    if (!ParamDef)
    {
        return FString();
    }
    return ParamDef->Name;
}

/** 获取参数类型种类 */
EIrTypeKind FIrParameterInfo::GetParameterType() const
{
    if (!ParamDef)
    {
        return EIrTypeKind::Void;
    }
    return ParamDef->ParameterType;
}

/** 获取参数位置索引（从0开始） */
int32_t FIrParameterInfo::GetPosition() const
{
    if (!ParamDef)
    {
        return -1;
    }
    return ParamDef->Position;
}

/** 是否引用传递（ref参数） */
bool FIrParameterInfo::IsByRef() const
{
    if (!ParamDef)
    {
        return false;
    }
    return ParamDef->bIsByRef;
}

/** 是否out参数（仅输出不输入） */
bool FIrParameterInfo::IsOut() const
{
    if (!ParamDef)
    {
        return false;
    }
    return ParamDef->bIsOut;
}

/** 是否可选参数 */
bool FIrParameterInfo::IsOptional() const
{
    if (!ParamDef)
    {
        return false;
    }
    return ParamDef->bIsOptional;
}

/** 是否有默认值 */
bool FIrParameterInfo::HasDefaultValue() const
{
    if (!ParamDef)
    {
        return false;
    }
    return ParamDef->bHasDefaultValue;
}

/** 获取默认值（仅当HasDefaultValue为true时有效） */
int64_t FIrParameterInfo::GetDefaultValue() const
{
    if (!ParamDef || !ParamDef->bHasDefaultValue)
    {
        return 0;
    }
    return ParamDef->DefaultValue;
}

/** 获取底层参数定义指针 */
const FIrParameterDef* FIrParameterInfo::GetParameterDef() const
{
    return ParamDef;
}

// ============================================================
// FIrAttributeHandle 实现
// ============================================================

/** 构造函数 */
FIrAttributeHandle::FIrAttributeHandle()
    : AttributeDef(nullptr)
    , Interpreter(nullptr)
    , CachedAttributeType(nullptr)
    , CachedTargetType(nullptr)
    , CachedTargetMethod(nullptr)
    , CachedTargetField(nullptr)
    , CachedTargetProperty(nullptr)
{
}

/** 带特性定义的构造函数 */
FIrAttributeHandle::FIrAttributeHandle(FIrAttributeDef* InAttributeDef)
    : AttributeDef(InAttributeDef)
    , Interpreter(nullptr)
    , CachedAttributeType(nullptr)
    , CachedTargetType(nullptr)
    , CachedTargetMethod(nullptr)
    , CachedTargetField(nullptr)
    , CachedTargetProperty(nullptr)
{
}

/** 析构函数 */
FIrAttributeHandle::~FIrAttributeHandle()
{
    if (CachedAttributeType)
    {
        delete CachedAttributeType;
        CachedAttributeType = nullptr;
    }
    if (CachedTargetType)
    {
        delete CachedTargetType;
        CachedTargetType = nullptr;
    }
    if (CachedTargetMethod)
    {
        delete CachedTargetMethod;
        CachedTargetMethod = nullptr;
    }
    if (CachedTargetField)
    {
        delete CachedTargetField;
        CachedTargetField = nullptr;
    }
    if (CachedTargetProperty)
    {
        delete CachedTargetProperty;
        CachedTargetProperty = nullptr;
    }
}

/** 获取特性类型句柄 */
FIrTypeHandle* FIrAttributeHandle::GetAttributeType() const
{
    if (!AttributeDef || !AttributeDef->AttributeType)
    {
        return nullptr;
    }

    if (!CachedAttributeType || CachedAttributeType->GetTypeDef() != AttributeDef->AttributeType)
    {
        if (CachedAttributeType)
        {
            delete CachedAttributeType;
        }
        CachedAttributeType = new FIrTypeHandle(AttributeDef->AttributeType);
        CachedAttributeType->SetInterpreter(Interpreter);
    }
    return CachedAttributeType;
}

/** 获取被修饰的目标类型句柄（仅当TargetType==Type时有效） */
FIrTypeHandle* FIrAttributeHandle::GetTargetType() const
{
    if (!AttributeDef || AttributeDef->TargetType != EIrAttributeTarget::Type || !AttributeDef->TargetTypeDef)
    {
        return nullptr;
    }

    if (!CachedTargetType || CachedTargetType->GetTypeDef() != AttributeDef->TargetTypeDef)
    {
        if (CachedTargetType)
        {
            delete CachedTargetType;
        }
        CachedTargetType = new FIrTypeHandle(AttributeDef->TargetTypeDef);
        CachedTargetType->SetInterpreter(Interpreter);
    }
    return CachedTargetType;
}

/** 获取被修饰的目标方法句柄（仅当TargetType==Method/Constructor时有效） */
FIrMethodHandle* FIrAttributeHandle::GetTargetMethod() const
{
    if (!AttributeDef || !AttributeDef->TargetMethodDef)
    {
        return nullptr;
    }

    if (AttributeDef->TargetType != EIrAttributeTarget::Method &&
        AttributeDef->TargetType != EIrAttributeTarget::Constructor)
    {
        return nullptr;
    }

    if (!CachedTargetMethod)
    {
        CachedTargetMethod = new FIrMethodHandle(AttributeDef->TargetMethodDef);
        CachedTargetMethod->SetInterpreter(Interpreter);
    }
    return CachedTargetMethod;
}

/** 获取被修饰的目标字段句柄（仅当TargetType==Field时有效） */
FIrFieldHandle* FIrAttributeHandle::GetTargetField() const
{
    if (!AttributeDef || AttributeDef->TargetType != EIrAttributeTarget::Field || !AttributeDef->TargetFieldDef)
    {
        return nullptr;
    }

    if (!CachedTargetField)
    {
        CachedTargetField = new FIrFieldHandle(AttributeDef->TargetFieldDef);
    }
    return CachedTargetField;
}

/** 获取被修饰的目标属性句柄（仅当TargetType==Property时有效） */
FIrPropertyHandle* FIrAttributeHandle::GetTargetProperty() const
{
    if (!AttributeDef || AttributeDef->TargetType != EIrAttributeTarget::Property)
    {
        return nullptr;
    }

    /* 通过目标类型定义查找属性 */
    if (!AttributeDef->TargetTypeDef || AttributeDef->TargetPropertyName.IsEmpty())
    {
        return nullptr;
    }

    if (!CachedTargetProperty)
    {
        FIrPropertyDef* PropDef = AttributeDef->TargetTypeDef->FindProperty(AttributeDef->TargetPropertyName);
        if (!PropDef)
        {
            return nullptr;
        }
        CachedTargetProperty = new FIrPropertyHandle(PropDef);
        CachedTargetProperty->SetInterpreter(Interpreter);
    }
    return CachedTargetProperty;
}

/** 获取特性属性的值（按属性名查询） */
FString FIrAttributeHandle::GetPropertyValue(const FString& PropName) const
{
    if (!AttributeDef)
    {
        return FString();
    }

    const FString* Found = AttributeDef->PropertyValues.Find(PropName);
    if (Found)
    {
        return *Found;
    }
    return FString();
}

/** 获取特性所有字段值（字段名到值的映射） */
TMap<FString, FString> FIrAttributeHandle::GetFieldValues() const
{
    if (!AttributeDef)
    {
        return TMap<FString, FString>();
    }
    return AttributeDef->FieldValues;
}

/** 获取特性ID */
int32_t FIrAttributeHandle::GetAttributeId() const
{
    if (!AttributeDef)
    {
        return -1;
    }
    return AttributeDef->AttributeId;
}

/** 获取特性类型名 */
FString FIrAttributeHandle::GetAttributeTypeName() const
{
    if (!AttributeDef)
    {
        return FString();
    }
    return AttributeDef->AttributeTypeName;
}

/** 获取目标类型（特性所修饰的元素类型） */
EIrAttributeTarget FIrAttributeHandle::GetTargetKind() const
{
    if (!AttributeDef)
    {
        return EIrAttributeTarget::None;
    }
    return AttributeDef->TargetType;
}

/** 获取底层特性定义指针 */
FIrAttributeDef* FIrAttributeHandle::GetAttributeDef() const
{
    return AttributeDef;
}

/** 设置解释器实例 */
void FIrAttributeHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

// ============================================================
// FIrEventHandle 实现
// ============================================================

/** 构造函数 */
FIrEventHandle::FIrEventHandle()
    : EventDef(nullptr)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedEventHandlerType(nullptr)
    , CachedAddMethod(nullptr)
    , CachedRemoveMethod(nullptr)
    , CachedRaiseMethod(nullptr)
{
}

/** 带事件定义的构造函数 */
FIrEventHandle::FIrEventHandle(FIrEventDef* InEventDef)
    : EventDef(InEventDef)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedEventHandlerType(nullptr)
    , CachedAddMethod(nullptr)
    , CachedRemoveMethod(nullptr)
    , CachedRaiseMethod(nullptr)
{
}

/** 析构函数 */
FIrEventHandle::~FIrEventHandle()
{
    if (CachedDeclaringType)
    {
        delete CachedDeclaringType;
        CachedDeclaringType = nullptr;
    }
    if (CachedEventHandlerType)
    {
        delete CachedEventHandlerType;
        CachedEventHandlerType = nullptr;
    }
    if (CachedAddMethod)
    {
        delete CachedAddMethod;
        CachedAddMethod = nullptr;
    }
    if (CachedRemoveMethod)
    {
        delete CachedRemoveMethod;
        CachedRemoveMethod = nullptr;
    }
    if (CachedRaiseMethod)
    {
        delete CachedRaiseMethod;
        CachedRaiseMethod = nullptr;
    }
}

/** 获取事件名 */
FString FIrEventHandle::GetName() const
{
    if (!EventDef)
    {
        return FString();
    }
    return EventDef->Name;
}

/** 获取声明类型句柄 */
FIrTypeHandle* FIrEventHandle::GetDeclaringType() const
{
    if (!EventDef || !EventDef->DeclaringType)
    {
        return nullptr;
    }

    if (!CachedDeclaringType || CachedDeclaringType->GetTypeDef() != EventDef->DeclaringType)
    {
        if (CachedDeclaringType)
        {
            delete CachedDeclaringType;
        }
        CachedDeclaringType = new FIrTypeHandle(EventDef->DeclaringType);
        CachedDeclaringType->SetInterpreter(Interpreter);
    }
    return CachedDeclaringType;
}

/** 获取事件处理器类型句柄（委托类型） */
FIrTypeHandle* FIrEventHandle::GetEventHandlerType() const
{
    if (!EventDef || !EventDef->EventHandlerType)
    {
        return nullptr;
    }

    if (!CachedEventHandlerType || CachedEventHandlerType->GetTypeDef() != EventDef->EventHandlerType)
    {
        if (CachedEventHandlerType)
        {
            delete CachedEventHandlerType;
        }
        CachedEventHandlerType = new FIrTypeHandle(EventDef->EventHandlerType);
        CachedEventHandlerType->SetInterpreter(Interpreter);
    }
    return CachedEventHandlerType;
}

/** 获取订阅方法句柄（add_OnXxx） */
FIrMethodHandle* FIrEventHandle::GetAddMethod() const
{
    if (!EventDef || !EventDef->AddMethod)
    {
        return nullptr;
    }

    if (!CachedAddMethod)
    {
        CachedAddMethod = new FIrMethodHandle(EventDef->AddMethod);
        CachedAddMethod->SetInterpreter(Interpreter);
    }
    return CachedAddMethod;
}

/** 获取取消订阅方法句柄（remove_OnXxx） */
FIrMethodHandle* FIrEventHandle::GetRemoveMethod() const
{
    if (!EventDef || !EventDef->RemoveMethod)
    {
        return nullptr;
    }

    if (!CachedRemoveMethod)
    {
        CachedRemoveMethod = new FIrMethodHandle(EventDef->RemoveMethod);
        CachedRemoveMethod->SetInterpreter(Interpreter);
    }
    return CachedRemoveMethod;
}

/** 获取触发方法句柄（raise_OnXxx，可为null） */
FIrMethodHandle* FIrEventHandle::GetRaiseMethod() const
{
    if (!EventDef || !EventDef->RaiseMethod)
    {
        return nullptr;
    }

    if (!CachedRaiseMethod)
    {
        CachedRaiseMethod = new FIrMethodHandle(EventDef->RaiseMethod);
        CachedRaiseMethod->SetInterpreter(Interpreter);
    }
    return CachedRaiseMethod;
}

/** 订阅事件（调用add方法） */
bool FIrEventHandle::AddHandler(void* Object, void* Handler) const
{
    if (!EventDef || !EventDef->AddMethod)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrEventHandle::AddHandler: 事件或订阅方法为空 "));
        return false;
    }

    FIrMethodHandle* AddMethod = GetAddMethod();
    if (!AddMethod)
    {
        return false;
    }

    /* 调用add方法，参数为对象指针和处理器指针 */
    void* Args[1] = { Handler };
    return AddMethod->Invoke(Object, Args, 1, nullptr);
}

/** 取消订阅事件（调用remove方法） */
bool FIrEventHandle::RemoveHandler(void* Object, void* Handler) const
{
    if (!EventDef || !EventDef->RemoveMethod)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrEventHandle::RemoveHandler: 事件或取消订阅方法为空 "));
        return false;
    }

    FIrMethodHandle* RemoveMethod = GetRemoveMethod();
    if (!RemoveMethod)
    {
        return false;
    }

    /* 调用remove方法，参数为对象指针和处理器指针 */
    void* Args[1] = { Handler };
    return RemoveMethod->Invoke(Object, Args, 1, nullptr);
}

/** 是否多播事件 */
bool FIrEventHandle::IsMulticast() const
{
    if (!EventDef)
    {
        return false;
    }
    return EventDef->bIsMulticast;
}

/** 获取事件ID */
int32_t FIrEventHandle::GetEventId() const
{
    if (!EventDef)
    {
        return -1;
    }
    return EventDef->EventId;
}

/** 获取底层事件定义指针 */
FIrEventDef* FIrEventHandle::GetEventDef() const
{
    return EventDef;
}

/** 设置解释器实例 */
void FIrEventHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

// ============================================================
// FIrPropertyHandle 实现
// ============================================================

/** 构造函数 */
FIrPropertyHandle::FIrPropertyHandle()
    : PropertyDef(nullptr)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedGetMethod(nullptr)
    , CachedSetMethod(nullptr)
{
}

/** 带属性定义的构造函数 */
FIrPropertyHandle::FIrPropertyHandle(FIrPropertyDef* InPropertyDef)
    : PropertyDef(InPropertyDef)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedGetMethod(nullptr)
    , CachedSetMethod(nullptr)
{
}

/** 析构函数 */
FIrPropertyHandle::~FIrPropertyHandle()
{
    if (CachedDeclaringType)
    {
        delete CachedDeclaringType;
        CachedDeclaringType = nullptr;
    }
    if (CachedGetMethod)
    {
        delete CachedGetMethod;
        CachedGetMethod = nullptr;
    }
    if (CachedSetMethod)
    {
        delete CachedSetMethod;
        CachedSetMethod = nullptr;
    }
}

/** 获取属性名 */
FString FIrPropertyHandle::GetName() const
{
    if (!PropertyDef)
    {
        return FString();
    }
    return PropertyDef->Name;
}

/** 获取声明类型句柄 */
FIrTypeHandle* FIrPropertyHandle::GetDeclaringType() const
{
    if (!PropertyDef || !PropertyDef->DeclaringType)
    {
        return nullptr;
    }

    if (!CachedDeclaringType || CachedDeclaringType->GetTypeDef() != PropertyDef->DeclaringType)
    {
        if (CachedDeclaringType)
        {
            delete CachedDeclaringType;
        }
        CachedDeclaringType = new FIrTypeHandle(PropertyDef->DeclaringType);
        CachedDeclaringType->SetInterpreter(Interpreter);
    }
    return CachedDeclaringType;
}

/** 获取属性类型种类 */
EIrTypeKind FIrPropertyHandle::GetPropertyType() const
{
    if (!PropertyDef)
    {
        return EIrTypeKind::Void;
    }
    return PropertyDef->PropertyType;
}

/** 读取属性值（调用getter方法） */
bool FIrPropertyHandle::GetValue(void* Object, void* OutValue) const
{
    if (!PropertyDef || !PropertyDef->GetMethod)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrPropertyHandle::GetValue: 属性不可读或getter方法为空 "));
        return false;
    }

    if (!OutValue)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrPropertyHandle::GetValue: 输出参数为空 "));
        return false;
    }

    FIrMethodHandle* GetMethod = GetGetMethod();
    if (!GetMethod)
    {
        return false;
    }

    /* 调用getter方法，无参数，返回值通过OutValue返回 */
    return GetMethod->Invoke(Object, nullptr, 0, OutValue);
}

/** 设置属性值（调用setter方法） */
bool FIrPropertyHandle::SetValue(void* Object, void* Value) const
{
    if (!PropertyDef || !PropertyDef->SetMethod)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrPropertyHandle::SetValue: 属性不可写或setter方法为空 "));
        return false;
    }

    if (!Value)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrPropertyHandle::SetValue: 值参数为空 "));
        return false;
    }

    FIrMethodHandle* SetMethod = GetSetMethod();
    if (!SetMethod)
    {
        return false;
    }

    /* 调用setter方法，参数为要设置的值 */
    void* Args[1] = { Value };
    return SetMethod->Invoke(Object, Args, 1, nullptr);
}

/** 获取getter方法句柄 */
FIrMethodHandle* FIrPropertyHandle::GetGetMethod() const
{
    if (!PropertyDef || !PropertyDef->GetMethod)
    {
        return nullptr;
    }

    if (!CachedGetMethod)
    {
        CachedGetMethod = new FIrMethodHandle(PropertyDef->GetMethod);
        CachedGetMethod->SetInterpreter(Interpreter);
    }
    return CachedGetMethod;
}

/** 获取setter方法句柄 */
FIrMethodHandle* FIrPropertyHandle::GetSetMethod() const
{
    if (!PropertyDef || !PropertyDef->SetMethod)
    {
        return nullptr;
    }

    if (!CachedSetMethod)
    {
        CachedSetMethod = new FIrMethodHandle(PropertyDef->SetMethod);
        CachedSetMethod->SetInterpreter(Interpreter);
    }
    return CachedSetMethod;
}

/** 是否可读 */
bool FIrPropertyHandle::CanRead() const
{
    if (!PropertyDef)
    {
        return false;
    }
    return PropertyDef->bCanRead && PropertyDef->GetMethod != nullptr;
}

/** 是否可写 */
bool FIrPropertyHandle::CanWrite() const
{
    if (!PropertyDef)
    {
        return false;
    }
    return PropertyDef->bCanWrite && PropertyDef->SetMethod != nullptr;
}

/** 获取索引参数列表（用于索引属性，如this[int]） */
TArray<FIrParameterInfo> FIrPropertyHandle::GetIndexParameters() const
{
    TArray<FIrParameterInfo> Result;
    if (!PropertyDef)
    {
        return Result;
    }

    /* 为每个索引参数定义创建参数信息 */
    for (const FIrParameterDef& ParamDef : PropertyDef->IndexParameters)
    {
        Result.Emplace(&ParamDef);
    }
    return Result;
}

/** 获取属性ID */
int32_t FIrPropertyHandle::GetPropertyId() const
{
    if (!PropertyDef)
    {
        return -1;
    }
    return PropertyDef->PropertyId;
}

/** 获取底层属性定义指针 */
FIrPropertyDef* FIrPropertyHandle::GetPropertyDef() const
{
    return PropertyDef;
}

/** 设置解释器实例 */
void FIrPropertyHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

// ============================================================
// FIrConstructorHandle 实现
// ============================================================

/** 构造函数 */
FIrConstructorHandle::FIrConstructorHandle()
    : ConstructorDef(nullptr)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , bParamCacheBuilt(false)
{
}

/** 带构造函数定义的构造函数 */
FIrConstructorHandle::FIrConstructorHandle(FIrConstructorDef* InConstructorDef)
    : ConstructorDef(InConstructorDef)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , bParamCacheBuilt(false)
{
}

/** 析构函数 */
FIrConstructorHandle::~FIrConstructorHandle()
{
    if (CachedDeclaringType)
    {
        delete CachedDeclaringType;
        CachedDeclaringType = nullptr;
    }
    for (FIrTypeHandle* Handle : CachedParamTypes)
    {
        delete Handle;
    }
    CachedParamTypes.Empty();
}

/** 获取声明类型句柄 */
FIrTypeHandle* FIrConstructorHandle::GetDeclaringType() const
{
    if (!ConstructorDef || !ConstructorDef->DeclaringType)
    {
        return nullptr;
    }

    if (!CachedDeclaringType || CachedDeclaringType->GetTypeDef() != ConstructorDef->DeclaringType)
    {
        if (CachedDeclaringType)
        {
            delete CachedDeclaringType;
        }
        CachedDeclaringType = new FIrTypeHandle(ConstructorDef->DeclaringType);
        CachedDeclaringType->SetInterpreter(Interpreter);
    }
    return CachedDeclaringType;
}

/** 获取参数类型列表 */
TArray<FIrTypeHandle*> FIrConstructorHandle::GetParameters() const
{
    if (!ConstructorDef)
    {
        return TArray<FIrTypeHandle*>();
    }

    if (!bParamCacheBuilt)
    {
        for (FIrTypeHandle* Handle : CachedParamTypes)
        {
            delete Handle;
        }
        CachedParamTypes.Empty();

        /* 参数类型目前只存储了EIrTypeKind，无法直接映射到FIrTypeHandle */
        /* 对于有类型定义的参数（ParameterTypeIndex >= 0），尝试从声明类型上下文查找 */
        /* 当前实现返回空列表，后续可通过扩展元数据来支持 */

        bParamCacheBuilt = true;
    }
    return CachedParamTypes;
}

/** 获取参数信息列表（包含名称、修饰符等详细信息） */
TArray<FIrParameterInfo> FIrConstructorHandle::GetParameterInfos() const
{
    TArray<FIrParameterInfo> Result;
    if (!ConstructorDef)
    {
        return Result;
    }

    /* 为每个参数定义创建参数信息 */
    for (const FIrParameterDef& ParamDef : ConstructorDef->Parameters)
    {
        Result.Emplace(&ParamDef);
    }
    return Result;
}

/** 调用构造函数（创建实例并初始化） */
bool FIrConstructorHandle::Invoke(void** Args, int32_t ArgCount, void** RetValue) const
{
    if (!ConstructorDef)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 构造函数定义为空 "));
        return false;
    }

    if (!ConstructorDef->MethodDef)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 构造函数对应的方法定义为空 "));
        return false;
    }

    if (!Interpreter)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 解释器为空，无法调用构造函数 "));
        return false;
    }

    /* 静态构造函数（.cctor）不需要实例，直接调用 */
    if (ConstructorDef->bIsStatic)
    {
        EIrExecResult Result = Interpreter->Execute(ConstructorDef->MethodDef, Args, ArgCount, RetValue);
        return Result == EIrExecResult::Success;
    }

    /* 实例构造函数：先分配实例，再调用.ctor方法 */
    if (!ConstructorDef->DeclaringType)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 声明类型为空 "));
        return false;
    }

    /* 确保类型已初始化 */
    ConstructorDef->DeclaringType->Initialize();

    /* 分配实例 */
    UIrObject* Instance = ConstructorDef->DeclaringType->AllocateInstance();
    if (!Instance)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 分配实例失败 "));
        return false;
    }

    /* 构造完整参数数组：第一个参数为this指针 */
    int32_t FullArgCount = ArgCount + 1;
    void** FullArgs = static_cast<void**>(FMemory::Alloc(FullArgCount * sizeof(void*)));
    FullArgs[0] = Instance;
    if (ArgCount > 0 && Args)
    {
        FMemory::Memcpy(FullArgs + 1, Args, ArgCount * sizeof(void*));
    }

    /* 通过解释器执行.ctor方法 */
    EIrExecResult Result = Interpreter->Execute(ConstructorDef->MethodDef, FullArgs, FullArgCount, RetValue);

    /* 释放临时参数数组 */
    FMemory::Free(FullArgs);

    if (Result != EIrExecResult::Success)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrConstructorHandle::Invoke: 构造函数调用失败，结果: %d "), static_cast<int32>(Result));
        return false;
    }

    /* 返回创建的实例指针 */
    if (RetValue)
    {
        *RetValue = Instance;
    }

    return true;
}

/** 获取构造函数ID */
int32_t FIrConstructorHandle::GetConstructorId() const
{
    if (!ConstructorDef)
    {
        return -1;
    }
    return ConstructorDef->ConstructorId;
}

/** 是否静态构造函数（.cctor） */
bool FIrConstructorHandle::IsStatic() const
{
    if (!ConstructorDef)
    {
        return false;
    }
    return ConstructorDef->bIsStatic;
}

/** 获取底层构造函数定义指针 */
FIrConstructorDef* FIrConstructorHandle::GetConstructorDef() const
{
    return ConstructorDef;
}

/** 设置解释器实例 */
void FIrConstructorHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}
