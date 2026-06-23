#include "TypeSystem/GenericMethodManager.h"
#include "Metadata/MetadataTypes.h"
#include "TypeSystem/VTable.h"
#include "TypeSystem/AotGenericSupplement.h"
#include "ThreadSafety/IrCriticalSection.h"

/**
 * 构造函数
 */
FIrGenericMethodManager::FIrGenericMethodManager()
    : MetadataContext(nullptr)
    , VTableManager(nullptr)
    , AotGenericSupplementPtr(nullptr)
{
}

/**
 * 析构函数
 */
FIrGenericMethodManager::~FIrGenericMethodManager()
{
    Clear();
}

/**
 * 初始化泛型方法管理器
 * @param InMetadataContext 元数据上下文指针
 * @param InVTableManager 虚函数表管理器指针
 */
void FIrGenericMethodManager::Initialize(FIrMetadataContext* InMetadataContext, FIrVTableManager* InVTableManager)
{
    MetadataContext = InMetadataContext;
    VTableManager = InVTableManager;

    /* 初始化泛型共享管理器 */
    SharingManager.Initialize(InMetadataContext);
}

/**
 * 注册泛型实例化方法
 * 将泛型方法定义与具体泛型参数的实例化结果记录到注册表
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @param InstantiatedMethod 实例化后的运行时方法定义
 * @return true 表示注册成功，false 表示已存在或参数无效
 */
bool FIrGenericMethodManager::RegisterGenericInstantiation(
    int32_t GenericMethodDefIndex,
    const TArray<int32_t>& GenericArgTypeIndices,
    FIrMethodDef* InstantiatedMethod)
{
    /* 参数有效性检查 */
    if (InstantiatedMethod == nullptr)
    {
        Errors.Add(TEXT("RegisterGenericInstantiation: InstantiatedMethod 为空"));
        return false;
    }

    if (GenericMethodDefIndex < 0)
    {
        Errors.Add(TEXT("RegisterGenericInstantiation: GenericMethodDefIndex 无效"));
        return false;
    }

    /* 生成唯一键 */
    FString Key = MakeInstantiationKey(GenericMethodDefIndex, GenericArgTypeIndices);

    FIrScopeLock Lock(RegistryLock);

    /* 检查是否已注册 */
    if (InstantiationRegistry.Contains(Key))
    {
        /* 已存在，更新实例化方法指针 */
        FIrGenericInstantiationEntry& Entry = InstantiationRegistry.FindChecked(Key);
        Entry.InstantiatedMethod = InstantiatedMethod;
        return true;
    }

    /* 检查是否可以共享泛型实例化
     * 如果可以共享，尝试获取或创建共享方法，并记录共享映射 */
    if (MetadataContext != nullptr && InstantiatedMethod->DeclaringType != nullptr)
    {
        /* 收集泛型参数的类型种类 */
        TArray<EIrTypeKind> ArgTypeKinds;
        for (int32_t TypeIdx : GenericArgTypeIndices)
        {
            if (TypeIdx >= 0 && TypeIdx < MetadataContext->TypeDefs.Num()
                && MetadataContext->TypeDefs[TypeIdx] != nullptr)
            {
                FIrTypeDef* ArgTypeDef = MetadataContext->TypeDefs[TypeIdx];
                /* 根据类型定义判断类型种类 */
                if (ArgTypeDef->bIsValueType)
                {
                    ArgTypeKinds.Add(EIrTypeKind::ValueType);
                }
                else
                {
                    ArgTypeKinds.Add(EIrTypeKind::Class);
                }
            }
            else
            {
                /* 无法确定类型，保守处理为值类型 */
                ArgTypeKinds.Add(EIrTypeKind::ValueType);
            }
        }

        /* 检查是否可共享 */
        if (SharingManager.CanShareGenericInstantiation(InstantiatedMethod->DeclaringType, ArgTypeKinds))
        {
            /* 尝试获取或创建共享方法 */
            FIrMethodDef* SharedMethod = SharingManager.GetOrCreateSharedMethod(
                InstantiatedMethod, ArgTypeKinds);

            if (SharedMethod != nullptr)
            {
                /* 记录共享映射：实例化方法指向共享方法 */
                SharingMapping.Add(Key, SharedMethod);
            }
        }
    }

    /* 创建新条目 */
    FIrGenericInstantiationEntry NewEntry;
    NewEntry.GenericMethodDefIndex = GenericMethodDefIndex;
    NewEntry.GenericArgTypeIndices = GenericArgTypeIndices;
    NewEntry.InstantiatedMethod = InstantiatedMethod;
    NewEntry.InstantiationKey = Key;

    InstantiationRegistry.Add(Key, MoveTemp(NewEntry));

    /* 更新方法定义索引到实例化键列表的映射 */
    TArray<FString>& KeyList = MethodDefToInstantiationKeys.FindOrAdd(GenericMethodDefIndex);
    KeyList.Add(Key);

    return true;
}

/**
 * 查找已注册的泛型实例化方法
 * 根据泛型方法定义索引和泛型参数类型列表查找实例化后的方法
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @return 实例化后的 FIrMethodDef 指针，未找到返回 nullptr
 */
FIrMethodDef* FIrGenericMethodManager::FindGenericInstantiation(
    int32_t GenericMethodDefIndex,
    const TArray<int32_t>& GenericArgTypeIndices) const
{
    FString Key = MakeInstantiationKey(GenericMethodDefIndex, GenericArgTypeIndices);

    FIrScopeLock Lock(RegistryLock);

    const FIrGenericInstantiationEntry* Entry = InstantiationRegistry.Find(Key);
    if (Entry != nullptr)
    {
        return Entry->InstantiatedMethod;
    }

    return nullptr;
}

/**
 * 热更新泛型方法
 * 当泛型方法定义变更时，更新所有已实例化的方法
 * 重新生成实例化方法的 IR 代码（替换泛型参数为具体类型），并更新虚函数表
 * @param GenericMethodDefIndex 变更的泛型方法定义索引
 * @param NewIrCode 新的 IR 代码指针
 * @param NewIrCodeSize 新的 IR 代码大小
 * @param bIsVirtual 是否虚方法（决定是否更新虚函数表）
 * @return true 表示热更新成功
 */
bool FIrGenericMethodManager::HotUpdateGenericMethod(
    int32_t GenericMethodDefIndex,
    uint8* NewIrCode,
    uint32_t NewIrCodeSize,
    bool bIsVirtual)
{
    if (NewIrCode == nullptr || NewIrCodeSize == 0)
    {
        Errors.Add(TEXT("HotUpdateGenericMethod: IR 代码无效"));
        return false;
    }

    FIrScopeLock Lock(RegistryLock);

    /* 查找该泛型方法的所有实例化 */
    const TArray<FString>* KeyList = MethodDefToInstantiationKeys.Find(GenericMethodDefIndex);
    if (KeyList == nullptr || KeyList->Num() == 0)
    {
        /* 没有已注册的实例化，无需更新 */
        return true;
    }

    /* 遍历所有实例化，更新 IR 代码 */
    for (const FString& Key : *KeyList)
    {
        FIrGenericInstantiationEntry* Entry = InstantiationRegistry.Find(Key);
        if (Entry == nullptr || Entry->InstantiatedMethod == nullptr)
        {
            continue;
        }

        FIrMethodDef* Method = Entry->InstantiatedMethod;

        /* 构建泛型参数映射 */
        TMap<int32_t, int32_t> ClassArgs;
        TMap<int32_t, int32_t> MethodArgs;

        /* 从泛型参数类型索引构建映射 */
        for (int32_t i = 0; i < Entry->GenericArgTypeIndices.Num(); ++i)
        {
            /* 类级别泛型参数映射：GenericVar 索引 i → 具体类型索引 */
            ClassArgs.Add(i, Entry->GenericArgTypeIndices[i]);
        }

        /* 替换 IR 代码中的泛型参数引用 */
        TArray<uint8> ReplacedIrCode;
        uint32_t ReplacedIrCodeSize = 0;
        bool bReplaceResult = ReplaceGenericArgs(
            NewIrCode, NewIrCodeSize,
            ClassArgs, MethodArgs,
            ReplacedIrCode, ReplacedIrCodeSize);

        if (bReplaceResult && ReplacedIrCode.Num() > 0)
        {
            /* 更新方法的 IR 代码指针和大小 */
            /* 注意：需要确保 ReplacedIrCode 的内存生命周期 */
            /* 此处分配新内存并拷贝替换后的 IR 代码 */
            uint8* NewCode = static_cast<uint8*>(FMemory::Malloc(ReplacedIrCodeSize));
            if (NewCode != nullptr)
            {
                FMemory::Memcpy(NewCode, ReplacedIrCode.GetData(), ReplacedIrCodeSize);

                /* 释放旧的 IR 代码内存（如果是热更新分配的） */
                if (Method->bIsHotUpdate && Method->IrCode != nullptr)
                {
                    FMemory::Free(Method->IrCode);
                }

                Method->IrCode = NewCode;
                Method->IrCodeSize = ReplacedIrCodeSize;
                Method->bIsHotUpdate = true;

                /* 如果是虚方法，更新虚函数表 */
                if (bIsVirtual && Method->DeclaringType != nullptr && Method->Slot >= 0)
                {
                    FIrVTableSlot* Slot = nullptr;
                    if (Method->DeclaringType->VTable.EntryMap.Contains(Method->Name))
                    {
                        int32_t SlotIndex = Method->DeclaringType->VTable.EntryMap[Method->Name];
                        if (SlotIndex < Method->DeclaringType->VTable.Slots.Num())
                        {
                            Slot = &Method->DeclaringType->VTable.Slots[SlotIndex];
                        }
                    }

                    if (Slot != nullptr)
                    {
                        Slot->Method = Method;
                        Slot->Impl.IrCode = NewCode;
                        Slot->bIsHotUpdate = true;
                    }
                }
            }
        }
    }

    return true;
}

/**
 * 批量热更新泛型方法
 * 根据差分补丁中的泛型方法变更记录，批量更新所有受影响的实例化方法
 * @param GenericMethodChanges 泛型方法变更记录数组
 * @param GenericInstantiations 泛型实例化记录数组
 * @param GenericArgTypePool 泛型参数类型索引池
 * @param IrCodeData IR 代码数据
 * @return 成功更新的实例化方法数量
 */
int32_t FIrGenericMethodManager::HotUpdateGenericMethods(
    const TArray<FIrpSerializedGenericMethodChange>& GenericMethodChanges,
    const TArray<FIrpSerializedGenericInstantiation>& GenericInstantiations,
    const TArray<int32_t>& GenericArgTypePool,
    const TArray<uint8>& IrCodeData)
{
    int32_t UpdatedCount = 0;

    for (const FIrpSerializedGenericMethodChange& Change : GenericMethodChanges)
    {
        /* 仅处理定义变更和约束变更的泛型方法 */
        if (Change.ChangeType == EIrGenericMethodChangeType::None)
        {
            continue;
        }

        if (Change.ChangeType == EIrGenericMethodChangeType::Deleted)
        {
            /* 删除的泛型方法，标记所有实例化方法为无效 */
            const TArray<FString>* KeyList = MethodDefToInstantiationKeys.Find(Change.GenericMethodDefIndex);
            if (KeyList != nullptr)
            {
                for (const FString& Key : *KeyList)
                {
                    FIrGenericInstantiationEntry* Entry = InstantiationRegistry.Find(Key);
                    if (Entry != nullptr && Entry->InstantiatedMethod != nullptr)
                    {
                        Entry->InstantiatedMethod->bIsHotUpdate = false;
                        Entry->InstantiatedMethod->IrCode = nullptr;
                        Entry->InstantiatedMethod->IrCodeSize = 0;
                    }
                }
            }
            continue;
        }

        /* 处理定义变更和约束变更：遍历该泛型方法的所有实例化记录 */
        for (int32_t i = 0; i < Change.InstantiationCount; ++i)
        {
            int32_t InstIdx = Change.InstantiationStartIndex + i;
            if (InstIdx < 0 || InstIdx >= GenericInstantiations.Num())
            {
                continue;
            }

            const FIrpSerializedGenericInstantiation& Inst = GenericInstantiations[InstIdx];

            /* 收集泛型参数类型索引 */
            TArray<int32_t> ArgTypeIndices;
            for (int32_t j = 0; j < Inst.GenericArgCount; ++j)
            {
                int32_t PoolIdx = Inst.GenericArgStartIndex + j;
                if (PoolIdx >= 0 && PoolIdx < GenericArgTypePool.Num())
                {
                    ArgTypeIndices.Add(GenericArgTypePool[PoolIdx]);
                }
            }

            /* 查找已注册的实例化方法 */
            FIrMethodDef* ExistingMethod = FindGenericInstantiation(Inst.GenericMethodDefIndex, ArgTypeIndices);
            if (ExistingMethod == nullptr)
            {
                /* 未找到已注册的实例化，跳过 */
                continue;
            }

            /* 如果补丁中包含实例化方法的 IR 代码，直接使用 */
            if (Inst.IrCodeOffset >= 0 && Inst.IrCodeSize > 0)
            {
                /* 从 IR 代码数据中提取代码 */
                if (Inst.IrCodeOffset + Inst.IrCodeSize <= static_cast<int32_t>(IrCodeData.Num()))
                {
                    uint8* NewCode = static_cast<uint8*>(FMemory::Malloc(Inst.IrCodeSize));
                    if (NewCode != nullptr)
                    {
                        FMemory::Memcpy(NewCode, IrCodeData.GetData() + Inst.IrCodeOffset, Inst.IrCodeSize);

                        /* 释放旧代码 */
                        if (ExistingMethod->bIsHotUpdate && ExistingMethod->IrCode != nullptr)
                        {
                            FMemory::Free(ExistingMethod->IrCode);
                        }

                        ExistingMethod->IrCode = NewCode;
                        ExistingMethod->IrCodeSize = Inst.IrCodeSize;
                        ExistingMethod->bIsHotUpdate = true;
                        UpdatedCount++;

                        /* 更新虚函数表 */
                        if (ExistingMethod->DeclaringType != nullptr && ExistingMethod->Slot >= 0)
                        {
                            if (ExistingMethod->DeclaringType->VTable.EntryMap.Contains(ExistingMethod->Name))
                            {
                                int32_t SlotIndex = ExistingMethod->DeclaringType->VTable.EntryMap[ExistingMethod->Name];
                                if (SlotIndex < ExistingMethod->DeclaringType->VTable.Slots.Num())
                                {
                                    FIrVTableSlot& Slot = ExistingMethod->DeclaringType->VTable.Slots[SlotIndex];
                                    Slot.Method = ExistingMethod;
                                    Slot.Impl.IrCode = NewCode;
                                    Slot.bIsHotUpdate = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    return UpdatedCount;
}

/**
 * 获取指定泛型方法的所有实例化
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param OutInstantiations 输出实例化条目列表
 * @return 实例化数量
 */
int32_t FIrGenericMethodManager::GetAllInstantiations(
    int32_t GenericMethodDefIndex,
    TArray<FIrGenericInstantiationEntry*>& OutInstantiations)
{
    OutInstantiations.Empty();

    FIrScopeLock Lock(RegistryLock);

    const TArray<FString>* KeyList = MethodDefToInstantiationKeys.Find(GenericMethodDefIndex);
    if (KeyList == nullptr)
    {
        return 0;
    }

    for (const FString& Key : *KeyList)
    {
        FIrGenericInstantiationEntry* Entry = InstantiationRegistry.Find(Key);
        if (Entry != nullptr)
        {
            OutInstantiations.Add(Entry);
        }
    }

    return OutInstantiations.Num();
}

/**
 * 替换 IR 指令中的泛型参数引用
 * 将 IR 指令中的 GenericVar/GenericMVar 替换为具体类型
 * @param IrCode 原始 IR 代码指针
 * @param IrCodeSize 原始 IR 代码大小
 * @param ClassGenericArgs 类级别泛型参数映射（GenericVar 索引→类型索引）
 * @param MethodGenericArgs 方法级别泛型参数映射（GenericMVar 索引→类型索引）
 * @param OutReplacedIrCode 输出替换后的 IR 代码
 * @param OutReplacedIrCodeSize 输出替换后的 IR 代码大小
 * @return true 表示替换成功
 */
bool FIrGenericMethodManager::ReplaceGenericArgs(
    const uint8* IrCode,
    uint32_t IrCodeSize,
    const TMap<int32_t, int32_t>& ClassGenericArgs,
    const TMap<int32_t, int32_t>& MethodGenericArgs,
    TArray<uint8>& OutReplacedIrCode,
    uint32_t& OutReplacedIrCodeSize)
{
    if (IrCode == nullptr || IrCodeSize == 0)
    {
        OutReplacedIrCodeSize = 0;
        return false;
    }

    /* 简化实现：直接拷贝原始 IR 代码
     * 实际实现需要解析 IR 指令格式，识别类型引用操作数，
     * 将 GenericVar/GenericMVar 索引替换为具体类型索引
     * IR 指令格式参考 FIrpInstruction：
     *   - Opcode (2 bytes)
     *   - ResultType (1 byte)
     *   - OperandCount (1 byte)
     *   - Operands[4] (4 * 4 bytes = 16 bytes)
     *   - IntConstant (8 bytes)
     *   - FloatConstant (8 bytes)
     * 总计 36 bytes per instruction
     */
    const uint32_t kInstructionSize = 36;
    uint32_t InstructionCount = IrCodeSize / kInstructionSize;

    OutReplacedIrCode.SetNumUninitialized(IrCodeSize);
    FMemory::Memcpy(OutReplacedIrCode.GetData(), IrCode, IrCodeSize);
    OutReplacedIrCodeSize = IrCodeSize;

    /* 遍历每条指令，检查是否包含泛型参数引用 */
    for (uint32_t i = 0; i < InstructionCount; ++i)
    {
        uint32_t Offset = i * kInstructionSize;

        /* 读取操作码（前2字节） */
        uint16_t Opcode = static_cast<uint16_t>(OutReplacedIrCode[Offset])
            | (static_cast<uint16_t>(OutReplacedIrCode[Offset + 1]) << 8);

        /* 读取操作数数量（第3字节偏移+1，即第4字节） */
        uint8_t OperandCount = OutReplacedIrCode[Offset + 3];

        /* 操作数起始偏移（跳过 Opcode(2) + ResultType(1) + OperandCount(1) = 4） */
        uint32_t OperandsOffset = Offset + 4;

        /* 根据操作码类别判断是否涉及类型引用 */
        uint8_t Category = static_cast<uint8_t>(Opcode >> 8);

        /* 仅处理涉及类型引用的指令类别 */
        if (Category == 0x07 || Category == 0x08 || Category == 0x0A || Category == 0x0B)
        {
            for (uint8_t j = 0; j < OperandCount && j < 4; ++j)
            {
                uint32_t OperandOffset = OperandsOffset + j * 4;

                /* 读取操作数（int32_t，小端序） */
                int32_t OperandValue = static_cast<int32_t>(
                    static_cast<uint32_t>(OutReplacedIrCode[OperandOffset])
                    | (static_cast<uint32_t>(OutReplacedIrCode[OperandOffset + 1]) << 8)
                    | (static_cast<uint32_t>(OutReplacedIrCode[OperandOffset + 2]) << 16)
                    | (static_cast<uint32_t>(OutReplacedIrCode[OperandOffset + 3]) << 24)
                );

                /* 检查操作数是否为泛型参数索引（负值标记） */
                /* 泛型参数索引编码：-(GenericVarIndex + 1) 用于 GenericVar，
                 * -(GenericMVarIndex + 1) - 10000 用于 GenericMVar */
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
                        OutReplacedIrCode[OperandOffset] = static_cast<uint8>(NewValue & 0xFF);
                        OutReplacedIrCode[OperandOffset + 1] = static_cast<uint8>((NewValue >> 8) & 0xFF);
                        OutReplacedIrCode[OperandOffset + 2] = static_cast<uint8>((NewValue >> 16) & 0xFF);
                        OutReplacedIrCode[OperandOffset + 3] = static_cast<uint8>((NewValue >> 24) & 0xFF);
                    }
                }
            }
        }
    }

    return true;
}

/**
 * 验证泛型参数约束
 * 检查给定的泛型参数类型是否满足泛型约束条件
 * @param GenericParamIndex 泛型参数索引
 * @param ArgTypeIndex 实际参数类型索引
 * @param Constraints 泛型约束列表
 * @param OutErrorMsg 输出错误信息（约束不满足时）
 * @return true 表示满足所有约束
 */
bool FIrGenericMethodManager::ValidateConstraints(
    int32_t GenericParamIndex,
    int32_t ArgTypeIndex,
    const TArray<FIrGenericConstraint>& Constraints,
    FString& OutErrorMsg) const
{
    OutErrorMsg.Empty();

    for (const FIrGenericConstraint& Constraint : Constraints)
    {
        /* 仅检查匹配的泛型参数索引 */
        if (Constraint.GenericParamIndex != GenericParamIndex)
        {
            continue;
        }

        /* 检查引用类型约束 */
        if (Constraint.bHasReferenceTypeConstraint)
        {
            if (!SatisfiesReferenceTypeConstraint(ArgTypeIndex))
            {
                OutErrorMsg = FString::Printf(
                    TEXT("泛型参数 %d 不满足引用类型约束（class 约束）"),
                    GenericParamIndex);
                return false;
            }
        }

        /* 检查值类型约束 */
        if (Constraint.bHasValueTypeConstraint)
        {
            if (!SatisfiesValueTypeConstraint(ArgTypeIndex))
            {
                OutErrorMsg = FString::Printf(
                    TEXT("泛型参数 %d 不满足值类型约束（struct 约束）"),
                    GenericParamIndex);
                return false;
            }
        }

        /* 检查默认构造函数约束 */
        if (Constraint.bHasDefaultCtorConstraint)
        {
            if (!SatisfiesDefaultCtorConstraint(ArgTypeIndex))
            {
                OutErrorMsg = FString::Printf(
                    TEXT("泛型参数 %d 不满足默认构造函数约束（new() 约束）"),
                    GenericParamIndex);
                return false;
            }
        }

        /* 检查类型约束 */
        if (Constraint.ConstraintTypeIndex >= 0)
        {
            if (!IsConstraintSatisfied(ArgTypeIndex, Constraint.ConstraintTypeIndex))
            {
                OutErrorMsg = FString::Printf(
                    TEXT("泛型参数 %d 不满足类型约束（约束类型索引 %d）"),
                    GenericParamIndex, Constraint.ConstraintTypeIndex);
                return false;
            }
        }
    }

    return true;
}

/**
 * 注册泛型约束
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param Constraints 泛型约束列表
 */
void FIrGenericMethodManager::RegisterConstraints(
    int32_t GenericMethodDefIndex,
    const TArray<FIrGenericConstraint>& Constraints)
{
    FIrScopeLock Lock(RegistryLock);
    ConstraintMap.Add(GenericMethodDefIndex, Constraints);
}

/**
 * 获取泛型约束
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @return 泛型约束列表
 */
const TArray<FIrGenericConstraint>& FIrGenericMethodManager::GetConstraints(int32_t GenericMethodDefIndex) const
{
    static const TArray<FIrGenericConstraint> EmptyConstraints;
    const TArray<FIrGenericConstraint>* Found = ConstraintMap.Find(GenericMethodDefIndex);
    return (Found != nullptr) ? *Found : EmptyConstraints;
}

/**
 * 清除所有注册信息
 */
void FIrGenericMethodManager::Clear()
{
    FIrScopeLock Lock(RegistryLock);
    InstantiationRegistry.Empty();
    MethodDefToInstantiationKeys.Empty();
    ConstraintMap.Empty();
    Errors.Empty();
    SharingMapping.Empty();
    SharingManager.Clear();
}

/**
 * 获取已注册的泛型实例化方法总数
 */
int32_t FIrGenericMethodManager::GetTotalInstantiationCount() const
{
    FIrScopeLock Lock(RegistryLock);
    return InstantiationRegistry.Num();
}

/**
 * 获取错误信息列表
 */
const TArray<FString>& FIrGenericMethodManager::GetErrors() const
{
    return Errors;
}

/**
 * 生成实例化方法的唯一键
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @return 唯一键字符串
 */
FString FIrGenericMethodManager::MakeInstantiationKey(
    int32_t GenericMethodDefIndex,
    const TArray<int32_t>& GenericArgTypeIndices) const
{
    FString Key = FString::FromInt(GenericMethodDefIndex) + TEXT(":");
    for (int32_t i = 0; i < GenericArgTypeIndices.Num(); ++i)
    {
        if (i > 0)
        {
            Key += TEXT(",");
        }
        Key += FString::FromInt(GenericArgTypeIndices[i]);
    }
    return Key;
}

/**
 * 检查类型是否满足引用类型约束
 * @param ArgTypeIndex 参数类型索引
 * @return true 表示满足引用类型约束
 */
bool FIrGenericMethodManager::SatisfiesReferenceTypeConstraint(int32_t ArgTypeIndex) const
{
    if (MetadataContext == nullptr)
    {
        return false;
    }

    /* 引用类型约束：参数类型必须是类类型，不能是值类型 */
    if (ArgTypeIndex >= 0 && ArgTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[ArgTypeIndex];
        if (TypeDef != nullptr)
        {
            return !TypeDef->bIsValueType;
        }
    }

    return false;
}

/**
 * 检查类型是否满足值类型约束
 * @param ArgTypeIndex 参数类型索引
 * @return true 表示满足值类型约束
 */
bool FIrGenericMethodManager::SatisfiesValueTypeConstraint(int32_t ArgTypeIndex) const
{
    if (MetadataContext == nullptr)
    {
        return false;
    }

    /* 值类型约束：参数类型必须是值类型，且不能是 nullable */
    if (ArgTypeIndex >= 0 && ArgTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[ArgTypeIndex];
        if (TypeDef != nullptr)
        {
            return TypeDef->bIsValueType;
        }
    }

    return false;
}

/**
 * 检查类型是否满足默认构造函数约束
 * @param ArgTypeIndex 参数类型索引
 * @return true 表示满足默认构造函数约束
 */
bool FIrGenericMethodManager::SatisfiesDefaultCtorConstraint(int32_t ArgTypeIndex) const
{
    if (MetadataContext == nullptr)
    {
        return false;
    }

    /* 默认构造函数约束：参数类型必须有公开的无参构造函数 */
    /* 值类型默认满足此约束 */
    if (ArgTypeIndex >= 0 && ArgTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* TypeDef = MetadataContext->TypeDefs[ArgTypeIndex];
        if (TypeDef != nullptr)
        {
            /* 值类型默认有默认构造函数 */
            if (TypeDef->bIsValueType)
            {
                return true;
            }

            /* 引用类型需要检查是否有无参构造函数 */
            for (FIrMethodDef* Method : TypeDef->Methods)
            {
                if (Method != nullptr && Method->Name == TypeDef->Name && Method->ParamCount == 0)
                {
                    return true;
                }
            }
        }
    }

    return false;
}

/**
 * 检查类型是否为指定类型的子类（用于约束类型检查）
 * @param ArgTypeIndex 参数类型索引
 * @param ConstraintTypeIndex 约束类型索引
 * @return true 表示满足约束类型
 */
bool FIrGenericMethodManager::IsConstraintSatisfied(int32_t ArgTypeIndex, int32_t ConstraintTypeIndex) const
{
    if (MetadataContext == nullptr)
    {
        return false;
    }

    /* 相同类型直接满足 */
    if (ArgTypeIndex == ConstraintTypeIndex)
    {
        return true;
    }

    /* 检查参数类型是否为约束类型的子类 */
    if (ArgTypeIndex >= 0 && ArgTypeIndex < MetadataContext->TypeDefs.Num()
        && ConstraintTypeIndex >= 0 && ConstraintTypeIndex < MetadataContext->TypeDefs.Num())
    {
        FIrTypeDef* ArgType = MetadataContext->TypeDefs[ArgTypeIndex];
        FIrTypeDef* ConstraintType = MetadataContext->TypeDefs[ConstraintTypeIndex];

        if (ArgType != nullptr && ConstraintType != nullptr)
        {
            return ArgType->IsSubclassOf(ConstraintType);
        }
    }

    return false;
}

/**
 * 获取泛型共享管理器
 * @return 泛型共享管理器引用
 */
FIrGenericSharingManager& FIrGenericMethodManager::GetSharingManager()
{
    return SharingManager;
}

/**
 * 获取泛型共享管理器（const 版本）
 * @return 泛型共享管理器常引用
 */
const FIrGenericSharingManager& FIrGenericMethodManager::GetSharingManager() const
{
    return SharingManager;
}

/**
 * 注册泛型共享映射
 * 记录实例化方法到共享方法的映射关系
 * @param InstantiationKey 实例化方法的唯一键
 * @param SharedMethod 共享方法定义指针
 */
void FIrGenericMethodManager::RegisterSharingMapping(const FString& InstantiationKey, FIrMethodDef* SharedMethod)
{
    if (InstantiationKey.IsEmpty() || SharedMethod == nullptr)
    {
        return;
    }

    FIrScopeLock Lock(RegistryLock);
    SharingMapping.Add(InstantiationKey, SharedMethod);
}

/**
 * 查找泛型共享映射
 * 根据实例化方法的唯一键查找对应的共享方法
 * @param InstantiationKey 实例化方法的唯一键
 * @return 共享方法定义指针，未找到返回 nullptr
 */
FIrMethodDef* FIrGenericMethodManager::FindSharingMapping(const FString& InstantiationKey) const
{
    FIrScopeLock Lock(RegistryLock);

    FIrMethodDef* const* Found = SharingMapping.Find(InstantiationKey);
    if (Found != nullptr)
    {
        return *Found;
    }

    return nullptr;
}

/**
 * 获取或创建泛型方法实例化
 * 集成 AOT 泛型补充机制：
 *   1. 先检查是否已有实例化（缓存命中）
 *   2. 如果没有，检查是否是 AOT 泛型方法
 *   3. 如果是 AOT 泛型方法，委托给 AotGenericSupplement 处理
 *   4. 如果是热更新泛型方法，使用原有逻辑
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @param MethodArgTypeIndices 方法级别泛型参数类型索引列表（可为空）
 * @return 实例化后的 FIrMethodDef 指针，失败返回 nullptr
 */
FIrMethodDef* FIrGenericMethodManager::GetOrCreateGenericMethod(
    int32_t GenericMethodDefIndex,
    const TArray<int32_t>& GenericArgTypeIndices,
    const TArray<int32_t>& MethodArgTypeIndices)
{
    /* 步骤 1：先检查是否已有实例化（缓存命中） */
    FIrMethodDef* ExistingMethod = FindGenericInstantiation(GenericMethodDefIndex, GenericArgTypeIndices);
    if (ExistingMethod != nullptr)
    {
        return ExistingMethod;
    }

    /* 步骤 2：检查是否是 AOT 泛型方法 */
    if (AotGenericSupplementPtr != nullptr && AotGenericSupplementPtr->IsAotGenericMethod(GenericMethodDefIndex))
    {
        /* 步骤 3：如果是 AOT 泛型方法，委托给 AotGenericSupplement 处理 */
        FIrGenericSupplementResult Result = AotGenericSupplementPtr->RequestMethodInstantiation(
            GenericMethodDefIndex, GenericArgTypeIndices, MethodArgTypeIndices);

        if (Result.bSuccess)
        {
            /* 从元数据上下文获取实例化后的方法定义 */
            if (MetadataContext != nullptr
                && Result.InstantiatedMethodId >= 0
                && Result.InstantiatedMethodId < MetadataContext->MethodDefs.Num())
            {
                FIrMethodDef* InstantiatedMethod = MetadataContext->MethodDefs[Result.InstantiatedMethodId];
                if (InstantiatedMethod != nullptr)
                {
                    /* 将补充的实例化方法注册到泛型方法管理器，便于后续缓存命中 */
                    RegisterGenericInstantiation(GenericMethodDefIndex, GenericArgTypeIndices, InstantiatedMethod);
                    return InstantiatedMethod;
                }
            }
        }
        else
        {
            Errors.Add(FString::Printf(
                TEXT("GetOrCreateGenericMethod: AOT 泛型方法补充失败，方法索引 %d，错误：%s"),
                GenericMethodDefIndex, *Result.ErrorMessage));
        }

        return nullptr;
    }

    /* 步骤 4：如果是热更新泛型方法，使用原有逻辑 */
    /* 查找泛型方法定义 */
    if (MetadataContext == nullptr
        || GenericMethodDefIndex < 0
        || GenericMethodDefIndex >= MetadataContext->MethodDefs.Num())
    {
        Errors.Add(FString::Printf(
            TEXT("GetOrCreateGenericMethod: 泛型方法定义索引 %d 无效"),
            GenericMethodDefIndex));
        return nullptr;
    }

    FIrMethodDef* GenericMethodDef = MetadataContext->MethodDefs[GenericMethodDefIndex];
    if (GenericMethodDef == nullptr)
    {
        Errors.Add(FString::Printf(
            TEXT("GetOrCreateGenericMethod: 泛型方法定义为空，索引 %d"),
            GenericMethodDefIndex));
        return nullptr;
    }

    /* 创建实例化方法定义 */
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

    /* 复制并替换 IR 代码中的泛型参数引用 */
    if (GenericMethodDef->IrCode != nullptr && GenericMethodDef->IrCodeSize > 0)
    {
        /* 构建类级别泛型参数映射 */
        TMap<int32_t, int32_t> ClassGenericArgs;
        for (int32_t i = 0; i < GenericArgTypeIndices.Num(); ++i)
        {
            ClassGenericArgs.Add(i, GenericArgTypeIndices[i]);
        }

        /* 构建方法级别泛型参数映射 */
        TMap<int32_t, int32_t> MethodGenericArgs;
        for (int32_t i = 0; i < MethodArgTypeIndices.Num(); ++i)
        {
            MethodGenericArgs.Add(i, MethodArgTypeIndices[i]);
        }

        /* 替换 IR 代码中的泛型参数引用 */
        TArray<uint8> ReplacedIrCode;
        uint32_t ReplacedIrCodeSize = 0;
        bool bReplaceResult = ReplaceGenericArgs(
            GenericMethodDef->IrCode, GenericMethodDef->IrCodeSize,
            ClassGenericArgs, MethodGenericArgs,
            ReplacedIrCode, ReplacedIrCodeSize);

        if (bReplaceResult && ReplacedIrCode.Num() > 0)
        {
            /* 分配 IR 代码内存 */
            uint8* NewCode = static_cast<uint8*>(FMemory::Malloc(ReplacedIrCodeSize));
            if (NewCode != nullptr)
            {
                FMemory::Memcpy(NewCode, ReplacedIrCode.GetData(), ReplacedIrCodeSize);
                InstantiatedMethod->IrCode = NewCode;
                InstantiatedMethod->IrCodeSize = ReplacedIrCodeSize;
            }
        }
        else
        {
            InstantiatedMethod->IrCode = nullptr;
            InstantiatedMethod->IrCodeSize = 0;
        }
    }
    else
    {
        InstantiatedMethod->IrCode = nullptr;
        InstantiatedMethod->IrCodeSize = 0;
    }

    /* 注册实例化方法到注册表 */
    RegisterGenericInstantiation(GenericMethodDefIndex, GenericArgTypeIndices, InstantiatedMethod);

    return InstantiatedMethod;
}

/**
 * 设置 AOT 泛型补充管理器
 * @param InAotSupplement AOT 泛型补充管理器指针
 */
void FIrGenericMethodManager::SetAotGenericSupplement(FIrAotGenericSupplement* InAotSupplement)
{
    FIrScopeLock Lock(RegistryLock);
    AotGenericSupplementPtr = InAotSupplement;
}

/**
 * 获取 AOT 泛型补充管理器
 * @return AOT 泛型补充管理器指针
 */
FIrAotGenericSupplement* FIrGenericMethodManager::GetAotGenericSupplement() const
{
    FIrScopeLock Lock(RegistryLock);
    return AotGenericSupplementPtr;
}
