#include "GenericHotUpdateCompiler.h"
#include "IrSerializer.h"

/**
 * 构造函数
 */
FIrGenericHotUpdateCompiler::FIrGenericHotUpdateCompiler()
{
}

/**
 * 析构函数
 */
FIrGenericHotUpdateCompiler::~FIrGenericHotUpdateCompiler()
{
}

/**
 * 设置基线泛型实例化信息
 * 从 AOT 代码中收集所有已实例化的泛型方法
 * @param BaselineInstantiations 基线泛型实例化信息列表
 */
void FIrGenericHotUpdateCompiler::SetBaselineInstantiations(
    const TArray<FIrGenericInstantiationInfo>& BaselineInstantiations)
{
    this->BaselineInstantiations = BaselineInstantiations;
}

/**
 * 收集泛型实例化信息
 * 从当前类型定义和方法定义中收集所有泛型方法的实例化信息
 * @param TypeDefs 当前所有类型定义
 * @param MethodDefs 当前所有方法定义
 * @param OutInstantiations 输出泛型实例化信息列表
 * @return 收集到的泛型实例化数量
 */
int32_t FIrGenericHotUpdateCompiler::CollectGenericInstantiations(
    const TArray<FIrpTypeDefinition>& TypeDefs,
    const TArray<FIrpMethodDefinition>& MethodDefs,
    TArray<FIrGenericInstantiationInfo>& OutInstantiations)
{
    OutInstantiations.Empty();

    /* 遍历所有类型定义，查找泛型类型 */
    for (const FIrpTypeDefinition& TypeDef : TypeDefs)
    {
        /* 跳过非泛型类型 */
        if (TypeDef.GenericArgIndices.Num() == 0)
        {
            continue;
        }

        /* 遍历该类型的方法，查找泛型方法 */
        for (int32_t MethodIdx : TypeDef.MethodIndices)
        {
            if (MethodIdx < 0 || MethodIdx >= MethodDefs.Num())
            {
                continue;
            }

            const FIrpMethodDefinition& MethodDef = MethodDefs[MethodIdx];

            /* 检查方法是否为泛型方法（声明类型的泛型参数数量 > 0） */
            if (IsGenericMethod(MethodDef, TypeDefs))
            {
                /* 从基线实例化信息中查找该泛型方法的所有实例化 */
                for (const FIrGenericInstantiationInfo& BaselineInst : BaselineInstantiations)
                {
                    if (BaselineInst.GenericMethodDefIndex == MethodIdx)
                    {
                        OutInstantiations.Add(BaselineInst);
                    }
                }
            }
        }
    }

    return OutInstantiations.Num();
}

/**
 * 检测泛型方法变更
 * 对比基线和当前泛型方法定义，检测哪些泛型方法发生了变更
 * @param BaselineMethodDefs 基线方法定义列表
 * @param CurrentMethodDefs 当前方法定义列表
 * @param CurrentMethods 当前 IR 方法列表
 * @param BaselineMethods 基线 IR 方法列表
 * @param OutChanges 输出泛型方法变更信息列表
 * @return 发生变更的泛型方法数量
 */
int32_t FIrGenericHotUpdateCompiler::DetectGenericMethodChanges(
    const TArray<FIrpMethodDefinition>& BaselineMethodDefs,
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    const TArray<FIrpMethod>& CurrentMethods,
    const TArray<FIrpMethod>& BaselineMethods,
    TArray<FIrGenericMethodChangeInfo>& OutChanges)
{
    OutChanges.Empty();

    /* 遍历基线泛型实例化信息，检测变更 */
    for (const FIrGenericInstantiationInfo& BaselineInst : BaselineInstantiations)
    {
        int32_t MethodIdx = BaselineInst.GenericMethodDefIndex;

        /* 边界检查 */
        if (MethodIdx < 0 || MethodIdx >= CurrentMethodDefs.Num())
        {
            /* 基线方法在当前版本中不存在，标记为删除 */
            FIrGenericMethodChangeInfo ChangeInfo;
            ChangeInfo.GenericMethodDefIndex = MethodIdx;
            ChangeInfo.ChangeType = EIrGenericMethodChangeType::Deleted;
            OutChanges.Add(ChangeInfo);
            continue;
        }

        /* 检查方法是否存在于基线中 */
        if (MethodIdx >= BaselineMethodDefs.Num())
        {
            /* 当前方法在基线中不存在，标记为新增 */
            FIrGenericMethodChangeInfo ChangeInfo;
            ChangeInfo.GenericMethodDefIndex = MethodIdx;
            ChangeInfo.ChangeType = EIrGenericMethodChangeType::Added;

            /* 收集实例化信息 */
            for (const FIrGenericInstantiationInfo& Inst : BaselineInstantiations)
            {
                if (Inst.GenericMethodDefIndex == MethodIdx)
                {
                    ChangeInfo.Instantiations.Add(Inst);
                }
            }

            OutChanges.Add(ChangeInfo);
            continue;
        }

        /* 计算基线和当前方法签名哈希，对比是否变更 */
        const FIrpMethodDefinition& BaselineDef = BaselineMethodDefs[MethodIdx];
        const FIrpMethodDefinition& CurrentDef = CurrentMethodDefs[MethodIdx];

        /* 获取对应的 IR 方法 */
        const FIrpMethod* BaselineMethod = nullptr;
        const FIrpMethod* CurrentMethod = nullptr;

        if (MethodIdx < BaselineMethods.Num())
        {
            BaselineMethod = &BaselineMethods[MethodIdx];
        }
        if (MethodIdx < CurrentMethods.Num())
        {
            CurrentMethod = &CurrentMethods[MethodIdx];
        }

        /* 比较方法签名哈希 */
        uint64_t BaselineHash = 0;
        uint64_t CurrentHash = 0;

        if (BaselineMethod != nullptr)
        {
            BaselineHash = ComputeMethodSignatureHash(BaselineDef, *BaselineMethod);
        }
        if (CurrentMethod != nullptr)
        {
            CurrentHash = ComputeMethodSignatureHash(CurrentDef, *CurrentMethod);
        }

        if (BaselineHash != CurrentHash)
        {
            /* 方法定义发生变更 */
            FIrGenericMethodChangeInfo ChangeInfo;
            ChangeInfo.GenericMethodDefIndex = MethodIdx;
            ChangeInfo.ChangeType = EIrGenericMethodChangeType::DefinitionChanged;

            /* 收集该泛型方法的所有实例化信息 */
            for (const FIrGenericInstantiationInfo& Inst : BaselineInstantiations)
            {
                if (Inst.GenericMethodDefIndex == MethodIdx)
                {
                    ChangeInfo.Instantiations.Add(Inst);
                }
            }

            OutChanges.Add(ChangeInfo);
        }
    }

    return OutChanges.Num();
}

/**
 * 生成泛型补丁
 * 为变更的泛型方法生成所有实例化版本的 IR 代码
 * @param Changes 泛型方法变更信息
 * @param CurrentMethodDefs 当前方法定义列表
 * @param CurrentMethods 当前 IR 方法列表
 * @param TypeTable 类型表
 * @param OutSerializedChanges 输出序列化泛型方法变更记录
 * @param OutSerializedInstantiations 输出序列化泛型实例化记录
 * @param OutGenericArgTypePool 输出泛型参数类型索引池
 * @param OutPatchIrCode 输出补丁 IR 代码数据
 * @return true 表示生成成功
 */
bool FIrGenericHotUpdateCompiler::GenerateGenericPatch(
    const TArray<FIrGenericMethodChangeInfo>& Changes,
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    const TArray<FIrpMethod>& CurrentMethods,
    const TArray<FIrpTypeInfo>& TypeTable,
    TArray<FIrpSerializedGenericMethodChange>& OutSerializedChanges,
    TArray<FIrpSerializedGenericInstantiation>& OutSerializedInstantiations,
    TArray<int32_t>& OutGenericArgTypePool,
    TArray<uint8>& OutPatchIrCode)
{
    OutSerializedChanges.Empty();
    OutSerializedInstantiations.Empty();
    OutGenericArgTypePool.Empty();
    OutPatchIrCode.Empty();

    for (const FIrGenericMethodChangeInfo& Change : Changes)
    {
        /* 跳过无变更的泛型方法 */
        if (Change.ChangeType == EIrGenericMethodChangeType::None)
        {
            continue;
        }

        FIrpSerializedGenericMethodChange SerializedChange;
        SerializedChange.GenericMethodDefIndex = Change.GenericMethodDefIndex;
        SerializedChange.ChangeType = Change.ChangeType;
        SerializedChange.InstantiationStartIndex = OutSerializedInstantiations.Num();
        SerializedChange.InstantiationCount = Change.Instantiations.Num();

        /* 为每个实例化生成 IR 代码 */
        for (const FIrGenericInstantiationInfo& Inst : Change.Instantiations)
        {
            FIrpSerializedGenericInstantiation SerializedInst;
            SerializedInst.GenericMethodDefIndex = Inst.GenericMethodDefIndex;
            SerializedInst.GenericArgStartIndex = OutGenericArgTypePool.Num();
            SerializedInst.GenericArgCount = Inst.GenericArgTypeIndices.Num();

            /* 将泛型参数类型索引添加到池中 */
            for (int32_t TypeIdx : Inst.GenericArgTypeIndices)
            {
                OutGenericArgTypePool.Add(TypeIdx);
            }

            /* 为实例化方法生成 IR 代码 */
            if (Change.ChangeType == EIrGenericMethodChangeType::DefinitionChanged
                || Change.ChangeType == EIrGenericMethodChangeType::ConstraintChanged)
            {
                FIrpMethod InstantiatedMethod;
                bool bSuccess = InstantiateGenericMethod(
                    Change.GenericMethodDefIndex,
                    Inst,
                    CurrentMethods,
                    TypeTable,
                    InstantiatedMethod);

                if (bSuccess)
                {
                    /* 序列化实例化方法的 IR 代码 */
                    int32_t IrCodeStartOffset = OutPatchIrCode.Num();

                    /* 将 IR 指令序列化为字节码 */
                    const int32_t kInstructionSize = 36;
                    int32_t TotalIrCodeSize = InstantiatedMethod.Instructions.Num() * kInstructionSize;
                    OutPatchIrCode.AddUninitialized(TotalIrCodeSize);

                    for (int32_t i = 0; i < InstantiatedMethod.Instructions.Num(); ++i)
                    {
                        const FIrpInstruction& Instr = InstantiatedMethod.Instructions[i];
                        int32_t Offset = IrCodeStartOffset + i * kInstructionSize;

                        /* 写入操作码（2字节，小端序） */
                        uint16_t OpcodeVal = static_cast<uint16_t>(Instr.Opcode);
                        OutPatchIrCode[Offset] = static_cast<uint8>(OpcodeVal & 0xFF);
                        OutPatchIrCode[Offset + 1] = static_cast<uint8>((OpcodeVal >> 8) & 0xFF);

                        /* 写入结果类型（1字节） */
                        OutPatchIrCode[Offset + 2] = static_cast<uint8>(Instr.ResultType);

                        /* 写入操作数数量（1字节） */
                        OutPatchIrCode[Offset + 3] = Instr.OperandCount;

                        /* 写入操作数（4 * 4字节） */
                        for (int32_t j = 0; j < 4; ++j)
                        {
                            int32_t OperandOffset = Offset + 4 + j * 4;
                            int32_t OperandVal = Instr.Operands[j];
                            OutPatchIrCode[OperandOffset] = static_cast<uint8>(OperandVal & 0xFF);
                            OutPatchIrCode[OperandOffset + 1] = static_cast<uint8>((OperandVal >> 8) & 0xFF);
                            OutPatchIrCode[OperandOffset + 2] = static_cast<uint8>((OperandVal >> 16) & 0xFF);
                            OutPatchIrCode[OperandOffset + 3] = static_cast<uint8>((OperandVal >> 24) & 0xFF);
                        }

                        /* 写入整数常量（8字节） */
                        int64_t IntConstVal = Instr.IntConstant;
                        FMemory::Memcpy(&OutPatchIrCode[Offset + 20], &IntConstVal, sizeof(int64_t));

                        /* 写入浮点常量（8字节） */
                        double FloatConstVal = Instr.FloatConstant;
                        FMemory::Memcpy(&OutPatchIrCode[Offset + 28], &FloatConstVal, sizeof(double));
                    }

                    SerializedInst.IrCodeOffset = IrCodeStartOffset;
                    SerializedInst.IrCodeSize = TotalIrCodeSize;
                    SerializedInst.InstantiatedMethodDefIndex = -1; /* 运行时生成 */
                }
                else
                {
                    SerializedInst.IrCodeOffset = -1;
                    SerializedInst.IrCodeSize = 0;
                    SerializedInst.InstantiatedMethodDefIndex = -1;
                }
            }
            else
            {
                /* 新增或删除的泛型方法，不需要生成实例化 IR 代码 */
                SerializedInst.IrCodeOffset = -1;
                SerializedInst.IrCodeSize = 0;
                SerializedInst.InstantiatedMethodDefIndex = -1;
            }

            OutSerializedInstantiations.Add(SerializedInst);
        }

        OutSerializedChanges.Add(SerializedChange);
    }

    return OutSerializedChanges.Num() > 0 || OutSerializedInstantiations.Num() > 0;
}

/**
 * 序列化泛型信息到补丁 DLL
 * 将泛型方法变更记录和实例化信息写入补丁 DLL 的二进制数据
 * @param SerializedChanges 序列化泛型方法变更记录
 * @param SerializedInstantiations 序列化泛型实例化记录
 * @param GenericArgTypePool 泛型参数类型索引池
 * @param PatchIrCode 补丁 IR 代码数据
 * @param OutData 输出二进制数据
 * @return true 表示序列化成功
 */
bool FIrGenericHotUpdateCompiler::SerializeGenericInfo(
    const TArray<FIrpSerializedGenericMethodChange>& SerializedChanges,
    const TArray<FIrpSerializedGenericInstantiation>& SerializedInstantiations,
    const TArray<int32_t>& GenericArgTypePool,
    const TArray<uint8>& PatchIrCode,
    TArray<uint8>& OutData)
{
    OutData.Empty();

    /* 计算总大小 */
    int32_t TotalSize = 0;

    /* 泛型方法变更记录数量（4字节） */
    TotalSize += sizeof(int32_t);
    /* 泛型方法变更记录数组 */
    TotalSize += SerializedChanges.Num() * sizeof(FIrpSerializedGenericMethodChange);
    /* 泛型实例化记录数量（4字节） */
    TotalSize += sizeof(int32_t);
    /* 泛型实例化记录数组 */
    TotalSize += SerializedInstantiations.Num() * sizeof(FIrpSerializedGenericInstantiation);
    /* 泛型参数类型索引池数量（4字节） */
    TotalSize += sizeof(int32_t);
    /* 泛型参数类型索引池 */
    TotalSize += GenericArgTypePool.Num() * sizeof(int32_t);
    /* 补丁 IR 代码大小（4字节） */
    TotalSize += sizeof(int32_t);
    /* 补丁 IR 代码数据 */
    TotalSize += PatchIrCode.Num();

    OutData.SetNumUninitialized(TotalSize);
    int32_t Offset = 0;

    /* 写入泛型方法变更记录数量 */
    int32_t ChangeCount = SerializedChanges.Num();
    FMemory::Memcpy(&OutData[Offset], &ChangeCount, sizeof(int32_t));
    Offset += sizeof(int32_t);

    /* 写入泛型方法变更记录数组 */
    if (SerializedChanges.Num() > 0)
    {
        int32_t ChangeDataSize = SerializedChanges.Num() * sizeof(FIrpSerializedGenericMethodChange);
        FMemory::Memcpy(&OutData[Offset], SerializedChanges.GetData(), ChangeDataSize);
        Offset += ChangeDataSize;
    }

    /* 写入泛型实例化记录数量 */
    int32_t InstCount = SerializedInstantiations.Num();
    FMemory::Memcpy(&OutData[Offset], &InstCount, sizeof(int32_t));
    Offset += sizeof(int32_t);

    /* 写入泛型实例化记录数组 */
    if (SerializedInstantiations.Num() > 0)
    {
        int32_t InstDataSize = SerializedInstantiations.Num() * sizeof(FIrpSerializedGenericInstantiation);
        FMemory::Memcpy(&OutData[Offset], SerializedInstantiations.GetData(), InstDataSize);
        Offset += InstDataSize;
    }

    /* 写入泛型参数类型索引池数量 */
    int32_t PoolCount = GenericArgTypePool.Num();
    FMemory::Memcpy(&OutData[Offset], &PoolCount, sizeof(int32_t));
    Offset += sizeof(int32_t);

    /* 写入泛型参数类型索引池 */
    if (GenericArgTypePool.Num() > 0)
    {
        int32_t PoolDataSize = GenericArgTypePool.Num() * sizeof(int32_t);
        FMemory::Memcpy(&OutData[Offset], GenericArgTypePool.GetData(), PoolDataSize);
        Offset += PoolDataSize;
    }

    /* 写入补丁 IR 代码大小 */
    int32_t IrCodeSize = PatchIrCode.Num();
    FMemory::Memcpy(&OutData[Offset], &IrCodeSize, sizeof(int32_t));
    Offset += sizeof(int32_t);

    /* 写入补丁 IR 代码数据 */
    if (PatchIrCode.Num() > 0)
    {
        FMemory::Memcpy(&OutData[Offset], PatchIrCode.GetData(), PatchIrCode.Num());
        Offset += PatchIrCode.Num();
    }

    return true;
}

/**
 * 为变更的泛型方法生成实例化版本的 IR 代码
 * 使用泛型替换器将泛型参数替换为具体类型，生成实例化方法的 IR 代码
 * @param GenericMethodDefIndex 泛型方法定义索引
 * @param Instantiation 实例化信息
 * @param CurrentMethods 当前 IR 方法列表
 * @param TypeTable 类型表
 * @param OutMethod 输出实例化后的 IR 方法
 * @return true 表示生成成功
 */
bool FIrGenericHotUpdateCompiler::InstantiateGenericMethod(
    int32_t GenericMethodDefIndex,
    const FIrGenericInstantiationInfo& Instantiation,
    const TArray<FIrpMethod>& CurrentMethods,
    const TArray<FIrpTypeInfo>& TypeTable,
    FIrpMethod& OutMethod)
{
    /* 查找泛型方法的 IR 代码 */
    if (GenericMethodDefIndex < 0 || GenericMethodDefIndex >= CurrentMethods.Num())
    {
        Errors.Add(FString::Printf(
            TEXT("InstantiateGenericMethod: 泛型方法定义索引 %d 超出范围"),
            GenericMethodDefIndex));
        return false;
    }

    const FIrpMethod& GenericMethod = CurrentMethods[GenericMethodDefIndex];

    /* 构建泛型参数映射 */
    TMap<int32_t, FIrpTypeInfo> ClassArgs;
    TMap<int32_t, FIrpTypeInfo> MethodArgs;
    BuildGenericArgMappings(Instantiation.GenericArgTypeIndices, TypeTable, ClassArgs, MethodArgs);

    /* 创建泛型替换器 */
    FIrGenericReplacer Replacer;
    Replacer.SetClassGenericArgs(ClassArgs);
    Replacer.SetMethodGenericArgs(MethodArgs);

    /* 替换 IR 方法体中的泛型参数引用 */
    OutMethod = Replacer.ReplaceIrMethod(GenericMethod, TypeTable);

    return true;
}

/**
 * 计算方法签名哈希
 * 用于检测泛型方法定义是否发生变更
 * @param MethodDef 方法定义
 * @param Method IR 方法
 * @return 方法签名哈希值
 */
uint64_t FIrGenericHotUpdateCompiler::ComputeMethodSignatureHash(
    const FIrpMethodDefinition& MethodDef,
    const FIrpMethod& Method)
{
    /* 使用简单的哈希算法组合方法签名信息 */
    uint64_t Hash = 0;

    /* 方法名哈希 */
    Hash ^= static_cast<uint64_t>(GetTypeHash(MethodDef.NameStringRef)) * 2654435761ULL;

    /* 声明类型哈希 */
    Hash ^= static_cast<uint64_t>(MethodDef.DeclaringTypeIndex) * 40503ULL;

    /* 返回类型哈希 */
    Hash ^= static_cast<uint64_t>(MethodDef.ReturnTypeIndex) * 24611ULL;

    /* 参数数量哈希 */
    Hash ^= static_cast<uint64_t>(MethodDef.ParamCount) * 33619ULL;

    /* 参数类型哈希 */
    for (int32_t TypeIdx : MethodDef.ParameterTypeIndices)
    {
        Hash ^= static_cast<uint64_t>(TypeIdx) * 57601ULL;
    }

    /* 方法标志哈希 */
    Hash ^= static_cast<uint64_t>(MethodDef.Flags) * 65521ULL;

    /* 指令数量哈希（检测方法体变更） */
    Hash ^= static_cast<uint64_t>(Method.Instructions.Num()) * 41209ULL;

    /* 指令内容哈希 */
    for (int32_t i = 0; i < Method.Instructions.Num(); ++i)
    {
        const FIrpInstruction& Instr = Method.Instructions[i];
        Hash ^= static_cast<uint64_t>(static_cast<uint16_t>(Instr.Opcode)) * 7789ULL;
        Hash ^= static_cast<uint64_t>(Instr.OperandCount) * 8209ULL;
        for (uint8_t j = 0; j < Instr.OperandCount && j < 4; ++j)
        {
            Hash ^= static_cast<uint64_t>(Instr.Operands[j]) * 104729ULL;
        }
    }

    return Hash;
}

/**
 * 获取错误信息列表
 */
const TArray<FString>& FIrGenericHotUpdateCompiler::GetErrors() const
{
    return Errors;
}

/**
 * 判断方法是否为泛型方法
 * 检查方法定义是否包含泛型参数
 * @param MethodDef 方法定义
 * @param TypeDefs 类型定义列表
 * @return true 表示为泛型方法
 */
bool FIrGenericHotUpdateCompiler::IsGenericMethod(
    const FIrpMethodDefinition& MethodDef,
    const TArray<FIrpTypeDefinition>& TypeDefs) const
{
    /* 检查声明类型是否为泛型类型 */
    int32_t DeclTypeIdx = MethodDef.DeclaringTypeIndex;
    if (DeclTypeIdx < 0 || DeclTypeIdx >= TypeDefs.Num())
    {
        return false;
    }

    const FIrpTypeDefinition& DeclType = TypeDefs[DeclTypeIdx];

    /* 如果声明类型有泛型参数，则该方法为泛型方法 */
    return DeclType.GenericArgIndices.Num() > 0;
}

/**
 * 构建泛型参数映射
 * 从泛型参数类型索引列表构建泛型替换器所需的映射
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @param TypeTable 类型表
 * @param OutClassArgs 输出类级别泛型参数映射
 * @param OutMethodArgs 输出方法级别泛型参数映射
 */
void FIrGenericHotUpdateCompiler::BuildGenericArgMappings(
    const TArray<int32_t>& GenericArgTypeIndices,
    const TArray<FIrpTypeInfo>& TypeTable,
    TMap<int32_t, FIrpTypeInfo>& OutClassArgs,
    TMap<int32_t, FIrpTypeInfo>& OutMethodArgs)
{
    OutClassArgs.Empty();
    OutMethodArgs.Empty();

    for (int32_t i = 0; i < GenericArgTypeIndices.Num(); ++i)
    {
        int32_t TypeIdx = GenericArgTypeIndices[i];
        if (TypeIdx < 0 || TypeIdx >= TypeTable.Num())
        {
            continue;
        }

        const FIrpTypeInfo& TypeInfo = TypeTable[TypeIdx];

        /* 根据类型种类决定映射到类级别还是方法级别 */
        if (TypeInfo.TypeKind == EIrpTypeKind::GenericVar)
        {
            /* 类级别泛型参数：将索引 i 映射到具体类型 */
            OutClassArgs.Add(i, TypeInfo);
        }
        else if (TypeInfo.TypeKind == EIrpTypeKind::GenericMVar)
        {
            /* 方法级别泛型参数：将索引 i 映射到具体类型 */
            OutMethodArgs.Add(i, TypeInfo);
        }
        else
        {
            /* 具体类型，映射到类级别泛型参数位置 */
            OutClassArgs.Add(i, TypeInfo);
        }
    }
}
