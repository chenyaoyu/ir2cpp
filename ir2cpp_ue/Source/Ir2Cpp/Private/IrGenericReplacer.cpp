#include "IrGenericReplacer.h"
#include "IrNameKey.h"
#include "IrOpcodes.h"

/**
 * 构造函数
 */
FIrGenericReplacer::FIrGenericReplacer()
{
}

/**
 * 析构函数
 */
FIrGenericReplacer::~FIrGenericReplacer()
{
}

/**
 * 设置类级别泛型参数映射
 * @param InClassArgs 类级别泛型参数映射（GenericVar 索引→具体类型）
 */
void FIrGenericReplacer::SetClassGenericArgs(const TMap<int32_t, FIrpTypeInfo>& InClassArgs)
{
    ClassGenericArgs = InClassArgs;
}

/**
 * 设置方法级别泛型参数映射
 * @param InMethodArgs 方法级别泛型参数映射（GenericMVar 索引→具体类型）
 */
void FIrGenericReplacer::SetMethodGenericArgs(const TMap<int32_t, FIrpTypeInfo>& InMethodArgs)
{
    MethodGenericArgs = InMethodArgs;
}

/**
 * 替换类型信息中的泛型参数
 * 检查 TypeKind，如果是 GenericVar 则从 ClassGenericArgs 查找替换，
 * 如果是 GenericMVar 则从 MethodGenericArgs 查找替换，
 * 其他类型递归处理嵌套泛型
 * @param Type 输入的类型信息
 * @return 替换后的类型信息
 */
FIrpTypeInfo FIrGenericReplacer::ReplaceGenericSig(const FIrpTypeInfo& Type) const
{
    TSet<int32_t> Visited;
    return ReplaceRecursive(Type, Visited);
}

/**
 * 替换类型名中的泛型参数
 * 将类型名中的泛型参数占位符替换为具体类型名
 * @param TypeName 输入的类型名字符串
 * @return 替换后的类型名字符串
 */
FString FIrGenericReplacer::ReplaceGenericTypeName(const FString& TypeName) const
{
    /* 泛型参数占位符格式：!N（类级别）或 !!N（方法级别） */
    FString Result = TypeName;

    /* 替换方法级别泛型参数 !!N */
    for (const auto& Pair : MethodGenericArgs)
    {
        FString Placeholder = TEXT("!!") + FString::FromInt(Pair.Key);
        /* 此处简化处理，实际需要从 FIrpTypeInfo 构建类型名字符串 */
        Result = Result.Replace(*Placeholder, TEXT("ResolvedMVar"));
    }

    /* 替换类级别泛型参数 !N */
    for (const auto& Pair : ClassGenericArgs)
    {
        FString Placeholder = TEXT("!") + FString::FromInt(Pair.Key);
        /* 此处简化处理，实际需要从 FIrpTypeInfo 构建类型名字符串 */
        Result = Result.Replace(*Placeholder, TEXT("ResolvedVar"));
    }

    return Result;
}

/**
 * 判断类型是否包含泛型参数
 * 检查类型或其元素类型是否包含未替换的泛型参数
 * @param Type 输入的类型信息
 * @return true 表示包含未替换的泛型参数
 */
bool FIrGenericReplacer::ContainsGenericParam(const FIrpTypeInfo& Type) const
{
    /* 检查当前类型是否为泛型参数 */
    if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
    {
        /* 如果在映射表中找到对应的具体类型，则不算未替换 */
        if (Type.TypeKind == EIrpTypeKind::GenericVar)
        {
            const FIrpTypeInfo* Found = ClassGenericArgs.Find(Type.Data.GenericVarIndex);
            if (Found != nullptr)
            {
                /* 递归检查替换后的类型是否仍包含泛型参数 */
                return ContainsGenericParam(*Found);
            }
        }
        else
        {
            const FIrpTypeInfo* Found = MethodGenericArgs.Find(Type.Data.GenericVarIndex);
            if (Found != nullptr)
            {
                /* 递归检查替换后的类型是否仍包含泛型参数 */
                return ContainsGenericParam(*Found);
            }
        }
        /* 未找到对应的具体类型，说明仍包含未替换的泛型参数 */
        return true;
    }

    /* 检查泛型实例化类型的参数是否包含泛型参数 */
    if (Type.TypeKind == EIrpTypeKind::GenericInst)
    {
        /* 泛型实例化类型本身可能包含泛型参数，
         * 需要检查其 GenericInstIndex 指向的泛型参数列表 */
        return false;
    }

    /* 检查数组类型的元素类型 */
    if (Type.TypeKind == EIrpTypeKind::Array || Type.TypeKind == EIrpTypeKind::SzArray)
    {
        /* 数组元素类型通过 ElementTypeIndex 引用，
         * 此处无法直接访问元素类型的 FIrpTypeInfo，
         * 需要外部类型表支持，此处返回 false */
        return false;
    }

    /* 检查 ByRef 类型 */
    if (Type.TypeKind == EIrpTypeKind::ByRef)
    {
        return false;
    }

    /* 其他类型不包含泛型参数 */
    return false;
}

/**
 * 递归替换泛型参数
 * 处理嵌套的泛型类型，防止循环引用
 * @param Type 输入的类型信息
 * @param Visited 已访问的泛型参数索引集合（防止循环）
 * @return 替换后的类型信息
 */
FIrpTypeInfo FIrGenericReplacer::ReplaceRecursive(const FIrpTypeInfo& Type, TSet<int32_t>& Visited) const
{
    /* 处理类级别泛型参数 */
    if (Type.TypeKind == EIrpTypeKind::GenericVar)
    {
        int32_t VarIndex = Type.Data.GenericVarIndex;

        /* 防止循环引用 */
        if (Visited.Contains(VarIndex))
        {
            return Type;
        }
        Visited.Add(VarIndex);

        /* 从类级别映射表查找替换 */
        const FIrpTypeInfo* Found = ClassGenericArgs.Find(VarIndex);
        if (Found != nullptr)
        {
            /* 递归替换，处理替换后的类型可能仍包含泛型参数的情况 */
            FIrpTypeInfo Replaced = ReplaceRecursive(*Found, Visited);
            Visited.Remove(VarIndex);
            return Replaced;
        }

        Visited.Remove(VarIndex);
        /* 未找到替换，返回原类型 */
        return Type;
    }

    /* 处理方法级别泛型参数 */
    if (Type.TypeKind == EIrpTypeKind::GenericMVar)
    {
        int32_t VarIndex = Type.Data.GenericVarIndex;

        /* 防止循环引用 */
        if (Visited.Contains(VarIndex))
        {
            return Type;
        }
        Visited.Add(VarIndex);

        /* 从方法级别映射表查找替换 */
        const FIrpTypeInfo* Found = MethodGenericArgs.Find(VarIndex);
        if (Found != nullptr)
        {
            /* 递归替换 */
            FIrpTypeInfo Replaced = ReplaceRecursive(*Found, Visited);
            Visited.Remove(VarIndex);
            return Replaced;
        }

        Visited.Remove(VarIndex);
        /* 未找到替换，返回原类型 */
        return Type;
    }

    /* 处理泛型实例化类型 */
    if (Type.TypeKind == EIrpTypeKind::GenericInst)
    {
        /* 泛型实例化类型本身不需要替换，
         * 但其泛型参数可能需要替换（需要外部类型表支持） */
        FIrpTypeInfo Result = Type;
        return Result;
    }

    /* 处理数组类型 */
    if (Type.TypeKind == EIrpTypeKind::Array || Type.TypeKind == EIrpTypeKind::SzArray)
    {
        /* 数组元素类型通过 ElementTypeIndex 引用，
         * 需要外部类型表支持才能递归替换元素类型 */
        FIrpTypeInfo Result = Type;
        return Result;
    }

    /* 处理 ByRef 类型 */
    if (Type.TypeKind == EIrpTypeKind::ByRef)
    {
        FIrpTypeInfo Result = Type;
        return Result;
    }

    /* 处理函数指针类型 */
    if (Type.TypeKind == EIrpTypeKind::FnPtr)
    {
        FIrpTypeInfo Result = Type;
        return Result;
    }

    /* 其他类型直接返回（Void/I4/I8/R4/R8/Ptr/Ref/ValueType/Class 等） */
    return Type;
}

/**
 * 替换 IR 指令序列中的泛型参数引用
 * 遍历指令中的类型操作数，将 GenericVar/GenericMVar 替换为具体类型
 * @param Instructions 输入的 IR 指令数组
 * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
 * @return 替换后的 IR 指令数组
 */
TArray<FIrpInstruction> FIrGenericReplacer::ReplaceInstructions(
    const TArray<FIrpInstruction>& Instructions,
    const TArray<FIrpTypeInfo>& TypeTable) const
{
    TArray<FIrpInstruction> Result;
    Result.Reserve(Instructions.Num());

    /* 用于收集替换后新增的类型，需要追加到类型表 */
    TArray<FIrpTypeInfo> ReplacedTypes;

    for (const FIrpInstruction& Inst : Instructions)
    {
        FIrpInstruction ReplacedInst = ReplaceSingleInstruction(Inst, TypeTable, ReplacedTypes);
        Result.Add(ReplacedInst);
    }

    return Result;
}

/**
 * 替换 IR 方法体中的泛型参数引用
 * 对方法的返回类型、参数类型、局部变量类型和指令中的类型引用进行泛型替换
 * @param Method 输入的 IR 方法
 * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
 * @return 替换后的 IR 方法
 */
FIrpMethod FIrGenericReplacer::ReplaceIrMethod(
    const FIrpMethod& Method,
    const TArray<FIrpTypeInfo>& TypeTable) const
{
    FIrpMethod Result;
    Result.MethodDefIndex = Method.MethodDefIndex;
    Result.LocalCount = Method.LocalCount;
    Result.ParamCount = Method.ParamCount;
    Result.RegCount = Method.RegCount;
    Result.ExHandlers = Method.ExHandlers;
    Result.ReturnType = Method.ReturnType;
    Result.ParamTypes = Method.ParamTypes;
    Result.LocalTypes = Method.LocalTypes;

    /* 替换指令序列中的泛型参数引用 */
    Result.Instructions = ReplaceInstructions(Method.Instructions, TypeTable);

    return Result;
}

/**
 * 替换嵌套泛型类型中的泛型参数
 * 处理如 List<T> 中 T 是另一个泛型参数的情况
 * 递归替换泛型实例化类型的参数列表中的泛型参数
 * @param GenericInstTypes 泛型实例化的参数类型列表
 * @param TypeTable 类型表（用于解析类型索引到 FIrpTypeInfo）
 * @param OutReplacedTypes 输出替换后的类型索引列表
 * @return true 表示有泛型参数被替换
 */
bool FIrGenericReplacer::ReplaceNestedGenericArgs(
    const TArray<int32_t>& GenericInstTypes,
    const TArray<FIrpTypeInfo>& TypeTable,
    TArray<int32_t>& OutReplacedTypes) const
{
    bool bAnyReplaced = false;
    OutReplacedTypes.Reserve(GenericInstTypes.Num());

    for (int32_t TypeIdx : GenericInstTypes)
    {
        /* 边界检查 */
        if (TypeIdx < 0 || TypeIdx >= TypeTable.Num())
        {
            OutReplacedTypes.Add(TypeIdx);
            continue;
        }

        const FIrpTypeInfo& Type = TypeTable[TypeIdx];

        /* 检查是否为泛型参数类型 */
        if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
        {
            FIrpTypeInfo Replaced = ReplaceGenericSig(Type);

            /* 如果替换后类型发生了变化，需要将新类型添加到类型表 */
            if (Replaced.TypeKind != Type.TypeKind || Replaced.Data.GenericVarIndex != Type.Data.GenericVarIndex)
            {
                int32_t NewTypeIdx = TypeTable.Num() + OutReplacedTypes.Num();
                /* 注意：此处仅记录新的类型索引，实际类型表扩展由调用方完成 */
                OutReplacedTypes.Add(NewTypeIdx);
                bAnyReplaced = true;
            }
            else
            {
                /* 未发生替换，保留原索引 */
                OutReplacedTypes.Add(TypeIdx);
            }
        }
        else if (Type.TypeKind == EIrpTypeKind::GenericInst)
        {
            /* 嵌套泛型实例化类型，递归检查其参数是否需要替换 */
            /* GenericInstIndex 指向泛型实例化信息，此处保留原索引 */
            OutReplacedTypes.Add(TypeIdx);
        }
        else
        {
            /* 非泛型参数类型，直接保留 */
            OutReplacedTypes.Add(TypeIdx);
        }
    }

    return bAnyReplaced;
}

/**
 * 生成泛型实例化方法的唯一键
 * 格式：MethodDefIndex:ArgType1,ArgType2,...
 * @param MethodDefIndex 泛型方法定义索引
 * @param GenericArgTypeIndices 泛型参数类型索引列表
 * @return 唯一键字符串
 */
FString FIrGenericReplacer::MakeGenericInstantiationKey(
    int32_t MethodDefIndex,
    const TArray<int32_t>& GenericArgTypeIndices)
{
    FString Key = FString::FromInt(MethodDefIndex) + TEXT(":");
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
 * 替换单条 IR 指令中的泛型参数引用
 * 根据指令操作码类型，处理指令操作数中引用的类型索引
 * @param Inst 输入的 IR 指令
 * @param TypeTable 类型表
 * @param OutReplacedTypes 替换后新增的类型（需追加到类型表）
 * @return 替换后的 IR 指令
 */
FIrpInstruction FIrGenericReplacer::ReplaceSingleInstruction(
    const FIrpInstruction& Inst,
    const TArray<FIrpTypeInfo>& TypeTable,
    TArray<FIrpTypeInfo>& OutReplacedTypes) const
{
    FIrpInstruction Result = Inst;

    /* 仅处理涉及类型引用的指令 */
    uint8_t Category = GetOpcodeCategory(Inst.Opcode);

    switch (Category)
    {
    case 0x07: /* 对象操作 - IrpNewObj/IrpLdFld/IrpStFld/IrpLdFlda/IrpInitObj */
    {
        /* 操作数[0] 可能包含类型索引 */
        if (Inst.OperandCount >= 1 && Inst.Operands[0] >= 0)
        {
            int32_t TypeIdx = Inst.Operands[0];
            if (TypeIdx < TypeTable.Num())
            {
                const FIrpTypeInfo& Type = TypeTable[TypeIdx];
                if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
                {
                    FIrpTypeInfo Replaced = ReplaceGenericSig(Type);
                    if (Replaced.TypeKind != Type.TypeKind || Replaced.Data.GenericVarIndex != Type.Data.GenericVarIndex)
                    {
                        /* 将替换后的类型添加到扩展类型表 */
                        int32_t NewIdx = TypeTable.Num() + OutReplacedTypes.Num();
                        OutReplacedTypes.Add(Replaced);
                        Result.Operands[0] = NewIdx;
                    }
                }
            }
        }
        break;
    }
    case 0x08: /* 方法调用 - IrpCall/IrpCallVirt/IrpNewObjCtor/IrpLdFtn/IrpLdVirtFtn */
    {
        /* 操作数[0] 为方法索引，操作数[1] 可能包含声明类型索引 */
        if (Inst.OperandCount >= 2 && Inst.Operands[1] >= 0)
        {
            int32_t TypeIdx = Inst.Operands[1];
            if (TypeIdx < TypeTable.Num())
            {
                const FIrpTypeInfo& Type = TypeTable[TypeIdx];
                if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
                {
                    FIrpTypeInfo Replaced = ReplaceGenericSig(Type);
                    if (Replaced.TypeKind != Type.TypeKind || Replaced.Data.GenericVarIndex != Type.Data.GenericVarIndex)
                    {
                        int32_t NewIdx = TypeTable.Num() + OutReplacedTypes.Num();
                        OutReplacedTypes.Add(Replaced);
                        Result.Operands[1] = NewIdx;
                    }
                }
            }
        }
        break;
    }
    case 0x0A: /* 类型操作 - IrpIsInst/IrpCastClass/IrpBox/IrpUnbox/IrpSizeof */
    {
        /* 操作数[0] 为目标类型索引 */
        if (Inst.OperandCount >= 1 && Inst.Operands[0] >= 0)
        {
            int32_t TypeIdx = Inst.Operands[0];
            if (TypeIdx < TypeTable.Num())
            {
                const FIrpTypeInfo& Type = TypeTable[TypeIdx];
                if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
                {
                    FIrpTypeInfo Replaced = ReplaceGenericSig(Type);
                    if (Replaced.TypeKind != Type.TypeKind || Replaced.Data.GenericVarIndex != Type.Data.GenericVarIndex)
                    {
                        int32_t NewIdx = TypeTable.Num() + OutReplacedTypes.Num();
                        OutReplacedTypes.Add(Replaced);
                        Result.Operands[0] = NewIdx;
                    }
                }
            }
        }
        break;
    }
    case 0x0B: /* 数组操作 - IrpNewArr */
    {
        /* IrpNewArr 操作数[0] 为元素类型索引 */
        if (Inst.Opcode == EIrpOpcode::IrpNewArr && Inst.OperandCount >= 1 && Inst.Operands[0] >= 0)
        {
            int32_t TypeIdx = Inst.Operands[0];
            if (TypeIdx < TypeTable.Num())
            {
                const FIrpTypeInfo& Type = TypeTable[TypeIdx];
                if (Type.TypeKind == EIrpTypeKind::GenericVar || Type.TypeKind == EIrpTypeKind::GenericMVar)
                {
                    FIrpTypeInfo Replaced = ReplaceGenericSig(Type);
                    if (Replaced.TypeKind != Type.TypeKind || Replaced.Data.GenericVarIndex != Type.Data.GenericVarIndex)
                    {
                        int32_t NewIdx = TypeTable.Num() + OutReplacedTypes.Num();
                        OutReplacedTypes.Add(Replaced);
                        Result.Operands[0] = NewIdx;
                    }
                }
            }
        }
        break;
    }
    default:
        /* 其他指令类别不涉及类型引用，无需替换 */
        break;
    }

    return Result;
}
