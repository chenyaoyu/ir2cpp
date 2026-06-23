#include "IrTypeRegistry.h"
#include "IrDeserializer.h"
#include "IrRuntimeTypes.h"
#include "IrRuntimeOpcodes.h"

/** 方法定义标志位：静态方法 */
static constexpr uint16_t METHOD_FLAG_STATIC = 0x0010;
/** 方法定义标志位：虚方法 */
static constexpr uint16_t METHOD_FLAG_VIRTUAL = 0x0040;
/** 方法定义标志位：纯虚方法（抽象） */
static constexpr uint16_t METHOD_FLAG_ABSTRACT = 0x0080;

/** 字段定义标志位：静态字段 */
static constexpr uint32_t FIELD_FLAG_STATIC = 0x0010;
/** 字段定义标志位：常量字段 */
static constexpr uint32_t FIELD_FLAG_LITERAL = 0x0040;

/**
 * 构造函数
 */
FIrTypeRegistry::FIrTypeRegistry()
{
}

/**
 * 析构函数
 */
FIrTypeRegistry::~FIrTypeRegistry()
{
    Reset();
}

/**
 * 从反序列化数据注册所有类型、方法和字段
 * @param Deserializer IR 反序列化器
 * @return true 表示注册成功
 */
bool FIrTypeRegistry::RegisterFromDeserializer(FIrDeserializer& Deserializer)
{
    Errors.Reset();

    int32_t TypeCount = Deserializer.GetTypeDefCount();
    int32_t MethodCount = Deserializer.GetMethodDefCount();
    int32_t FieldCount = Deserializer.GetFieldDefCount();

    /* 第 1 步：调整数组大小 */
    TypeInfos.SetNum(TypeCount);
    MethodInfos.SetNum(MethodCount);
    FieldInfos.SetNum(FieldCount);

    /* 第 2 步：注册所有类型定义 */
    for (int32_t i = 0; i < TypeCount; ++i)
    {
        if (!RegisterTypeDef(i, Deserializer))
        {
            Errors.Add(FString::Printf(TEXT("注册类型定义 %d 失败 "), i));
            return false;
        }
    }

    /* 第 3 步：注册所有方法定义 */
    for (int32_t i = 0; i < MethodCount; ++i)
    {
        if (!RegisterMethodDef(i, Deserializer))
        {
            Errors.Add(FString::Printf(TEXT("注册方法定义 %d 失败 "), i));
            return false;
        }
    }

    /* 第 4 步：注册所有字段定义 */
    for (int32_t i = 0; i < FieldCount; ++i)
    {
        if (!RegisterFieldDef(i, Deserializer))
        {
            Errors.Add(FString::Printf(TEXT("注册字段定义 %d 失败 "), i));
            return false;
        }
    }

    /* 第 5 步：构建名称映射 */
    TypeNameMap.Reset();
    for (int32_t i = 0; i < TypeInfos.Num(); ++i)
    {
        const FString& Name = TypeInfos[i].TypeName;
        if (!Name.IsEmpty())
        {
            TypeNameMap.Add(Name, i);
        }
    }

    MethodNameMap.Reset();
    for (int32_t i = 0; i < MethodInfos.Num(); ++i)
    {
        const FString& Name = MethodInfos[i].MethodName;
        if (!Name.IsEmpty())
        {
            MethodNameMap.Add(Name, i);
        }
    }

    /* 第 6 步：构建虚函数表 */
    if (!BuildVTables())
    {
        Errors.Add(TEXT("构建虚函数表失败 "));
        return false;
    }

    /* 第 7 步：初始化静态字段存储区 */
    InitStaticFields();

    return true;
}

/**
 * 清空注册表
 */
void FIrTypeRegistry::Reset()
{
    TypeInfos.Empty();
    MethodInfos.Empty();
    FieldInfos.Empty();
    TypeNameMap.Reset();
    MethodNameMap.Reset();
    Errors.Empty();
}

/**
 * 通过索引获取运行时类型信息
 * @param TypeIndex 类型索引
 * @return 运行时类型信息指针，越界返回 nullptr
 */
const FIrRuntimeTypeInfo* FIrTypeRegistry::GetTypeInfo(int32_t TypeIndex) const
{
    if (TypeIndex < 0 || TypeIndex >= TypeInfos.Num())
    {
        return nullptr;
    }
    return &TypeInfos[TypeIndex];
}

/**
 * 通过类型名获取运行时类型信息
 * @param TypeName 类型名
 * @return 运行时类型信息指针，未找到返回 nullptr
 */
const FIrRuntimeTypeInfo* FIrTypeRegistry::FindTypeInfoByName(const FString& TypeName) const
{
    const int32_t* IndexPtr = TypeNameMap.Find(TypeName);
    if (IndexPtr == nullptr)
    {
        return nullptr;
    }
    return GetTypeInfo(*IndexPtr);
}

/**
 * 通过索引获取运行时方法信息
 * @param MethodIndex 方法索引
 * @return 运行时方法信息指针，越界返回 nullptr
 */
const FIrRuntimeMethodInfo* FIrTypeRegistry::GetMethodInfo(int32_t MethodIndex) const
{
    if (MethodIndex < 0 || MethodIndex >= MethodInfos.Num())
    {
        return nullptr;
    }
    return &MethodInfos[MethodIndex];
}

/**
 * 通过方法名获取运行时方法信息
 * @param MethodName 方法名
 * @return 运行时方法信息指针，未找到返回 nullptr
 */
const FIrRuntimeMethodInfo* FIrTypeRegistry::FindMethodInfoByName(const FString& MethodName) const
{
    const int32_t* IndexPtr = MethodNameMap.Find(MethodName);
    if (IndexPtr == nullptr)
    {
        return nullptr;
    }
    return GetMethodInfo(*IndexPtr);
}

/**
 * 通过索引获取运行时字段信息
 * @param FieldIndex 字段索引
 * @return 运行时字段信息指针，越界返回 nullptr
 */
const FIrRuntimeFieldInfo* FIrTypeRegistry::GetFieldInfo(int32_t FieldIndex) const
{
    if (FieldIndex < 0 || FieldIndex >= FieldInfos.Num())
    {
        return nullptr;
    }
    return &FieldInfos[FieldIndex];
}

/**
 * 获取类型定义数量
 */
int32_t FIrTypeRegistry::GetTypeDefCount() const
{
    return TypeInfos.Num();
}

/**
 * 获取方法定义数量
 */
int32_t FIrTypeRegistry::GetMethodDefCount() const
{
    return MethodInfos.Num();
}

/**
 * 获取字段定义数量
 */
int32_t FIrTypeRegistry::GetFieldDefCount() const
{
    return FieldInfos.Num();
}

/**
 * 获取所有运行时类型信息
 */
const TArray<FIrRuntimeTypeInfo>& FIrTypeRegistry::GetAllTypeInfos() const
{
    return TypeInfos;
}

/**
 * 获取所有运行时方法信息
 */
const TArray<FIrRuntimeMethodInfo>& FIrTypeRegistry::GetAllMethodInfos() const
{
    return MethodInfos;
}

/**
 * 获取所有运行时字段信息
 */
const TArray<FIrRuntimeFieldInfo>& FIrTypeRegistry::GetAllFieldInfos() const
{
    return FieldInfos;
}

/**
 * 解析虚调用目标
 * @param TypeIndex 类型索引
 * @param SlotIndex 虚方法槽位
 * @return 实际实现的方法索引，无效时返回 INDEX_NONE
 */
int32_t FIrTypeRegistry::ResolveVirtualCall(int32_t TypeIndex, int32_t SlotIndex) const
{
    if (TypeIndex < 0 || TypeIndex >= TypeInfos.Num())
    {
        return INDEX_NONE;
    }

    const FIrRuntimeTypeInfo& TypeInfo = TypeInfos[TypeIndex];
    if (SlotIndex < 0 || SlotIndex >= TypeInfo.VTable.Num())
    {
        return INDEX_NONE;
    }

    return TypeInfo.VTable[SlotIndex];
}

/**
 * 获取注册错误信息
 */
const TArray<FString>& FIrTypeRegistry::GetErrors() const
{
    return Errors;
}

/**
 * 注册单个类型定义
 * @param Index 类型定义索引
 * @param Deserializer IR 反序列化器
 * @return true 表示注册成功
 */
bool FIrTypeRegistry::RegisterTypeDef(int32_t Index, FIrDeserializer& Deserializer)
{
    FIrpSerializedTypeDef SerializedTypeDef;
    if (!Deserializer.GetSerializedTypeDef(Index, SerializedTypeDef))
    {
        Errors.Add(FString::Printf(TEXT("获取序列化类型定义 %d 失败 "), Index));
        return false;
    }

    FIrRuntimeTypeInfo& TypeInfo = TypeInfos[Index];

    /* 设置类型定义索引 */
    TypeInfo.TypeDefIndex = Index;

    /* 解析类型名和命名空间 */
    TypeInfo.TypeName = Deserializer.GetString(SerializedTypeDef.NameStringRef);
    TypeInfo.Namespace = Deserializer.GetString(SerializedTypeDef.NamespaceStringRef);

    /* 设置父类型索引 */
    TypeInfo.ParentTypeIndex = SerializedTypeDef.ParentTypeIndex;

    /* 设置实例大小和对齐要求 */
    TypeInfo.InstanceSize = SerializedTypeDef.InstanceSize;
    TypeInfo.Alignment = SerializedTypeDef.Alignment;

    /* 设置类型标志 */
    TypeInfo.bIsValueType = (SerializedTypeDef.bIsValueType != 0);
    TypeInfo.bIsAbstract = (SerializedTypeDef.bIsAbstract != 0);
    TypeInfo.bIsInterface = (SerializedTypeDef.bIsInterface != 0);
    TypeInfo.bIsEnum = (SerializedTypeDef.bIsEnum != 0);
    TypeInfo.bIsDelegate = (SerializedTypeDef.bIsDelegate != 0);

    /* 设置虚方法数量 */
    TypeInfo.VirtualMethodCount = SerializedTypeDef.VirtualMethodCount;

    /* 分配字段偏移量数组（大小等于该类型的字段数量） */
    TypeInfo.FieldOffsets.SetNum(SerializedTypeDef.FieldCount);

    /* 初始化为未初始化状态 */
    TypeInfo.bInitialized = false;

    return true;
}

/**
 * 注册单个方法定义
 * @param Index 方法定义索引
 * @param Deserializer IR 反序列化器
 * @return true 表示注册成功
 */
bool FIrTypeRegistry::RegisterMethodDef(int32_t Index, FIrDeserializer& Deserializer)
{
    FIrpSerializedMethodDef SerializedMethodDef;
    if (!Deserializer.GetSerializedMethodDef(Index, SerializedMethodDef))
    {
        Errors.Add(FString::Printf(TEXT("获取序列化方法定义 %d 失败 "), Index));
        return false;
    }

    FIrRuntimeMethodInfo& MethodInfo = MethodInfos[Index];

    /* 设置方法定义索引 */
    MethodInfo.MethodDefIndex = Index;

    /* 解析方法名 */
    MethodInfo.MethodName = Deserializer.GetString(SerializedMethodDef.NameStringRef);

    /* 设置声明类型索引 */
    MethodInfo.DeclaringTypeIndex = SerializedMethodDef.DeclaringTypeIndex;

    /* 设置返回类型（使用 ReturnTypeIndex 作为栈类型，后续可进一步解析） */
    MethodInfo.ReturnTypeKind = static_cast<uint8_t>(SerializedMethodDef.ReturnTypeIndex);

    /* 设置参数数量和参数类型 */
    MethodInfo.ParamCount = SerializedMethodDef.ParamCount;
    MethodInfo.ParamTypeKinds.SetNum(SerializedMethodDef.ParamCount);

    /* 从方法标志位解析静态和虚方法属性 */
    MethodInfo.bIsStatic = (SerializedMethodDef.Flags & METHOD_FLAG_STATIC) != 0;
    MethodInfo.bIsVirtual = (SerializedMethodDef.Flags & METHOD_FLAG_VIRTUAL) != 0;

    /* 设置虚表槽位 */
    MethodInfo.Slot = static_cast<int32_t>(SerializedMethodDef.Slot);

    /* 设置 IR 代码偏移和大小 */
    MethodInfo.IrCodeOffset = SerializedMethodDef.IrCodeOffset;
    MethodInfo.IrCodeSize = SerializedMethodDef.IrCodeSize;

    /* 判断是否为 AOT 方法：IrCodeOffset == -1 表示无 IR 代码，由原生函数实现 */
    MethodInfo.bIsAotMethod = (SerializedMethodDef.IrCodeOffset == -1);
    MethodInfo.AotFunctionPtr = nullptr;

    return true;
}

/**
 * 注册单个字段定义
 * @param Index 字段定义索引
 * @param Deserializer IR 反序列化器
 * @return true 表示注册成功
 */
bool FIrTypeRegistry::RegisterFieldDef(int32_t Index, FIrDeserializer& Deserializer)
{
    FIrpSerializedFieldDef SerializedFieldDef;
    if (!Deserializer.GetSerializedFieldDef(Index, SerializedFieldDef))
    {
        Errors.Add(FString::Printf(TEXT("获取序列化字段定义 %d 失败 "), Index));
        return false;
    }

    FIrRuntimeFieldInfo& FieldInfo = FieldInfos[Index];

    /* 设置字段定义索引 */
    FieldInfo.FieldDefIndex = Index;

    /* 解析字段名 */
    FieldInfo.FieldName = Deserializer.GetString(SerializedFieldDef.NameStringRef);

    /* 设置声明类型索引 */
    FieldInfo.DeclaringTypeIndex = SerializedFieldDef.DeclaringTypeIndex;

    /* 设置字段类型（使用 FieldTypeIndex 作为栈类型，后续可进一步解析） */
    FieldInfo.FieldTypeKind = static_cast<uint8_t>(SerializedFieldDef.FieldTypeIndex);

    /* 设置字段偏移 */
    FieldInfo.Offset = SerializedFieldDef.Offset;

    /* 从字段标志位解析静态属性 */
    FieldInfo.bIsStatic = (SerializedFieldDef.Flags & FIELD_FLAG_STATIC) != 0;

    /* 静态字段索引稍后在 InitStaticFields 中分配 */
    FieldInfo.StaticFieldIndex = INDEX_NONE;

    return true;
}

/**
 * 构建虚函数表
 * 遍历所有类型，为每个类型构建虚函数表
 * @return true 表示构建成功
 */
bool FIrTypeRegistry::BuildVTables()
{
    for (int32_t i = 0; i < TypeInfos.Num(); ++i)
    {
        if (!BuildVTableForType(i))
        {
            Errors.Add(FString::Printf(TEXT("构建类型 %d 的虚函数表失败 "), i));
            return false;
        }
    }
    return true;
}

/**
 * 为指定类型构建虚函数表
 * 从父类型继承虚函数表，然后覆盖或扩展虚方法槽位
 * @param TypeIndex 类型索引
 * @return true 表示构建成功
 */
bool FIrTypeRegistry::BuildVTableForType(int32_t TypeIndex)
{
    check(TypeIndex >= 0 && TypeIndex < TypeInfos.Num());

    FIrRuntimeTypeInfo& TypeInfo = TypeInfos[TypeIndex];

    /* 从父类型继承虚函数表 */
    if (TypeInfo.ParentTypeIndex >= 0 && TypeInfo.ParentTypeIndex < TypeInfos.Num())
    {
        const FIrRuntimeTypeInfo& ParentInfo = TypeInfos[TypeInfo.ParentTypeIndex];
        TypeInfo.VTable = ParentInfo.VTable;
    }
    else
    {
        /* 无父类型，虚函数表为空 */
        TypeInfo.VTable.Reset();
    }

    /* 遍历所有方法，查找属于此类型的虚方法 */
    for (int32_t MethodIdx = 0; MethodIdx < MethodInfos.Num(); ++MethodIdx)
    {
        const FIrRuntimeMethodInfo& MethodInfo = MethodInfos[MethodIdx];

        /* 跳过不属于此类型的方法 */
        if (MethodInfo.DeclaringTypeIndex != TypeIndex)
        {
            continue;
        }

        /* 跳过非虚方法 */
        if (!MethodInfo.bIsVirtual || MethodInfo.Slot < 0)
        {
            continue;
        }

        int32_t Slot = MethodInfo.Slot;

        if (Slot < TypeInfo.VTable.Num())
        {
            /* 覆盖父类型的虚方法槽位 */
            TypeInfo.VTable[Slot] = MethodIdx;
        }
        else
        {
            /* 扩展虚函数表：添加新槽位 */
            int32_t SlotsToAdd = Slot - TypeInfo.VTable.Num() + 1;
            for (int32_t i = 0; i < SlotsToAdd; ++i)
            {
                TypeInfo.VTable.Add(INDEX_NONE);
            }
            TypeInfo.VTable[Slot] = MethodIdx;
        }
    }

    /* 更新虚方法数量 */
    TypeInfo.VirtualMethodCount = TypeInfo.VTable.Num();

    return true;
}

/**
 * 初始化静态字段存储区
 * 为每个类型统计静态字段数量并分配存储空间
 */
void FIrTypeRegistry::InitStaticFields()
{
    for (int32_t TypeIdx = 0; TypeIdx < TypeInfos.Num(); ++TypeIdx)
    {
        FIrRuntimeTypeInfo& TypeInfo = TypeInfos[TypeIdx];
        int32_t StaticFieldCount = 0;

        /* 遍历所有字段，统计属于此类型的静态字段 */
        for (int32_t FieldIdx = 0; FieldIdx < FieldInfos.Num(); ++FieldIdx)
        {
            FIrRuntimeFieldInfo& FieldInfo = FieldInfos[FieldIdx];

            if (FieldInfo.DeclaringTypeIndex != TypeIdx)
            {
                continue;
            }

            if (FieldInfo.bIsStatic)
            {
                /* 分配静态字段索引 */
                FieldInfo.StaticFieldIndex = StaticFieldCount;
                ++StaticFieldCount;
            }
        }

        /* 分配静态字段存储区 */
        if (StaticFieldCount > 0)
        {
            TypeInfo.StaticFields.SetNum(StaticFieldCount);
        }
    }
}
