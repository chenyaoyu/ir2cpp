#include "TypeSystem/RuntimeType.h"
#include "TypeSystem/VTable.h"
#include "TypeSystem/Inheritance.h"
#include "Metadata/MetadataTypes.h"
#include "HAL/PlatformMemory.h"

FIrRuntimeType::FIrRuntimeType() = default;

FIrRuntimeType::~FIrRuntimeType() = default;

void FIrRuntimeType::InitializeType(FIrTypeDef* Type)
{
    if (!Type)
    {
        return;
    }

    /* 已初始化则跳过 */
    if (Type->bIsInitialized)
    {
        return;
    }

    /* 参考 Il2CppClass::Init 的懒加载流程：
     * 1. 计算字段布局
     * 2. 计算实例大小
     * 3. 构建虚函数表
     * 4. 分配静态字段存储
     * 5. 标记为已初始化 */

    /* 计算字段布局 */
    CalculateFieldLayout(Type);

    /* 计算实例大小 */
    CalculateInstanceSize(Type);

    /* 构建虚函数表 */
    BuildVTable(Type);

    /* 分配静态字段存储 */
    int32_t StaticFieldCount = 0;
    for (FIrFieldDef* Field : Type->Fields)
    {
        if (Field && Field->bIsStatic)
        {
            ++StaticFieldCount;
        }
    }

    if (StaticFieldCount > 0 && !Type->StaticFields)
    {
        /* 为静态字段分配内存，按指针大小对齐 */
        int32_t StaticSize = StaticFieldCount * sizeof(void*);
        Type->StaticFields = static_cast<uint8*>(FMemory::Malloc(StaticSize, sizeof(void*)));
        FMemory::Memzero(Type->StaticFields, StaticSize);
    }

    /* 标记为已初始化 */
    Type->bIsInitialized = true;
}

void FIrRuntimeType::EnsureInitialized(FIrTypeDef* Type)
{
    if (!Type)
    {
        return;
    }

    if (!Type->bIsInitialized)
    {
        InitializeType(Type);
    }
}

int32_t FIrRuntimeType::CalculateInstanceSize(FIrTypeDef* Type)
{
    if (!Type)
    {
        return 0;
    }

    /* 如果已有缓存的大小，直接返回 */
    if (Type->Size > 0)
    {
        return Type->Size;
    }

    /* 计算字段总大小 */
    int32_t FieldTotalSize = 0;

    for (FIrFieldDef* Field : Type->Fields)
    {
        if (!Field || Field->bIsStatic)
        {
            continue;
        }

        /* 根据字段类型计算大小 */
        int32_t FieldSize = 0;
        switch (Field->FieldTypeIndex)
        {
        case 0: /* Void */
            FieldSize = 0;
            break;
        default:
            /* 简化处理：默认按指针大小对齐 */
            FieldSize = sizeof(void*);
            break;
        }

        /* 对齐字段偏移 */
        int32_t Alignment = sizeof(void*);
        FieldTotalSize = Align(FieldTotalSize + FieldSize, Alignment);
    }

    /* 实例大小 = UIrObject 头部 + 字段数据 */
    int32_t InstanceSize = sizeof(UIrObject) + FieldTotalSize;

    /* 对齐到指针大小 */
    InstanceSize = Align(InstanceSize, sizeof(void*));

    /* 缓存到类型定义 */
    Type->Size = InstanceSize;

    return InstanceSize;
}

void FIrRuntimeType::CalculateFieldLayout(FIrTypeDef* Type)
{
    if (!Type)
    {
        return;
    }

    /* 字段布局从 UIrObject 头部之后开始 */
    int32_t CurrentOffset = 0;

    for (FIrFieldDef* Field : Type->Fields)
    {
        if (!Field)
        {
            continue;
        }

        /* 跳过静态字段（存储在 StaticFields 中） */
        if (Field->bIsStatic)
        {
            Field->Offset = -1; /* 静态字段使用 -1 标记 */
            continue;
        }

        /* 如果字段已有有效偏移，跳过 */
        if (Field->Offset >= 0)
        {
            CurrentOffset = FMath::Max(CurrentOffset, Field->Offset + sizeof(void*));
            continue;
        }

        /* 根据字段类型计算大小和对齐要求 */
        int32_t FieldSize = sizeof(void*); /* 默认指针大小 */
        int32_t FieldAlignment = sizeof(void*);

        /* 对齐当前偏移 */
        CurrentOffset = Align(CurrentOffset, FieldAlignment);

        /* 设置字段偏移 */
        Field->Offset = CurrentOffset;

        /* 推进偏移 */
        CurrentOffset += FieldSize;
    }
}

void FIrRuntimeType::BuildVTable(FIrTypeDef* Type)
{
    if (!Type)
    {
        return;
    }

    /* 使用 VTableManager 构建虚函数表 */
    FIrVTableManager VTableMgr;
    VTableMgr.BuildVTable(Type);
}

FIrMethodDef* FIrRuntimeType::FindMethod(FIrTypeDef* Type, const FString& MethodName)
{
    if (!Type)
    {
        return nullptr;
    }

    /* 先在当前类型中查找 */
    FIrMethodDef* Found = Type->FindMethod(MethodName);
    if (Found)
    {
        return Found;
    }

    /* 在继承链中查找 */
    FIrTypeDef* Current = Type->Parent;
    while (Current)
    {
        Found = Current->FindMethod(MethodName);
        if (Found)
        {
            return Found;
        }
        Current = Current->Parent;
    }

    return nullptr;
}

bool FIrRuntimeType::IsSubclassOf(FIrTypeDef* Type, const FIrTypeDef* Other)
{
    if (!Type || !Other)
    {
        return false;
    }

    /* 自身比较 */
    if (Type == Other)
    {
        return true;
    }

    /* 沿继承链向上查找 */
    FIrTypeDef* Current = Type->Parent;
    while (Current)
    {
        if (Current == Other)
        {
            return true;
        }
        Current = Current->Parent;
    }

    return false;
}

bool FIrRuntimeType::IsAssignableTo(FIrTypeDef* Type, const FIrTypeDef* Target)
{
    if (!Type || !Target)
    {
        return false;
    }

    /* 类型相同则可赋值 */
    if (Type == Target)
    {
        return true;
    }

    /* 如果 Type 是 Target 的子类，则可赋值 */
    if (IsSubclassOf(Type, Target))
    {
        return true;
    }

    /* 接口赋值检查 */
    if (Target->bIsInterface)
    {
        /* 检查 Type 是否实现了 Target 接口 */
        for (FIrTypeDef* Interface : Type->Interfaces)
        {
            if (Interface == Target)
            {
                return true;
            }
        }

        /* 沿继承链检查接口实现 */
        FIrTypeDef* Current = Type->Parent;
        while (Current)
        {
            for (FIrTypeDef* Interface : Current->Interfaces)
            {
                if (Interface == Target)
                {
                    return true;
                }
            }
            Current = Current->Parent;
        }
    }

    return false;
}

// ============================================================
// FIrTypeDef 成员方法实现（反射扩展）
// ============================================================

/** 析构函数：释放拥有的字段、方法、事件、属性、构造函数、特性定义指针
 *  Phase 7 架构师审查 P0 修复：原实现无析构函数，TArray 只销毁容器不释放元素指针
 *  导致 FIrFieldDef/FIrMethodDef 等定义在类型注销时内存泄漏
 *  注意：Parent 和 Interfaces 中的 FIrTypeDef* 指针不在此释放，由 TypeRegistry 统一管理 */
FIrTypeDef::~FIrTypeDef()
{
    /* 释放字段定义指针 */
    for (FIrFieldDef* FieldDef : Fields)
    {
        if (FieldDef)
        {
            delete FieldDef;
        }
    }
    Fields.Empty();

    /* 释放方法定义指针 */
    for (FIrMethodDef* MethodDef : Methods)
    {
        if (MethodDef)
        {
            delete MethodDef;
        }
    }
    Methods.Empty();

    /* 释放事件定义指针 */
    for (FIrEventDef* EventDef : Events)
    {
        if (EventDef)
        {
            delete EventDef;
        }
    }
    Events.Empty();

    /* 释放属性定义指针 */
    for (FIrPropertyDef* PropertyDef : Properties)
    {
        if (PropertyDef)
        {
            delete PropertyDef;
        }
    }
    Properties.Empty();

    /* 释放构造函数定义指针 */
    for (FIrConstructorDef* ConstructorDef : Constructors)
    {
        if (ConstructorDef)
        {
            delete ConstructorDef;
        }
    }
    Constructors.Empty();

    /* 释放类型特性定义指针 */
    for (FIrAttributeDef* AttributeDef : TypeAttributes)
    {
        if (AttributeDef)
        {
            delete AttributeDef;
        }
    }
    TypeAttributes.Empty();

    /* 注意：Parent 和 Interfaces 中的 FIrTypeDef* 指针不在此释放
     *  这些是其他类型的引用，由 TypeRegistry 统一管理生命周期
     *  在此处释放会导致双重释放或悬空指针 */

    /* 释放静态字段存储 */
    if (StaticFields)
    {
        FMemory::Free(StaticFields);
        StaticFields = nullptr;
    }

    /* VTable.Slots 中的 Method 指针已在 Methods 释放时处理，此处只需清空容器 */
    VTable.Slots.Empty();
    VTable.EntryMap.Empty();
}

/** 查找事件（按名称） */
FIrEventDef* FIrTypeDef::FindEvent(const FString& EventName) const
{
    /* 遍历当前类型的事件列表查找匹配名称 */
    for (FIrEventDef* EventDef : Events)
    {
        if (EventDef && EventDef->Name == EventName)
        {
            return EventDef;
        }
    }

    /* 沿继承链向上查找 */
    FIrTypeDef* Current = Parent;
    while (Current)
    {
        for (FIrEventDef* EventDef : Current->Events)
        {
            if (EventDef && EventDef->Name == EventName)
            {
                return EventDef;
            }
        }
        Current = Current->Parent;
    }

    return nullptr;
}

/** 查找属性（按名称） */
FIrPropertyDef* FIrTypeDef::FindProperty(const FString& PropertyName) const
{
    /* 遍历当前类型的属性列表查找匹配名称 */
    for (FIrPropertyDef* PropertyDef : Properties)
    {
        if (PropertyDef && PropertyDef->Name == PropertyName)
        {
            return PropertyDef;
        }
    }

    /* 沿继承链向上查找 */
    FIrTypeDef* Current = Parent;
    while (Current)
    {
        for (FIrPropertyDef* PropertyDef : Current->Properties)
        {
            if (PropertyDef && PropertyDef->Name == PropertyName)
            {
                return PropertyDef;
            }
        }
        Current = Current->Parent;
    }

    return nullptr;
}

/** 查找构造函数（按参数数量） */
FIrConstructorDef* FIrTypeDef::FindConstructor(int32_t ParamCount) const
{
    /* 遍历当前类型的构造函数列表查找参数数量匹配的构造函数 */
    for (FIrConstructorDef* CtorDef : Constructors)
    {
        if (CtorDef && CtorDef->Parameters.Num() == ParamCount)
        {
            return CtorDef;
        }
    }

    return nullptr;
}
