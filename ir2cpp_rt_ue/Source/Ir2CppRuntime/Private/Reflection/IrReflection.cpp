#include "Reflection/IrReflection.h"
#include "Reflection/IrReflectionExtended.h"
#include "Interpreter/Interpreter.h"
#include "TypeSystem/RuntimeType.h"
#include "GC/GCIntegration.h"

// ============================================================
// FIrTypeHandle 实现
// ============================================================

/** 构造函数 */
FIrTypeHandle::FIrTypeHandle()
    : TypeDef(nullptr)
    , Interpreter(nullptr)
    , CachedBaseType(nullptr)
    , bFieldCacheBuilt(false)
    , bMethodCacheBuilt(false)
    , bInterfaceCacheBuilt(false)
    , bEventCacheBuilt(false)
    , bPropertyCacheBuilt(false)
    , bConstructorCacheBuilt(false)
    , bAttributeCacheBuilt(false)
{
}

/** 带类型定义的构造函数 */
FIrTypeHandle::FIrTypeHandle(FIrTypeDef* InTypeDef)
    : TypeDef(InTypeDef)
    , Interpreter(nullptr)
    , CachedBaseType(nullptr)
    , bFieldCacheBuilt(false)
    , bMethodCacheBuilt(false)
    , bInterfaceCacheBuilt(false)
    , bEventCacheBuilt(false)
    , bPropertyCacheBuilt(false)
    , bConstructorCacheBuilt(false)
    , bAttributeCacheBuilt(false)
{
}

/** 析构函数 */
FIrTypeHandle::~FIrTypeHandle()
{
    ClearCache();
}

/** 获取类型名（不含命名空间） */
FString FIrTypeHandle::GetName() const
{
    if (!TypeDef)
    {
        return FString();
    }
    /* 从全名中提取短名：如果包含'.'，取最后一段 */
    const FString& FullName = TypeDef->Name;
    int32 DotIndex;
    if (FullName.FindChar(TEXT('.'), DotIndex))
    {
        return FullName.RightChop(DotIndex + 1);
    }
    return FullName;
}

/** 获取命名空间 */
FString FIrTypeHandle::GetNamespace() const
{
    if (!TypeDef)
    {
        return FString();
    }
    /* 从全名中提取命名空间：如果包含'.'，取最后一个'.'之前的部分 */
    const FString& FullName = TypeDef->Name;
    int32 DotIndex;
    if (FullName.FindLastChar(TEXT('.'), DotIndex))
    {
        return FullName.Left(DotIndex);
    }
    return FString();
}

/** 获取全名（命名空间.类型名） */
FString FIrTypeHandle::GetFullName() const
{
    if (!TypeDef)
    {
        return FString();
    }
    return TypeDef->Name;
}

/** 获取父类型句柄 */
FIrTypeHandle* FIrTypeHandle::GetBaseType() const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    if (!bInterfaceCacheBuilt)
    {
        /* 使用缓存，如果父类型未变则复用 */
        if (CachedBaseType && CachedBaseType->GetTypeDef() == TypeDef->Parent)
        {
            return CachedBaseType;
        }
    }

    if (!TypeDef->Parent)
    {
        if (CachedBaseType)
        {
            delete CachedBaseType;
            CachedBaseType = nullptr;
        }
        return nullptr;
    }

    /* 创建父类型句柄 */
    if (CachedBaseType)
    {
        delete CachedBaseType;
    }
    CachedBaseType = new FIrTypeHandle(TypeDef->Parent);
    CachedBaseType->SetInterpreter(Interpreter);
    return CachedBaseType;
}

/** 是否值类型 */
bool FIrTypeHandle::IsValueType() const
{
    if (!TypeDef)
    {
        return false;
    }
    return TypeDef->bIsValueType;
}

/** 是否引用类型（class） */
bool FIrTypeHandle::IsClass() const
{
    if (!TypeDef)
    {
        return false;
    }
    /* 非值类型、非接口、非枚举即为class */
    return !TypeDef->bIsValueType && !TypeDef->bIsInterface;
}

/** 是否接口 */
bool FIrTypeHandle::IsInterface() const
{
    if (!TypeDef)
    {
        return false;
    }
    return TypeDef->bIsInterface;
}

/** 是否抽象类型 */
bool FIrTypeHandle::IsAbstract() const
{
    if (!TypeDef)
    {
        return false;
    }
    return TypeDef->bIsAbstract;
}

/** 是否枚举类型 */
bool FIrTypeHandle::IsEnum() const
{
    if (!TypeDef)
    {
        return false;
    }
    /* 枚举类型判断：值类型且继承自System.Enum，通过Flags中的标记判断 */
    if (!TypeDef->bIsValueType)
    {
        return false;
    }
    /* 检查父类型是否为Enum（通过名称判断） */
    if (TypeDef->Parent && TypeDef->Parent->Name == TEXT("System.Enum"))
    {
        return true;
    }
    return false;
}

/** 获取所有字段句柄 */
TArray<FIrFieldHandle*> FIrTypeHandle::GetFields() const
{
    if (!TypeDef)
    {
        return TArray<FIrFieldHandle*>();
    }

    if (!bFieldCacheBuilt)
    {
        BuildFieldCache();
    }
    return CachedFieldHandles;
}

/** 获取所有方法句柄 */
TArray<FIrMethodHandle*> FIrTypeHandle::GetMethods() const
{
    if (!TypeDef)
    {
        return TArray<FIrMethodHandle*>();
    }

    if (!bMethodCacheBuilt)
    {
        BuildMethodCache();
    }
    return CachedMethodHandles;
}

/** 获取所有接口句柄 */
TArray<FIrTypeHandle*> FIrTypeHandle::GetInterfaces() const
{
    if (!TypeDef)
    {
        return TArray<FIrTypeHandle*>();
    }

    if (!bInterfaceCacheBuilt)
    {
        BuildInterfaceCache();
    }
    return CachedInterfaceHandles;
}

/** 获取所有事件句柄 */
TArray<FIrEventHandle*> FIrTypeHandle::GetEvents() const
{
    if (!TypeDef)
    {
        return TArray<FIrEventHandle*>();
    }

    if (!bEventCacheBuilt)
    {
        BuildEventCache();
    }
    return CachedEventHandles;
}

/** 获取所有属性句柄 */
TArray<FIrPropertyHandle*> FIrTypeHandle::GetProperties() const
{
    if (!TypeDef)
    {
        return TArray<FIrPropertyHandle*>();
    }

    if (!bPropertyCacheBuilt)
    {
        BuildPropertyCache();
    }
    return CachedPropertyHandles;
}

/** 获取所有构造函数句柄 */
TArray<FIrConstructorHandle*> FIrTypeHandle::GetConstructors() const
{
    if (!TypeDef)
    {
        return TArray<FIrConstructorHandle*>();
    }

    if (!bConstructorCacheBuilt)
    {
        BuildConstructorCache();
    }
    return CachedConstructorHandles;
}

/** 获取类型上的所有特性句柄 */
TArray<FIrAttributeHandle*> FIrTypeHandle::GetCustomAttributes() const
{
    if (!TypeDef)
    {
        return TArray<FIrAttributeHandle*>();
    }

    if (!bAttributeCacheBuilt)
    {
        BuildAttributeCache();
    }
    return CachedAttributeHandles;
}

/** 按名查找字段句柄 */
FIrFieldHandle* FIrTypeHandle::GetFieldByName(const FString& Name) const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 先在缓存中查找 */
    if (bFieldCacheBuilt)
    {
        for (FIrFieldHandle* Handle : CachedFieldHandles)
        {
            if (Handle && Handle->GetName() == Name)
            {
                return Handle;
            }
        }
        return nullptr;
    }

    /* 直接通过类型定义查找 */
    FIrFieldDef* FieldDef = TypeDef->FindField(Name);
    if (!FieldDef)
    {
        return nullptr;
    }

    FIrFieldHandle* Handle = new FIrFieldHandle(FieldDef);
    return Handle;
}

/** 按名查找方法句柄 */
FIrMethodHandle* FIrTypeHandle::GetMethodByName(const FString& Name) const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 先在缓存中查找 */
    if (bMethodCacheBuilt)
    {
        for (FIrMethodHandle* Handle : CachedMethodHandles)
        {
            if (Handle && Handle->GetName() == Name)
            {
                return Handle;
            }
        }
        return nullptr;
    }

    /* 直接通过类型定义查找 */
    FIrMethodDef* MethodDef = TypeDef->FindMethod(Name);
    if (!MethodDef)
    {
        return nullptr;
    }

    FIrMethodHandle* Handle = new FIrMethodHandle(MethodDef);
    Handle->SetInterpreter(Interpreter);
    return Handle;
}

/** 按名查找事件句柄 */
FIrEventHandle* FIrTypeHandle::GetEventByName(const FString& Name) const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 先在缓存中查找 */
    if (bEventCacheBuilt)
    {
        for (FIrEventHandle* Handle : CachedEventHandles)
        {
            if (Handle && Handle->GetName() == Name)
            {
                return Handle;
            }
        }
        return nullptr;
    }

    /* 直接通过类型定义查找 */
    FIrEventDef* EventDef = TypeDef->FindEvent(Name);
    if (!EventDef)
    {
        return nullptr;
    }

    FIrEventHandle* Handle = new FIrEventHandle(EventDef);
    Handle->SetInterpreter(Interpreter);
    return Handle;
}

/** 按名查找属性句柄 */
FIrPropertyHandle* FIrTypeHandle::GetPropertyByName(const FString& Name) const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 先在缓存中查找 */
    if (bPropertyCacheBuilt)
    {
        for (FIrPropertyHandle* Handle : CachedPropertyHandles)
        {
            if (Handle && Handle->GetName() == Name)
            {
                return Handle;
            }
        }
        return nullptr;
    }

    /* 直接通过类型定义查找 */
    FIrPropertyDef* PropertyDef = TypeDef->FindProperty(Name);
    if (!PropertyDef)
    {
        return nullptr;
    }

    FIrPropertyHandle* Handle = new FIrPropertyHandle(PropertyDef);
    Handle->SetInterpreter(Interpreter);
    return Handle;
}

/** 按参数类型查找构造函数句柄 */
FIrConstructorHandle* FIrTypeHandle::GetConstructor(const TArray<FIrTypeHandle*>& ParamTypes) const
{
    if (!TypeDef)
    {
        return nullptr;
    }

    /* 遍历所有构造函数，按参数数量匹配 */
    for (FIrConstructorDef* CtorDef : TypeDef->Constructors)
    {
        if (!CtorDef)
        {
            continue;
        }

        /* 参数数量不匹配则跳过 */
        if (CtorDef->Parameters.Num() != ParamTypes.Num())
        {
            continue;
        }

        /* 检查参数类型是否匹配（按类型ID比较） */
        bool bMatch = true;
        for (int32_t i = 0; i < ParamTypes.Num(); ++i)
        {
            FIrTypeHandle* ParamType = ParamTypes[i];
            if (!ParamType)
            {
                bMatch = false;
                break;
            }

            /* 参数类型匹配：比较类型ID或类型种类 */
            int32_t ParamTypeIndex = CtorDef->Parameters[i].ParameterTypeIndex;
            if (ParamTypeIndex >= 0)
            {
                /* 引用类型参数：比较类型ID */
                if (ParamType->GetTypeId() != ParamTypeIndex)
                {
                    bMatch = false;
                    break;
                }
            }
            else
            {
                /* 基本类型参数：比较类型种类 */
                if (ParamType->IsValueType())
                {
                    /* 简化匹配：基本类型暂不精确比较 */
                }
            }
        }

        if (bMatch)
        {
            FIrConstructorHandle* Handle = new FIrConstructorHandle(CtorDef);
            Handle->SetInterpreter(Interpreter);
            return Handle;
        }
    }

    return nullptr;
}

/** 动态创建实例 */
UIrObject* FIrTypeHandle::CreateInstance() const
{
    if (!TypeDef)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrTypeHandle::CreateInstance: 类型定义为空 "));
        return nullptr;
    }

    /* 确保类型已初始化 */
    TypeDef->Initialize();

    /* 抽象类型和接口不能实例化 */
    if (TypeDef->bIsAbstract || TypeDef->bIsInterface)
    {
        UE_LOG(LogTemp, Warning, TEXT("FIrTypeHandle::CreateInstance: 无法实例化抽象类型或接口: %s "), *TypeDef->Name);
        return nullptr;
    }

    /* 通过类型定义分配实例 */
    UIrObject* Instance = TypeDef->AllocateInstance();
    if (!Instance)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrTypeHandle::CreateInstance: 分配实例失败: %s "), *TypeDef->Name);
        return nullptr;
    }

    return Instance;
}

/** 继承判断 */
bool FIrTypeHandle::IsSubclassOf(FIrTypeHandle* Other) const
{
    if (!TypeDef || !Other || !Other->GetTypeDef())
    {
        return false;
    }
    return TypeDef->IsSubclassOf(Other->GetTypeDef());
}

/** 获取类型大小（字节） */
int32_t FIrTypeHandle::GetSize() const
{
    if (!TypeDef)
    {
        return 0;
    }
    return static_cast<int32_t>(TypeDef->Size);
}

/** 获取类型ID */
int32_t FIrTypeHandle::GetTypeId() const
{
    if (!TypeDef)
    {
        return -1;
    }
    return TypeDef->TypeId;
}

/** 获取底层类型定义指针 */
FIrTypeDef* FIrTypeHandle::GetTypeDef() const
{
    return TypeDef;
}

/** 设置解释器实例（用于方法调用） */
void FIrTypeHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

/** 构建字段句柄缓存 */
void FIrTypeHandle::BuildFieldCache() const
{
    if (bFieldCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrFieldHandle* Handle : CachedFieldHandles)
    {
        delete Handle;
    }
    CachedFieldHandles.Empty();

    /* 为每个字段定义创建句柄 */
    for (FIrFieldDef* FieldDef : TypeDef->Fields)
    {
        if (FieldDef)
        {
            CachedFieldHandles.Add(new FIrFieldHandle(FieldDef));
        }
    }

    bFieldCacheBuilt = true;
}

/** 构建方法句柄缓存 */
void FIrTypeHandle::BuildMethodCache() const
{
    if (bMethodCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrMethodHandle* Handle : CachedMethodHandles)
    {
        delete Handle;
    }
    CachedMethodHandles.Empty();

    /* 为每个方法定义创建句柄 */
    for (FIrMethodDef* MethodDef : TypeDef->Methods)
    {
        if (MethodDef)
        {
            FIrMethodHandle* Handle = new FIrMethodHandle(MethodDef);
            Handle->SetInterpreter(Interpreter);
            CachedMethodHandles.Add(Handle);
        }
    }

    bMethodCacheBuilt = true;
}

/** 构建接口句柄缓存 */
void FIrTypeHandle::BuildInterfaceCache() const
{
    if (bInterfaceCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrTypeHandle* Handle : CachedInterfaceHandles)
    {
        delete Handle;
    }
    CachedInterfaceHandles.Empty();

    /* 为每个接口创建类型句柄 */
    for (FIrTypeDef* Interface : TypeDef->Interfaces)
    {
        if (Interface)
        {
            FIrTypeHandle* Handle = new FIrTypeHandle(Interface);
            Handle->SetInterpreter(Interpreter);
            CachedInterfaceHandles.Add(Handle);
        }
    }

    bInterfaceCacheBuilt = true;
}

/** 构建事件句柄缓存 */
void FIrTypeHandle::BuildEventCache() const
{
    if (bEventCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrEventHandle* Handle : CachedEventHandles)
    {
        delete Handle;
    }
    CachedEventHandles.Empty();

    /* 为每个事件定义创建句柄 */
    for (FIrEventDef* EventDef : TypeDef->Events)
    {
        if (EventDef)
        {
            FIrEventHandle* Handle = new FIrEventHandle(EventDef);
            Handle->SetInterpreter(Interpreter);
            CachedEventHandles.Add(Handle);
        }
    }

    bEventCacheBuilt = true;
}

/** 构建属性句柄缓存 */
void FIrTypeHandle::BuildPropertyCache() const
{
    if (bPropertyCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrPropertyHandle* Handle : CachedPropertyHandles)
    {
        delete Handle;
    }
    CachedPropertyHandles.Empty();

    /* 为每个属性定义创建句柄 */
    for (FIrPropertyDef* PropertyDef : TypeDef->Properties)
    {
        if (PropertyDef)
        {
            FIrPropertyHandle* Handle = new FIrPropertyHandle(PropertyDef);
            Handle->SetInterpreter(Interpreter);
            CachedPropertyHandles.Add(Handle);
        }
    }

    bPropertyCacheBuilt = true;
}

/** 构建构造函数句柄缓存 */
void FIrTypeHandle::BuildConstructorCache() const
{
    if (bConstructorCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrConstructorHandle* Handle : CachedConstructorHandles)
    {
        delete Handle;
    }
    CachedConstructorHandles.Empty();

    /* 为每个构造函数定义创建句柄 */
    for (FIrConstructorDef* CtorDef : TypeDef->Constructors)
    {
        if (CtorDef)
        {
            FIrConstructorHandle* Handle = new FIrConstructorHandle(CtorDef);
            Handle->SetInterpreter(Interpreter);
            CachedConstructorHandles.Add(Handle);
        }
    }

    bConstructorCacheBuilt = true;
}

/** 构建特性句柄缓存 */
void FIrTypeHandle::BuildAttributeCache() const
{
    if (bAttributeCacheBuilt || !TypeDef)
    {
        return;
    }

    /* 清理旧缓存 */
    for (FIrAttributeHandle* Handle : CachedAttributeHandles)
    {
        delete Handle;
    }
    CachedAttributeHandles.Empty();

    /* 为类型上的每个特性定义创建句柄 */
    for (FIrAttributeDef* AttrDef : TypeDef->TypeAttributes)
    {
        if (AttrDef)
        {
            FIrAttributeHandle* Handle = new FIrAttributeHandle(AttrDef);
            Handle->SetInterpreter(Interpreter);
            CachedAttributeHandles.Add(Handle);
        }
    }

    bAttributeCacheBuilt = true;
}

/** 清理缓存 */
void FIrTypeHandle::ClearCache()
{
    for (FIrFieldHandle* Handle : CachedFieldHandles)
    {
        delete Handle;
    }
    CachedFieldHandles.Empty();
    bFieldCacheBuilt = false;

    for (FIrMethodHandle* Handle : CachedMethodHandles)
    {
        delete Handle;
    }
    CachedMethodHandles.Empty();
    bMethodCacheBuilt = false;

    for (FIrTypeHandle* Handle : CachedInterfaceHandles)
    {
        delete Handle;
    }
    CachedInterfaceHandles.Empty();
    bInterfaceCacheBuilt = false;

    for (FIrEventHandle* Handle : CachedEventHandles)
    {
        delete Handle;
    }
    CachedEventHandles.Empty();
    bEventCacheBuilt = false;

    for (FIrPropertyHandle* Handle : CachedPropertyHandles)
    {
        delete Handle;
    }
    CachedPropertyHandles.Empty();
    bPropertyCacheBuilt = false;

    for (FIrConstructorHandle* Handle : CachedConstructorHandles)
    {
        delete Handle;
    }
    CachedConstructorHandles.Empty();
    bConstructorCacheBuilt = false;

    for (FIrAttributeHandle* Handle : CachedAttributeHandles)
    {
        delete Handle;
    }
    CachedAttributeHandles.Empty();
    bAttributeCacheBuilt = false;

    if (CachedBaseType)
    {
        delete CachedBaseType;
        CachedBaseType = nullptr;
    }
}

// ============================================================
// FIrMethodHandle 实现
// ============================================================

/** 构造函数 */
FIrMethodHandle::FIrMethodHandle()
    : MethodDef(nullptr)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedReturnType(nullptr)
    , bParamCacheBuilt(false)
    , bAttributeCacheBuilt(false)
{
}

/** 带方法定义的构造函数 */
FIrMethodHandle::FIrMethodHandle(FIrMethodDef* InMethodDef)
    : MethodDef(InMethodDef)
    , Interpreter(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedReturnType(nullptr)
    , bParamCacheBuilt(false)
    , bAttributeCacheBuilt(false)
{
}

/** 析构函数 */
FIrMethodHandle::~FIrMethodHandle()
{
    if (CachedDeclaringType)
    {
        delete CachedDeclaringType;
        CachedDeclaringType = nullptr;
    }
    if (CachedReturnType)
    {
        delete CachedReturnType;
        CachedReturnType = nullptr;
    }
    for (FIrTypeHandle* Handle : CachedParamTypes)
    {
        delete Handle;
    }
    CachedParamTypes.Empty();

    for (FIrAttributeHandle* Handle : CachedAttributeHandles)
    {
        delete Handle;
    }
    CachedAttributeHandles.Empty();
}

/** 获取方法名 */
FString FIrMethodHandle::GetName() const
{
    if (!MethodDef)
    {
        return FString();
    }
    return MethodDef->Name;
}

/** 获取声明类型句柄 */
FIrTypeHandle* FIrMethodHandle::GetDeclaringType() const
{
    if (!MethodDef || !MethodDef->DeclaringType)
    {
        return nullptr;
    }

    if (!CachedDeclaringType || CachedDeclaringType->GetTypeDef() != MethodDef->DeclaringType)
    {
        if (CachedDeclaringType)
        {
            delete CachedDeclaringType;
        }
        CachedDeclaringType = new FIrTypeHandle(MethodDef->DeclaringType);
        CachedDeclaringType->SetInterpreter(Interpreter);
    }
    return CachedDeclaringType;
}

/** 获取返回类型句柄 */
FIrTypeHandle* FIrMethodHandle::GetReturnType() const
{
    if (!MethodDef)
    {
        return nullptr;
    }

    /* 返回类型为void时返回nullptr */
    if (MethodDef->ReturnType == EIrTypeKind::Void)
    {
        if (CachedReturnType)
        {
            delete CachedReturnType;
            CachedReturnType = nullptr;
        }
        return nullptr;
    }

    /* 对于基本类型，我们无法直接映射到FIrTypeDef，返回nullptr */
    /* 只有Class/ValueType/Enum等有对应的FIrTypeDef */
    if (!CachedReturnType)
    {
        /* 返回类型如果是引用类型或值类型，尝试从声明类型的元数据上下文中查找 */
        /* 目前基本类型无法映射到FIrTypeHandle，返回nullptr */
        CachedReturnType = nullptr;
    }
    return CachedReturnType;
}

/** 获取参数类型列表 */
TArray<FIrTypeHandle*> FIrMethodHandle::GetParameters() const
{
    if (!MethodDef)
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
        /* 对于基本类型，返回空句柄列表；对于有类型定义的参数，需要额外元数据支持 */
        /* 当前实现返回空列表，后续可通过扩展元数据来支持 */

        bParamCacheBuilt = true;
    }
    return CachedParamTypes;
}

/** 获取参数信息列表（包含名称、修饰符等详细信息） */
TArray<FIrParameterInfo> FIrMethodHandle::GetParameterInfos() const
{
    TArray<FIrParameterInfo> Result;
    if (!MethodDef)
    {
        return Result;
    }

    /* 为每个参数定义创建参数信息 */
    for (const FIrParameterDef& ParamDef : MethodDef->ParameterDefs)
    {
        Result.Emplace(&ParamDef);
    }
    return Result;
}

/** 获取方法上的所有特性句柄 */
TArray<FIrAttributeHandle*> FIrMethodHandle::GetCustomAttributes() const
{
    if (!MethodDef)
    {
        return TArray<FIrAttributeHandle*>();
    }

    if (!bAttributeCacheBuilt)
    {
        /* 清理旧缓存 */
        for (FIrAttributeHandle* Handle : CachedAttributeHandles)
        {
            delete Handle;
        }
        CachedAttributeHandles.Empty();

        /* 为方法上的每个特性定义创建句柄 */
        for (FIrAttributeDef* AttrDef : MethodDef->MethodAttributes)
        {
            if (AttrDef)
            {
                FIrAttributeHandle* Handle = new FIrAttributeHandle(AttrDef);
                Handle->SetInterpreter(Interpreter);
                CachedAttributeHandles.Add(Handle);
            }
        }

        bAttributeCacheBuilt = true;
    }
    return CachedAttributeHandles;
}

/** 动态调用方法 */
bool FIrMethodHandle::Invoke(void* Object, void** Args, int32_t ArgCount, void** RetValue) const
{
    if (!MethodDef)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrMethodHandle::Invoke: 方法定义为空 "));
        return false;
    }

    if (!Interpreter)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrMethodHandle::Invoke: 解释器为空，无法调用方法: %s "), *MethodDef->Name);
        return false;
    }

    /* 对于实例方法，Object不能为空 */
    if (!MethodDef->bIsStatic && !Object)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrMethodHandle::Invoke: 实例方法需要有效的对象指针: %s "), *MethodDef->Name);
        return false;
    }

    /* 对于实例方法，将this指针作为第一个参数传入 */
    void** FullArgs = nullptr;
    int32_t FullArgCount = ArgCount;

    if (!MethodDef->bIsStatic)
    {
        FullArgCount = ArgCount + 1;
        FullArgs = static_cast<void**>(FMemory::Alloc(FullArgCount * sizeof(void*)));
        FullArgs[0] = Object;
        if (ArgCount > 0 && Args)
        {
            FMemory::Memcpy(FullArgs + 1, Args, ArgCount * sizeof(void*));
        }
    }
    else
    {
        FullArgs = Args;
    }

    /* 通过解释器执行方法 */
    EIrExecResult Result = Interpreter->Execute(MethodDef, FullArgs, FullArgCount, RetValue);

    /* 释放临时分配的参数数组 */
    if (!MethodDef->bIsStatic && FullArgs)
    {
        FMemory::Free(FullArgs);
    }

    if (Result != EIrExecResult::Success)
    {
        UE_LOG(LogTemp, Error, TEXT("FIrMethodHandle::Invoke: 方法调用失败: %s, 结果: %d "), *MethodDef->Name, static_cast<int32>(Result));
        return false;
    }

    return true;
}

/** 是否静态方法 */
bool FIrMethodHandle::IsStatic() const
{
    if (!MethodDef)
    {
        return false;
    }
    return MethodDef->bIsStatic;
}

/** 是否虚方法 */
bool FIrMethodHandle::IsVirtual() const
{
    if (!MethodDef)
    {
        return false;
    }
    return MethodDef->bIsVirtual;
}

/** 是否抽象方法 */
bool FIrMethodHandle::IsAbstract() const
{
    if (!MethodDef)
    {
        return false;
    }
    /* 抽象方法：虚方法且没有IR代码（非热更新方法） */
    return MethodDef->bIsVirtual && !MethodDef->bIsHotUpdate && MethodDef->IrCode == nullptr;
}

/** 获取方法ID */
int32_t FIrMethodHandle::GetMethodId() const
{
    if (!MethodDef)
    {
        return -1;
    }
    /* 使用方法定义指针的低32位作为ID（简化实现） */
    return static_cast<int32_t>(reinterpret_cast<intptr_t>(MethodDef) & 0x7FFFFFFF);
}

/** 获取底层方法定义指针 */
FIrMethodDef* FIrMethodHandle::GetMethodDef() const
{
    return MethodDef;
}

/** 获取方法标志 */
EIrMethodFlags FIrMethodHandle::GetMethodFlags() const
{
    if (!MethodDef)
    {
        return EIrMethodFlags::None;
    }

    EIrMethodFlags Flags = EIrMethodFlags::None;
    if (MethodDef->bIsStatic)
    {
        Flags = Flags | EIrMethodFlags::Static;
    }
    if (MethodDef->bIsVirtual)
    {
        Flags = Flags | EIrMethodFlags::Virtual;
    }
    if (IsAbstract())
    {
        Flags = Flags | EIrMethodFlags::Abstract;
    }

    /* 从方法Flags字段解析访问级别 */
    if (MethodDef->Flags & 0x0006)
    {
        Flags = Flags | EIrMethodFlags::Public;
    }
    else if (MethodDef->Flags & 0x0001)
    {
        Flags = Flags | EIrMethodFlags::Private;
    }
    else if (MethodDef->Flags & 0x0003)
    {
        Flags = Flags | EIrMethodFlags::Protected;
    }

    return Flags;
}

/** 设置解释器实例 */
void FIrMethodHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

// ============================================================
// FIrFieldHandle 实现
// ============================================================

/** 构造函数 */
FIrFieldHandle::FIrFieldHandle()
    : FieldDef(nullptr)
    , CachedDeclaringType(nullptr)
    , CachedFieldType(nullptr)
    , bAttributeCacheBuilt(false)
{
}

/** 带字段定义的构造函数 */
FIrFieldHandle::FIrFieldHandle(FIrFieldDef* InFieldDef)
    : FieldDef(InFieldDef)
    , CachedDeclaringType(nullptr)
    , CachedFieldType(nullptr)
    , bAttributeCacheBuilt(false)
{
}

/** 析构函数 */
FIrFieldHandle::~FIrFieldHandle()
{
    if (CachedDeclaringType)
    {
        delete CachedDeclaringType;
        CachedDeclaringType = nullptr;
    }
    if (CachedFieldType)
    {
        delete CachedFieldType;
        CachedFieldType = nullptr;
    }
    for (FIrAttributeHandle* Handle : CachedAttributeHandles)
    {
        delete Handle;
    }
    CachedAttributeHandles.Empty();
}

/** 获取字段名 */
FString FIrFieldHandle::GetName() const
{
    if (!FieldDef)
    {
        return FString();
    }
    return FieldDef->Name;
}

/** 获取声明类型句柄 */
FIrTypeHandle* FIrFieldHandle::GetDeclaringType() const
{
    if (!FieldDef || !FieldDef->DeclaringType)
    {
        return nullptr;
    }

    if (!CachedDeclaringType || CachedDeclaringType->GetTypeDef() != FieldDef->DeclaringType)
    {
        if (CachedDeclaringType)
        {
            delete CachedDeclaringType;
        }
        CachedDeclaringType = new FIrTypeHandle(FieldDef->DeclaringType);
    }
    return CachedDeclaringType;
}

/** 获取字段类型句柄 */
FIrTypeHandle* FIrFieldHandle::GetFieldType() const
{
    if (!FieldDef)
    {
        return nullptr;
    }

    /* 字段类型通过FieldTypeIndex引用元数据上下文中的类型定义 */
    /* 需要通过声明类型的元数据上下文查找 */
    if (!CachedFieldType && FieldDef->DeclaringType)
    {
        /* 尝试从元数据上下文中按索引查找类型定义 */
        /* FieldTypeIndex < 0 表示基本类型，无法映射到FIrTypeHandle */
        if (FieldDef->FieldTypeIndex >= 0)
        {
            /* 暂时返回nullptr，后续通过ReflectionMetadataGenerator提供完整映射 */
            CachedFieldType = nullptr;
        }
    }
    return CachedFieldType;
}

/** 读取字段值 */
bool FIrFieldHandle::GetValue(void* Object, void* OutValue) const
{
    if (!FieldDef || !OutValue)
    {
        return false;
    }

    /* 计算字段数据地址 */
    uint8* FieldPtr = nullptr;

    if (FieldDef->bIsStatic)
    {
        /* 静态字段：从类型定义的StaticFields读取 */
        if (!FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields)
        {
            UE_LOG(LogTemp, Warning, TEXT("FIrFieldHandle::GetValue: 静态字段存储未初始化: %s "), *FieldDef->Name);
            return false;
        }
        FieldPtr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    }
    else
    {
        /* 实例字段：从对象实例数据读取 */
        if (!Object)
        {
            UE_LOG(LogTemp, Warning, TEXT("FIrFieldHandle::GetValue: 实例字段需要有效的对象指针: %s "), *FieldDef->Name);
            return false;
        }
        UIrObject* IrObject = static_cast<UIrObject*>(Object);
        FieldPtr = IrObject->FieldsData + FieldDef->Offset;
    }

    /* 拷贝字段值（按指针大小拷贝，调用者需根据类型信息正确解释） */
    FMemory::Memcpy(OutValue, FieldPtr, sizeof(void*));
    return true;
}

/** 设置字段值 */
bool FIrFieldHandle::SetValue(void* Object, void* Value) const
{
    if (!FieldDef || !Value)
    {
        return false;
    }

    /* 计算字段数据地址 */
    uint8* FieldPtr = nullptr;

    if (FieldDef->bIsStatic)
    {
        /* 静态字段 */
        if (!FieldDef->DeclaringType || !FieldDef->DeclaringType->StaticFields)
        {
            UE_LOG(LogTemp, Warning, TEXT("FIrFieldHandle::SetValue: 静态字段存储未初始化: %s "), *FieldDef->Name);
            return false;
        }
        FieldPtr = FieldDef->DeclaringType->StaticFields + FieldDef->Offset;
    }
    else
    {
        /* 实例字段 */
        if (!Object)
        {
            UE_LOG(LogTemp, Warning, TEXT("FIrFieldHandle::SetValue: 实例字段需要有效的对象指针: %s "), *FieldDef->Name);
            return false;
        }
        UIrObject* IrObject = static_cast<UIrObject*>(Object);
        FieldPtr = IrObject->FieldsData + FieldDef->Offset;
    }

    /* 拷贝值到字段 */
    FMemory::Memcpy(FieldPtr, Value, sizeof(void*));
    return true;
}

/** 获取字段偏移（字节） */
int32_t FIrFieldHandle::GetOffset() const
{
    if (!FieldDef)
    {
        return -1;
    }
    return FieldDef->Offset;
}

/** 是否静态字段 */
bool FIrFieldHandle::IsStatic() const
{
    if (!FieldDef)
    {
        return false;
    }
    return FieldDef->bIsStatic;
}

/** 是否常量字段 */
bool FIrFieldHandle::IsLiteral() const
{
    if (!FieldDef)
    {
        return false;
    }
    /* 检查字段Flags中的Literal标志（0x0040 = FIELD_ATTRIBUTE_LITERAL） */
    return (FieldDef->Flags & 0x0040) != 0;
}

/** 获取字段标志 */
EIrFieldFlags FIrFieldHandle::GetFieldFlags() const
{
    if (!FieldDef)
    {
        return EIrFieldFlags::None;
    }

    EIrFieldFlags Flags = EIrFieldFlags::None;
    if (FieldDef->bIsStatic)
    {
        Flags = Flags | EIrFieldFlags::Static;
    }
    if (IsLiteral())
    {
        Flags = Flags | EIrFieldFlags::Literal;
    }

    /* 从字段Flags解析访问级别 */
    if (FieldDef->Flags & 0x0006)
    {
        Flags = Flags | EIrFieldFlags::Public;
    }
    else if (FieldDef->Flags & 0x0001)
    {
        Flags = Flags | EIrFieldFlags::Private;
    }
    else if (FieldDef->Flags & 0x0003)
    {
        Flags = Flags | EIrFieldFlags::Protected;
    }

    return Flags;
}

/** 获取字段上的所有特性句柄 */
TArray<FIrAttributeHandle*> FIrFieldHandle::GetCustomAttributes() const
{
    if (!FieldDef)
    {
        return TArray<FIrAttributeHandle*>();
    }

    if (!bAttributeCacheBuilt)
    {
        /* 清理旧缓存 */
        for (FIrAttributeHandle* Handle : CachedAttributeHandles)
        {
            delete Handle;
        }
        CachedAttributeHandles.Empty();

        /* 为字段上的每个特性定义创建句柄 */
        for (FIrAttributeDef* AttrDef : FieldDef->FieldAttributes)
        {
            if (AttrDef)
            {
                FIrAttributeHandle* Handle = new FIrAttributeHandle(AttrDef);
                CachedAttributeHandles.Add(Handle);
            }
        }

        bAttributeCacheBuilt = true;
    }
    return CachedAttributeHandles;
}

/** 获取底层字段定义指针 */
FIrFieldDef* FIrFieldHandle::GetFieldDef() const
{
    return FieldDef;
}

// ============================================================
// FIrAssemblyHandle 实现
// ============================================================

/** 构造函数 */
FIrAssemblyHandle::FIrAssemblyHandle()
    : MetadataContext(nullptr)
    , Interpreter(nullptr)
    , CachedEntryPoint(nullptr)
    , bTypeCacheBuilt(false)
{
}

/** 带模块名的构造函数 */
FIrAssemblyHandle::FIrAssemblyHandle(const FString& InModuleName)
    : ModuleName(InModuleName)
    , MetadataContext(nullptr)
    , Interpreter(nullptr)
    , CachedEntryPoint(nullptr)
    , bTypeCacheBuilt(false)
{
}

/** 析构函数 */
FIrAssemblyHandle::~FIrAssemblyHandle()
{
    for (auto& Pair : CachedTypeHandles)
    {
        delete Pair.Value;
    }
    CachedTypeHandles.Empty();

    if (CachedEntryPoint)
    {
        delete CachedEntryPoint;
        CachedEntryPoint = nullptr;
    }

    TypeDefs.Empty();
}

/** 获取程序集名 */
FString FIrAssemblyHandle::GetName() const
{
    return ModuleName;
}

/** 获取所有类型句柄 */
TArray<FIrTypeHandle*> FIrAssemblyHandle::GetTypes() const
{
    if (!bTypeCacheBuilt)
    {
        /* 清理旧缓存 */
        for (auto& Pair : CachedTypeHandles)
        {
            delete Pair.Value;
        }
        CachedTypeHandles.Empty();

        /* 为每个类型定义创建句柄 */
        for (FIrTypeDef* TypeDef : TypeDefs)
        {
            if (TypeDef)
            {
                FIrTypeHandle* Handle = new FIrTypeHandle(TypeDef);
                Handle->SetInterpreter(Interpreter);
                CachedTypeHandles.Add(TypeDef->Name, Handle);
            }
        }

        bTypeCacheBuilt = true;
    }

    TArray<FIrTypeHandle*> Result;
    CachedTypeHandles.GenerateValueArray(Result);
    return Result;
}

/** 按名查找类型句柄 */
FIrTypeHandle* FIrAssemblyHandle::GetType(const FString& TypeName) const
{
    /* 确保缓存已构建 */
    if (!bTypeCacheBuilt)
    {
        const_cast<FIrAssemblyHandle*>(this)->GetTypes();
    }

    FIrTypeHandle** Found = CachedTypeHandles.Find(TypeName);
    if (Found)
    {
        return *Found;
    }
    return nullptr;
}

/** 获取入口方法句柄 */
FIrMethodHandle* FIrAssemblyHandle::GetEntryPoint() const
{
    if (CachedEntryPoint)
    {
        return CachedEntryPoint;
    }

    /* 查找名为Main的静态方法作为入口点 */
    for (FIrTypeDef* TypeDef : TypeDefs)
    {
        if (!TypeDef)
        {
            continue;
        }
        FIrMethodDef* MainMethod = TypeDef->FindMethod(TEXT("Main"));
        if (MainMethod && MainMethod->bIsStatic)
        {
            CachedEntryPoint = new FIrMethodHandle(MainMethod);
            CachedEntryPoint->SetInterpreter(Interpreter);
            return CachedEntryPoint;
        }
    }

    return nullptr;
}

/** 获取模块名 */
FString FIrAssemblyHandle::GetModuleName() const
{
    return ModuleName;
}

/** 设置元数据上下文 */
void FIrAssemblyHandle::SetMetadataContext(FIrMetadataContext* InContext)
{
    MetadataContext = InContext;
}

/** 设置解释器实例 */
void FIrAssemblyHandle::SetInterpreter(FIrInterpreter* InInterpreter)
{
    Interpreter = InInterpreter;
}

/** 添加类型定义到程序集 */
void FIrAssemblyHandle::AddTypeDef(FIrTypeDef* TypeDef)
{
    if (!TypeDef)
    {
        return;
    }

    /* 检查是否已存在 */
    if (!TypeDefs.Contains(TypeDef))
    {
        TypeDefs.Add(TypeDef);
        /* 标记缓存需要重建 */
        bTypeCacheBuilt = false;
    }
}
