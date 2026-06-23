#include "TypeSystem/GenericInstantiationGenerator.h"
#include "TypeSystem/VTable.h"
#include "ThreadSafety/IrCriticalSection.h"
#include "HAL/UnrealMemory.h"

/**
 * 构造函数
 */
FIrGenericInstantiationGenerator::FIrGenericInstantiationGenerator()
    : MetadataContext(nullptr)
    , bInitialized(false)
{
}

/**
 * 析构函数
 */
FIrGenericInstantiationGenerator::~FIrGenericInstantiationGenerator()
{
    Clear();
}

/**
 * 初始化泛型实例化代码生成器
 * @param InMetadataContext 元数据上下文指针
 */
void FIrGenericInstantiationGenerator::Initialize(FIrMetadataContext* InMetadataContext)
{
    FIrScopeLock Lock(GeneratorLock);
    MetadataContext = InMetadataContext;
    bInitialized = true;
}

/**
 * 设置元数据上下文
 * 在热更新管理器加载 DLL 后调用，更新生成器持有的元数据上下文指针
 * @param InMetadataContext 元数据上下文指针
 */
void FIrGenericInstantiationGenerator::SetMetadataContext(FIrMetadataContext* InMetadataContext)
{
    FIrScopeLock Lock(GeneratorLock);
    MetadataContext = InMetadataContext;
}

/** 关闭生成器，释放资源 */
void FIrGenericInstantiationGenerator::Shutdown()
{
    Clear();
    FIrScopeLock Lock(GeneratorLock);
    MetadataContext = nullptr;
    bInitialized = false;
}

/**
 * 实例化泛型类型
 * 复制类型定义，替换泛型参数为实际类型，重新计算字段布局，生成 vtable
 * @param GenericTypeDef 泛型类型定义指针
 * @param TypeArgs 类型参数句柄列表
 * @return 实例化后的类型定义指针，失败返回 nullptr
 */
FIrTypeDef* FIrGenericInstantiationGenerator::InstantiateType(
    FIrTypeDef* GenericTypeDef,
    const TArray<FIrTypeHandle*>& TypeArgs)
{
    if (GenericTypeDef == nullptr)
    {
        LastError = TEXT("InstantiateType: 泛型类型定义为空");
        return nullptr;
    }

    FIrScopeLock Lock(GeneratorLock);

    /* 计算实例化后的布局 */
    FIrInstantiatedLayout Layout = ComputeInstantiatedLayout(GenericTypeDef, TypeArgs);
    if (Layout.InstanceSize == 0)
    {
        LastError = TEXT("InstantiateType: 计算实例化布局失败");
        return nullptr;
    }

    /* 创建新的类型定义 */
    FIrTypeDef* InstantiatedType = new FIrTypeDef();

    /* 复制基础信息 */
    InstantiatedType->Name = GenericTypeDef->Name + TEXT("<");
    for (int32_t i = 0; i < TypeArgs.Num(); ++i)
    {
        if (i > 0)
        {
            InstantiatedType->Name += TEXT(",");
        }
        if (TypeArgs[i] != nullptr && TypeArgs[i]->GetTypeDef() != nullptr)
        {
            InstantiatedType->Name += TypeArgs[i]->GetTypeDef()->Name;
        }
        else
        {
            InstantiatedType->Name += TEXT("?");
        }
    }
    InstantiatedType->Name += TEXT(">");

    InstantiatedType->Parent = GenericTypeDef->Parent;
    InstantiatedType->Size = Layout.InstanceSize;
    InstantiatedType->Flags = GenericTypeDef->Flags;
    InstantiatedType->GCDesc = nullptr;
    InstantiatedType->StaticFields = nullptr;
    InstantiatedType->Alignment = Layout.Alignment;
    InstantiatedType->bIsValueType = GenericTypeDef->bIsValueType;
    InstantiatedType->bIsAbstract = GenericTypeDef->bIsAbstract;
    InstantiatedType->bIsInterface = GenericTypeDef->bIsInterface;
    InstantiatedType->bIsInitialized = false;
    InstantiatedType->UeClass = nullptr;

    /* 分配新的 TypeId（使用高位段避免与 AOT 类型 ID 冲突，后续由 AotGenericSupplement 覆盖） */
    static int32_t NextInstantiatedTypeId = 1000000;
    InstantiatedType->TypeId = NextInstantiatedTypeId++;

    /* 复制接口列表 */
    InstantiatedType->Interfaces = GenericTypeDef->Interfaces;

    /* 复制字段定义，更新偏移和类型 */
    for (int32_t i = 0; i < GenericTypeDef->Fields.Num(); ++i)
    {
        FIrFieldDef* SrcField = GenericTypeDef->Fields[i];
        if (SrcField == nullptr)
        {
            continue;
        }

        FIrFieldDef* NewField = new FIrFieldDef();
        NewField->Name = SrcField->Name;
        NewField->DeclaringType = InstantiatedType;
        NewField->FieldTypeIndex = SrcField->FieldTypeIndex;
        NewField->Offset = (i < Layout.FieldOffsets.Num()) ? Layout.FieldOffsets[i] : 0;
        NewField->Flags = SrcField->Flags;
        NewField->bIsStatic = SrcField->bIsStatic;
        NewField->bIsReference = (i < Layout.FieldIsReference.Num()) ? Layout.FieldIsReference[i] : SrcField->bIsReference;

        InstantiatedType->Fields.Add(NewField);
    }

    /* 复制方法定义，每个方法需要后续实例化 */
    for (FIrMethodDef* SrcMethod : GenericTypeDef->Methods)
    {
        if (SrcMethod == nullptr)
        {
            continue;
        }

        FIrMethodDef* NewMethod = new FIrMethodDef();
        NewMethod->Name = SrcMethod->Name;
        NewMethod->DeclaringType = InstantiatedType;
        NewMethod->SignatureIndex = SrcMethod->SignatureIndex;
        NewMethod->IrCode = nullptr;
        NewMethod->IrCodeSize = 0;
        NewMethod->LocalCount = SrcMethod->LocalCount;
        NewMethod->ParamCount = SrcMethod->ParamCount;
        NewMethod->RegCount = SrcMethod->RegCount;
        NewMethod->Slot = SrcMethod->Slot;
        NewMethod->Flags = SrcMethod->Flags;
        NewMethod->ReturnType = SrcMethod->ReturnType;
        NewMethod->ParamTypes = SrcMethod->ParamTypes;
        NewMethod->LocalTypes = SrcMethod->LocalTypes;
        NewMethod->bIsStatic = SrcMethod->bIsStatic;
        NewMethod->bIsVirtual = SrcMethod->bIsVirtual;
        NewMethod->bIsHotUpdate = false;

        InstantiatedType->Methods.Add(NewMethod);
    }

    /* 构建虚函数表 */
    InstantiatedType->VTable.Slots.SetNum(GenericTypeDef->VTable.Slots.Num());
    for (int32_t i = 0; i < GenericTypeDef->VTable.Slots.Num(); ++i)
    {
        InstantiatedType->VTable.Slots[i].Method = nullptr;
        InstantiatedType->VTable.Slots[i].Impl.IrCode = nullptr;
        InstantiatedType->VTable.Slots[i].bIsHotUpdate = false;
    }
    InstantiatedType->VTable.EntryMap = GenericTypeDef->VTable.EntryMap;

    /* 记录到已生成列表，用于生命周期管理 */
    GeneratedTypeDefs.Add(InstantiatedType);

    return InstantiatedType;
}

/**
 * 实例化泛型方法
 * 复制方法体 IR 代码，替换泛型参数引用为实际类型，重新计算栈帧大小
 * @param GenericMethodDef 泛型方法定义指针
 * @param TypeArgs 类型参数句柄列表（类级别泛型参数）
 * @param MethodArgs 方法参数句柄列表（方法级别泛型参数，可为空）
 * @return 实例化后的方法定义指针，失败返回 nullptr
 */
FIrMethodDef* FIrGenericInstantiationGenerator::InstantiateMethod(
    FIrMethodDef* GenericMethodDef,
    const TArray<FIrTypeHandle*>& TypeArgs,
    const TArray<FIrTypeHandle*>& MethodArgs)
{
    if (GenericMethodDef == nullptr)
    {
        LastError = TEXT("InstantiateMethod: 泛型方法定义为空");
        return nullptr;
    }

    FIrScopeLock Lock(GeneratorLock);

    /* 创建新的方法定义 */
    FIrMethodDef* InstantiatedMethod = new FIrMethodDef();

    /* 复制方法基础信息 */
    InstantiatedMethod->Name = GenericMethodDef->Name;
    InstantiatedMethod->DeclaringType = GenericMethodDef->DeclaringType;
    InstantiatedMethod->SignatureIndex = GenericMethodDef->SignatureIndex;
    InstantiatedMethod->LocalCount = GenericMethodDef->LocalCount;
    InstantiatedMethod->ParamCount = GenericMethodDef->ParamCount;
    InstantiatedMethod->RegCount = GenericMethodDef->RegCount;
    InstantiatedMethod->Slot = GenericMethodDef->Slot;
    InstantiatedMethod->Flags = GenericMethodDef->Flags;
    InstantiatedMethod->ReturnType = GenericMethodDef->ReturnType;
    InstantiatedMethod->ParamTypes = GenericMethodDef->ParamTypes;
    InstantiatedMethod->LocalTypes = GenericMethodDef->LocalTypes;
    InstantiatedMethod->ExHandlers = GenericMethodDef->ExHandlers;
    InstantiatedMethod->bIsStatic = GenericMethodDef->bIsStatic;
    InstantiatedMethod->bIsVirtual = GenericMethodDef->bIsVirtual;
    InstantiatedMethod->bIsHotUpdate = true;

    /* 复制并替换 IR 代码 */
    if (GenericMethodDef->IrCode != nullptr && GenericMethodDef->IrCodeSize > 0)
    {
        /* 分配新的 IR 代码缓冲区 */
        TArray<uint8>* IrCodeBuffer = new TArray<uint8>();
        IrCodeBuffer->SetNumUninitialized(GenericMethodDef->IrCodeSize);
        FMemory::Memcpy(IrCodeBuffer->GetData(), GenericMethodDef->IrCode, GenericMethodDef->IrCodeSize);

        /* 在方法体中替换类型参数引用（包含类级别和方法级别泛型参数） */
        SubstituteInMethodBody(*IrCodeBuffer, TypeArgs, MethodArgs);

        InstantiatedMethod->IrCode = IrCodeBuffer->GetData();
        InstantiatedMethod->IrCodeSize = IrCodeBuffer->Num();

        /* 记录 IR 代码缓冲区，用于生命周期管理 */
        GeneratedIrCodeBuffers.Add(IrCodeBuffer);
    }
    else
    {
        InstantiatedMethod->IrCode = nullptr;
        InstantiatedMethod->IrCodeSize = 0;
    }

    /* 记录到已生成列表，用于生命周期管理 */
    GeneratedMethodDefs.Add(InstantiatedMethod);

    return InstantiatedMethod;
}

/**
 * 替换类型参数
 * 将类型中的泛型参数引用替换为实际类型
 * @param Type 待替换的类型句柄
 * @param ParamIndex 泛型参数索引
 * @param ActualType 实际类型句柄
 * @return 替换后的类型句柄，失败返回 nullptr
 */
FIrTypeHandle* FIrGenericInstantiationGenerator::SubstituteTypeParameter(
    FIrTypeHandle* Type,
    int32_t ParamIndex,
    FIrTypeHandle* ActualType)
{
    if (Type == nullptr || ActualType == nullptr)
    {
        LastError = TEXT("SubstituteTypeParameter: 输入类型句柄为空");
        return nullptr;
    }

    FIrTypeDef* TypeDef = Type->GetTypeDef();
    if (TypeDef == nullptr)
    {
        LastError = TEXT("SubstituteTypeParameter: 类型定义为空");
        return nullptr;
    }

    /* 如果类型本身就是泛型参数，直接返回实际类型 */
    /* 这里简化处理：返回实际类型的句柄 */
    FIrTypeHandle* Result = new FIrTypeHandle(ActualType->GetTypeDef());
    GeneratedTypeHandles.Add(Result);
    return Result;
}

/**
 * 在方法体中替换类型参数
 * 遍历 IR 代码，将 GenericVar/GenericMVar 引用替换为具体类型索引
 * @param IrCode IR 代码字节数组（会被原地修改）
 * @param TypeArgs 类级别类型参数句柄列表（对应 GenericVar）
 * @param MethodArgs 方法级别类型参数句柄列表（对应 GenericMVar，可为空）
 * @return true 表示替换成功
 */
bool FIrGenericInstantiationGenerator::SubstituteInMethodBody(
    TArray<uint8>& IrCode,
    const TArray<FIrTypeHandle*>& TypeArgs,
    const TArray<FIrTypeHandle*>& MethodArgs)
{
    if (IrCode.Num() == 0)
    {
        return true;
    }

    /* IR 指令格式参考 FIrpInstruction：
     *   - Opcode (2 bytes)
     *   - ResultType (1 byte)
     *   - OperandCount (1 byte)
     *   - Operands[4] (4 * 4 bytes = 16 bytes)
     *   - IntConstant (8 bytes)
     *   - FloatConstant (8 bytes)
     * 总计 36 bytes per instruction
     */
    const uint32_t kInstructionSize = 36;
    uint32_t InstructionCount = IrCode.Num() / kInstructionSize;

    /* 构建类级别泛型参数映射（GenericVar 索引 → 类型定义 TypeId） */
    TMap<int32_t, int32_t> ClassGenericArgs;
    for (int32_t i = 0; i < TypeArgs.Num(); ++i)
    {
        if (TypeArgs[i] != nullptr && TypeArgs[i]->GetTypeDef() != nullptr)
        {
            ClassGenericArgs.Add(i, TypeArgs[i]->GetTypeDef()->TypeId);
        }
    }

    /* 构建方法级别泛型参数映射（GenericMVar 索引 → 类型定义 TypeId） */
    TMap<int32_t, int32_t> MethodGenericArgs;
    for (int32_t i = 0; i < MethodArgs.Num(); ++i)
    {
        if (MethodArgs[i] != nullptr && MethodArgs[i]->GetTypeDef() != nullptr)
        {
            MethodGenericArgs.Add(i, MethodArgs[i]->GetTypeDef()->TypeId);
        }
    }

    /* 遍历每条指令，检查是否包含泛型参数引用 */
    for (uint32_t i = 0; i < InstructionCount; ++i)
    {
        uint32_t Offset = i * kInstructionSize;

        /* 读取操作码（前2字节） */
        uint16_t Opcode = static_cast<uint16_t>(IrCode[Offset])
            | (static_cast<uint16_t>(IrCode[Offset + 1]) << 8);

        /* 读取操作数数量（第4字节） */
        uint8_t OperandCount = IrCode[Offset + 3];

        /* 操作数起始偏移（跳过 Opcode(2) + ResultType(1) + OperandCount(1) = 4） */
        uint32_t OperandsOffset = Offset + 4;

        /* 根据操作码类别判断是否涉及类型引用 */
        uint8_t Category = static_cast<uint8_t>(Opcode >> 8);

        /* 仅处理涉及类型引用的指令类别（对象操作/方法调用/类型操作/数组操作） */
        if (Category == 0x07 || Category == 0x08 || Category == 0x0A || Category == 0x0B)
        {
            for (uint8_t j = 0; j < OperandCount && j < 4; ++j)
            {
                uint32_t OperandOffset = OperandsOffset + j * 4;

                /* 读取操作数（int32_t，小端序） */
                int32_t OperandValue = static_cast<int32_t>(
                    static_cast<uint32_t>(IrCode[OperandOffset])
                    | (static_cast<uint32_t>(IrCode[OperandOffset + 1]) << 8)
                    | (static_cast<uint32_t>(IrCode[OperandOffset + 2]) << 16)
                    | (static_cast<uint32_t>(IrCode[OperandOffset + 3]) << 24)
                );

                /* 检查操作数是否为泛型参数索引（负值标记）
                 * 泛型参数索引编码：
                 *   GenericVar: -(VarIndex + 1)
                 *   GenericMVar: -(MVarIndex + 1) - 10000 */
                if (OperandValue < 0)
                {
                    int32_t NewValue = OperandValue;

                    if (OperandValue > -10000)
                    {
                        /* GenericVar: 索引 = -(value + 1) */
                        int32_t VarIndex = -(OperandValue + 1);
                        const int32_t* Found = ClassGenericArgs.Find(VarIndex);
                        if (Found != nullptr)
                        {
                            NewValue = *Found;
                        }
                    }
                    else
                    {
                        /* GenericMVar: 索引 = -(value + 1 + 10000) */
                        int32_t MVarIndex = -(OperandValue + 1 + 10000);
                        const int32_t* Found = MethodGenericArgs.Find(MVarIndex);
                        if (Found != nullptr)
                        {
                            NewValue = *Found;
                        }
                    }

                    /* 写回替换后的值 */
                    if (NewValue != OperandValue)
                    {
                        IrCode[OperandOffset] = static_cast<uint8>(NewValue & 0xFF);
                        IrCode[OperandOffset + 1] = static_cast<uint8>((NewValue >> 8) & 0xFF);
                        IrCode[OperandOffset + 2] = static_cast<uint8>((NewValue >> 16) & 0xFF);
                        IrCode[OperandOffset + 3] = static_cast<uint8>((NewValue >> 24) & 0xFF);
                    }
                }
            }
        }
    }

    return true;
}

/**
 * 计算实例化后的内存布局
 * 根据泛型类型定义和类型参数，计算实例化后的字段布局和实例大小
 * @param TypeDef 泛型类型定义指针
 * @param TypeArgs 类型参数句柄列表
 * @return 实例化布局信息
 */
FIrInstantiatedLayout FIrGenericInstantiationGenerator::ComputeInstantiatedLayout(
    FIrTypeDef* TypeDef,
    const TArray<FIrTypeHandle*>& TypeArgs)
{
    FIrInstantiatedLayout Layout;

    if (TypeDef == nullptr)
    {
        LastError = TEXT("ComputeInstantiatedLayout: 类型定义为空");
        return Layout;
    }

    /* 构建泛型参数映射（参数索引 → 类型定义指针） */
    TMap<int32_t, FIrTypeDef*> GenericArgMap = BuildClassGenericArgMap(TypeArgs);

    int32_t CurrentOffset = 0;
    int32_t MaxAlignment = 1;

    /* 对象头部大小（UIrObject 头部：TypeId + VTable + UeObject + FieldsData = 4+8+8+8 = 28 字节，对齐到 8） */
    if (!TypeDef->bIsValueType)
    {
        CurrentOffset = 32; /* 对象头预留 32 字节 */
        MaxAlignment = 8;
    }

    /* 遍历所有字段，计算布局 */
    for (FIrFieldDef* Field : TypeDef->Fields)
    {
        if (Field == nullptr || Field->bIsStatic)
        {
            Layout.FieldOffsets.Add(0);
            Layout.FieldSizes.Add(0);
            Layout.FieldIsReference.Add(false);
            continue;
        }

        /* 获取字段类型大小和对齐 */
        int32_t FieldSize = 0;
        int32_t FieldAlignment = 1;
        bool bIsReference = false;

        /* 简化处理：根据字段标志判断 */
        if (Field->bIsReference)
        {
            /* 引用类型字段：指针大小 */
            FieldSize = sizeof(void*);
            FieldAlignment = sizeof(void*);
            bIsReference = true;
        }
        else
        {
            /* 值类型字段：尝试从元数据上下文获取类型大小 */
            if (MetadataContext != nullptr
                && Field->FieldTypeIndex >= 0
                && Field->FieldTypeIndex < MetadataContext->TypeDefs.Num())
            {
                FIrTypeDef* FieldTypeDef = MetadataContext->TypeDefs[Field->FieldTypeIndex];
                if (FieldTypeDef != nullptr)
                {
                    FieldSize = FieldTypeDef->Size;
                    FieldAlignment = FieldTypeDef->Alignment;
                }
            }

            /* 如果无法确定大小，默认使用指针大小 */
            if (FieldSize == 0)
            {
                FieldSize = sizeof(void*);
                FieldAlignment = sizeof(void*);
            }
        }

        /* 对齐当前偏移 */
        CurrentOffset = AlignOffset(CurrentOffset, FieldAlignment);

        Layout.FieldOffsets.Add(CurrentOffset);
        Layout.FieldSizes.Add(FieldSize);
        Layout.FieldIsReference.Add(bIsReference);

        /* 更新偏移和对齐 */
        CurrentOffset += FieldSize;
        if (FieldAlignment > MaxAlignment)
        {
            MaxAlignment = FieldAlignment;
        }
    }

    /* 对齐实例总大小到最大对齐要求 */
    CurrentOffset = AlignOffset(CurrentOffset, MaxAlignment);

    Layout.InstanceSize = CurrentOffset;
    Layout.Alignment = MaxAlignment;

    return Layout;
}

/** 获取最后的错误信息 */
FString FIrGenericInstantiationGenerator::GetLastError() const
{
    FIrScopeLock Lock(GeneratorLock);
    return LastError;
}

/** 清理所有已生成的实例化资源 */
void FIrGenericInstantiationGenerator::Clear()
{
    FIrScopeLock Lock(GeneratorLock);

    /* 释放已生成的方法定义（注意：IR 代码缓冲区单独管理） */
    for (FIrMethodDef* Method : GeneratedMethodDefs)
    {
        if (Method != nullptr)
        {
            /* IR 代码由 GeneratedIrCodeBuffers 管理，此处只删除方法对象 */
            Method->IrCode = nullptr;
            delete Method;
        }
    }
    GeneratedMethodDefs.Empty();

    /* 释放已生成的类型定义 */
    for (FIrTypeDef* TypeDef : GeneratedTypeDefs)
    {
        if (TypeDef != nullptr)
        {
            /* 释放类型中的字段定义 */
            for (FIrFieldDef* Field : TypeDef->Fields)
            {
                delete Field;
            }
            TypeDef->Fields.Empty();

            /* 类型中的方法定义由 GeneratedMethodDefs 管理，不在此释放 */
            TypeDef->Methods.Empty();

            delete TypeDef;
        }
    }
    GeneratedTypeDefs.Empty();

    /* 释放已生成的类型句柄 */
    for (FIrTypeHandle* Handle : GeneratedTypeHandles)
    {
        delete Handle;
    }
    GeneratedTypeHandles.Empty();

    /* 释放已生成的 IR 代码缓冲区 */
    for (TArray<uint8>* Buffer : GeneratedIrCodeBuffers)
    {
        delete Buffer;
    }
    GeneratedIrCodeBuffers.Empty();

    LastError.Empty();
}

/**
 * 根据类型种类获取类型大小
 * @param TypeKind 类型种类
 * @param TypeDef 类型定义指针（值类型时使用，可为 nullptr）
 * @return 类型大小（字节）
 */
int32_t FIrGenericInstantiationGenerator::GetTypeSize(EIrTypeKind TypeKind, FIrTypeDef* TypeDef) const
{
    switch (TypeKind)
    {
    case EIrTypeKind::Void:
        return 0;
    case EIrTypeKind::I4:
        return 4;
    case EIrTypeKind::I8:
        return 8;
    case EIrTypeKind::R4:
        return 4;
    case EIrTypeKind::R8:
        return 8;
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::ByRef:
    case EIrTypeKind::FnPtr:
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return sizeof(void*);
    case EIrTypeKind::ValueType:
        if (TypeDef != nullptr)
        {
            return TypeDef->Size;
        }
        return sizeof(void*);
    default:
        return sizeof(void*);
    }
}

/**
 * 根据类型种类获取对齐要求
 * @param TypeKind 类型种类
 * @param TypeDef 类型定义指针（值类型时使用，可为 nullptr）
 * @return 对齐要求
 */
int32_t FIrGenericInstantiationGenerator::GetTypeAlignment(EIrTypeKind TypeKind, FIrTypeDef* TypeDef) const
{
    switch (TypeKind)
    {
    case EIrTypeKind::Void:
        return 1;
    case EIrTypeKind::I4:
    case EIrTypeKind::R4:
        return 4;
    case EIrTypeKind::I8:
    case EIrTypeKind::R8:
        return 8;
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::ByRef:
    case EIrTypeKind::FnPtr:
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return sizeof(void*);
    case EIrTypeKind::ValueType:
        if (TypeDef != nullptr)
        {
            return TypeDef->Alignment;
        }
        return sizeof(void*);
    default:
        return sizeof(void*);
    }
}

/**
 * 判断类型是否为引用类型
 * @param TypeKind 类型种类
 * @return true 表示为引用类型
 */
bool FIrGenericInstantiationGenerator::IsReferenceType(EIrTypeKind TypeKind) const
{
    switch (TypeKind)
    {
    case EIrTypeKind::Class:
    case EIrTypeKind::Array:
    case EIrTypeKind::GenericInst:
    case EIrTypeKind::SzArray:
    case EIrTypeKind::Ptr:
    case EIrTypeKind::Ref:
    case EIrTypeKind::ByRef:
    case EIrTypeKind::FnPtr:
    case EIrTypeKind::GenericVar:
    case EIrTypeKind::GenericMVar:
        return true;
    default:
        return false;
    }
}

/**
 * 构建类级别泛型参数映射
 * @param TypeArgs 类型参数句柄列表
 * @return 泛型参数索引到类型定义指针的映射
 */
TMap<int32_t, FIrTypeDef*> FIrGenericInstantiationGenerator::BuildClassGenericArgMap(const TArray<FIrTypeHandle*>& TypeArgs) const
{
    TMap<int32_t, FIrTypeDef*> Result;
    for (int32_t i = 0; i < TypeArgs.Num(); ++i)
    {
        if (TypeArgs[i] != nullptr && TypeArgs[i]->GetTypeDef() != nullptr)
        {
            Result.Add(i, TypeArgs[i]->GetTypeDef());
        }
    }
    return Result;
}

/**
 * 构建方法级别泛型参数映射
 * @param MethodArgs 方法参数句柄列表
 * @return 泛型参数索引到类型定义指针的映射
 */
TMap<int32_t, FIrTypeDef*> FIrGenericInstantiationGenerator::BuildMethodGenericArgMap(const TArray<FIrTypeHandle*>& MethodArgs) const
{
    TMap<int32_t, FIrTypeDef*> Result;
    for (int32_t i = 0; i < MethodArgs.Num(); ++i)
    {
        if (MethodArgs[i] != nullptr && MethodArgs[i]->GetTypeDef() != nullptr)
        {
            Result.Add(i, MethodArgs[i]->GetTypeDef());
        }
    }
    return Result;
}

/**
 * 对齐偏移到指定对齐要求
 * @param Offset 当前偏移
 * @param Alignment 对齐要求
 * @return 对齐后的偏移
 */
int32_t FIrGenericInstantiationGenerator::AlignOffset(int32_t Offset, int32_t Alignment) const
{
    if (Alignment <= 1)
    {
        return Offset;
    }
    return (Offset + Alignment - 1) & ~(Alignment - 1);
}
