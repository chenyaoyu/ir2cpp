#include "IrDependencyAnalyzer.h"

/**
 * 构造函数 
 */
FIrDependencyAnalyzer::FIrDependencyAnalyzer()
{
}

/**
 * 析构函数 
 */
FIrDependencyAnalyzer::~FIrDependencyAnalyzer()
{
}

/**
 * 设置全局类型定义表
 * @param InTypeDefs 类型定义数组
 */
void FIrDependencyAnalyzer::SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs)
{
    TypeDefs = &InTypeDefs;
}

/**
 * 设置全局方法定义表
 * @param InMethodDefs 方法定义数组
 */
void FIrDependencyAnalyzer::SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs)
{
    MethodDefs = &InMethodDefs;
}

/**
 * 设置全局字段定义表
 * @param InFieldDefs 字段定义数组
 */
void FIrDependencyAnalyzer::SetFieldDefs(const TArray<FIrpFieldDefinition>& InFieldDefs)
{
    FieldDefs = &InFieldDefs;
}

/**
 * 设置全局 IR 方法体表
 * 用于分析方法体 IR 指令中的 Call/CallVirt/Field/Type 引用
 * @param InIrMethods IR 方法体数组
 */
void FIrDependencyAnalyzer::SetIrMethods(const TArray<FIrpMethod>& InIrMethods)
{
    IrMethods = &InIrMethods;
}

/**
 * 从入口方法开始分析所有依赖
 * 递归分析方法体中引用的所有类型、方法和字段，
 * 参考 il2cpp TypeManager.ResolveAll 的实现逻辑：
 * 1. 从入口方法开始，分析方法体中的所有引用
 * 2. 对于每个引用的类型，递归分析该类型的字段和方法
 * 3. 对于每个引用的方法，递归分析方法体中的引用
 * 4. 对于每个引用的字段，记录字段类型依赖
 * 5. 使用访问集合避免循环依赖导致的无限递归
 * @param EntryMethodIndex 入口方法索引
 * @param OutDeps 输出的依赖信息
 * @return true 表示分析成功
 */
bool FIrDependencyAnalyzer::AnalyzeFromEntry(int32_t EntryMethodIndex, FIrDependencyInfo& OutDeps)
{
    if (!MethodDefs)
    {
        Errors.Add(TEXT("Method definitions not set"));
        return false;
    }

    if (EntryMethodIndex < 0 || EntryMethodIndex >= MethodDefs->Num())
    {
        Errors.Add(FString::Printf(TEXT("Invalid entry method index: %d"), EntryMethodIndex));
        return false;
    }

    /* 清空可达集合 */
    ReachableTypes.Reset();
    ReachableMethods.Reset();

    /* 初始化依赖信息 */
    OutDeps.DependentTypeIndices.Reset();
    OutDeps.DependentMethodIndices.Reset();
    OutDeps.DependentFieldIndices.Reset();

    /* 从入口方法开始递归分析 */
    TSet<int32_t> VisitedMethods;
    AnalyzeMethodRecursive(EntryMethodIndex, OutDeps, VisitedMethods);

    /* 更新可达集合 */
    ReachableTypes = OutDeps.DependentTypeIndices;
    ReachableMethods = OutDeps.DependentMethodIndices;

    return true;
}

/**
 * 分析指定类型的所有依赖
 * 递归分析类型的字段类型依赖、方法依赖、父类依赖和接口依赖
 * @param TypeIndex 类型索引
 * @param OutDeps 输出的依赖信息
 * @return true 表示分析成功
 */
bool FIrDependencyAnalyzer::AnalyzeType(int32_t TypeIndex, FIrDependencyInfo& OutDeps)
{
    if (!TypeDefs)
    {
        Errors.Add(TEXT("Type definitions not set"));
        return false;
    }

    if (TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        Errors.Add(FString::Printf(TEXT("Invalid type index: %d"), TypeIndex));
        return false;
    }

    /* 初始化依赖信息 */
    OutDeps.DependentTypeIndices.Reset();
    OutDeps.DependentMethodIndices.Reset();
    OutDeps.DependentFieldIndices.Reset();

    /* 递归分析类型依赖 */
    TSet<int32_t> VisitedTypes;
    AnalyzeTypeRecursive(TypeIndex, OutDeps, VisitedTypes);

    return true;
}

/**
 * 分析指定方法的所有依赖
 * 递归分析方法体中引用的类型、方法和字段
 * @param MethodIndex 方法索引
 * @param OutDeps 输出的依赖信息
 * @return true 表示分析成功
 */
bool FIrDependencyAnalyzer::AnalyzeMethod(int32_t MethodIndex, FIrDependencyInfo& OutDeps)
{
    if (!MethodDefs)
    {
        Errors.Add(TEXT("Method definitions not set"));
        return false;
    }

    if (MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        Errors.Add(FString::Printf(TEXT("Invalid method index: %d"), MethodIndex));
        return false;
    }

    /* 初始化依赖信息 */
    OutDeps.DependentTypeIndices.Reset();
    OutDeps.DependentMethodIndices.Reset();
    OutDeps.DependentFieldIndices.Reset();

    /* 递归分析方法依赖 */
    TSet<int32_t> VisitedMethods;
    AnalyzeMethodRecursive(MethodIndex, OutDeps, VisitedMethods);

    return true;
}

/**
 * 获取所有可达的类型索引（从入口方法可达）
 * @return 可达类型索引集合的常引用
 */
const TSet<int32_t>& FIrDependencyAnalyzer::GetReachableTypes() const
{
    return ReachableTypes;
}

/**
 * 获取所有可达的方法索引
 * @return 可达方法索引集合的常引用
 */
const TSet<int32_t>& FIrDependencyAnalyzer::GetReachableMethods() const
{
    return ReachableMethods;
}

/**
 * 获取分析错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrDependencyAnalyzer::GetErrors() const
{
    return Errors;
}

/**
 * 递归分析类型依赖
 * 分析类型的以下依赖关系：
 * 1. 父类依赖（ParentTypeIndex）
 * 2. 接口依赖（InterfaceIndices）
 * 3. 字段类型依赖（通过 FieldDefs 查找字段的 FieldTypeIndex）
 * 4. 方法依赖（MethodIndices 中的每个方法递归分析）
 * 5. 泛型参数依赖（GenericArgIndices）
 * @param TypeIndex 类型索引
 * @param OutDeps 输出的依赖信息
 * @param VisitedTypes 已访问类型集合（防止循环依赖）
 */
void FIrDependencyAnalyzer::AnalyzeTypeRecursive(int32_t TypeIndex, FIrDependencyInfo& OutDeps, TSet<int32_t>& VisitedTypes)
{
    /* 防止循环依赖 */
    if (VisitedTypes.Contains(TypeIndex))
    {
        return;
    }
    VisitedTypes.Add(TypeIndex);

    /* 添加当前类型到依赖集合 */
    OutDeps.DependentTypeIndices.Add(TypeIndex);

    if (!TypeDefs || TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        return;
    }

    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];

    /* 分析父类依赖 */
    if (TypeDef.ParentTypeIndex >= 0 && TypeDef.ParentTypeIndex < TypeDefs->Num())
    {
        AnalyzeTypeRecursive(TypeDef.ParentTypeIndex, OutDeps, VisitedTypes);
    }

    /* 分析外层类型依赖 */
    if (TypeDef.OuterTypeIndex >= 0 && TypeDef.OuterTypeIndex < TypeDefs->Num())
    {
        AnalyzeTypeRecursive(TypeDef.OuterTypeIndex, OutDeps, VisitedTypes);
    }

    /* 分析接口依赖 */
    for (int32_t InterfaceIndex : TypeDef.InterfaceIndices)
    {
        if (InterfaceIndex >= 0 && InterfaceIndex < TypeDefs->Num())
        {
            AnalyzeTypeRecursive(InterfaceIndex, OutDeps, VisitedTypes);
        }
    }

    /* 分析泛型参数依赖 */
    for (int32_t GenericArgIndex : TypeDef.GenericArgIndices)
    {
        if (GenericArgIndex >= 0 && GenericArgIndex < TypeDefs->Num())
        {
            AnalyzeTypeRecursive(GenericArgIndex, OutDeps, VisitedTypes);
        }
    }

    /* 分析字段类型依赖 */
    if (FieldDefs)
    {
        for (int32_t FieldIndex : TypeDef.FieldIndices)
        {
            if (FieldIndex >= 0 && FieldIndex < FieldDefs->Num())
            {
                OutDeps.DependentFieldIndices.Add(FieldIndex);
                const FIrpFieldDefinition& FieldDef = (*FieldDefs)[FieldIndex];
                if (FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
                {
                    AnalyzeTypeRecursive(FieldDef.FieldTypeIndex, OutDeps, VisitedTypes);
                }
            }
        }
    }

    /* 分析方法依赖 */
    if (MethodDefs)
    {
        TSet<int32_t> VisitedMethods;
        for (int32_t MethodIndex : TypeDef.MethodIndices)
        {
            if (MethodIndex >= 0 && MethodIndex < MethodDefs->Num())
            {
                AnalyzeMethodRecursive(MethodIndex, OutDeps, VisitedMethods);
            }
        }
    }
}

/**
 * 递归分析方法依赖
 * 分析方法的以下依赖关系：
 * 1. 声明类型依赖（DeclaringTypeIndex）
 * 2. 返回类型依赖（ReturnTypeIndex）
 * 3. 参数类型依赖（ParameterTypeIndices）
 * 4. 方法体中引用的其他方法（通过 IR 指令分析调用目标）
 * 5. 异常处理中的类型依赖（CatchTypeIndex）
 * @param MethodIndex 方法索引
 * @param OutDeps 输出的依赖信息
 * @param VisitedMethods 已访问方法集合（防止循环依赖）
 */
void FIrDependencyAnalyzer::AnalyzeMethodRecursive(int32_t MethodIndex, FIrDependencyInfo& OutDeps, TSet<int32_t>& VisitedMethods)
{
    /* 防止循环依赖 */
    if (VisitedMethods.Contains(MethodIndex))
    {
        return;
    }
    VisitedMethods.Add(MethodIndex);

    /* 添加当前方法到依赖集合 */
    OutDeps.DependentMethodIndices.Add(MethodIndex);

    if (!MethodDefs || MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        return;
    }

    const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];

    /* 分析声明类型依赖 */
    if (TypeDefs && MethodDef.DeclaringTypeIndex >= 0 && MethodDef.DeclaringTypeIndex < TypeDefs->Num())
    {
        TSet<int32_t> VisitedTypes;
        AnalyzeTypeRecursive(MethodDef.DeclaringTypeIndex, OutDeps, VisitedTypes);
    }

    /* 分析返回类型依赖 */
    if (TypeDefs && MethodDef.ReturnTypeIndex >= 0 && MethodDef.ReturnTypeIndex < TypeDefs->Num())
    {
        TSet<int32_t> VisitedTypes;
        AnalyzeTypeRecursive(MethodDef.ReturnTypeIndex, OutDeps, VisitedTypes);
    }

    /* 分析参数类型依赖 */
    if (TypeDefs)
    {
        for (int32_t ParamTypeIndex : MethodDef.ParameterTypeIndices)
        {
            if (ParamTypeIndex >= 0 && ParamTypeIndex < TypeDefs->Num())
            {
                TSet<int32_t> VisitedTypes;
                AnalyzeTypeRecursive(ParamTypeIndex, OutDeps, VisitedTypes);
            }
        }
    }

    /* 分析异常处理中的类型依赖 */
    for (const FIrpExHandler& ExHandler : MethodDef.ExHandlers)
    {
        if (TypeDefs && ExHandler.CatchTypeIndex >= 0 && ExHandler.CatchTypeIndex < TypeDefs->Num())
        {
            TSet<int32_t> VisitedTypes;
            AnalyzeTypeRecursive(ExHandler.CatchTypeIndex, OutDeps, VisitedTypes);
        }
    }

    /* 分析方法体 IR 指令中的调用/字段/类型引用 */
    if (IrMethods)
    {
        /* 查找当前方法对应的 IR 方法体 */
        const FIrpMethod* IrMethod = nullptr;
        for (const FIrpMethod& Method : *IrMethods)
        {
            if (Method.MethodDefIndex == MethodIndex)
            {
                IrMethod = &Method;
                break;
            }
        }

        if (IrMethod)
        {
            for (const FIrpInstruction& Inst : IrMethod->Instructions)
            {
                /* 分析调用指令：提取目标方法索引并递归分析 */
                if (IsCallOpcode(Inst.Opcode))
                {
                    int32_t TargetMethodIndex = Inst.Operands[0];
                    if (TargetMethodIndex >= 0 && MethodDefs && TargetMethodIndex < MethodDefs->Num())
                    {
                        /* 递归分析被调用方法的依赖 */
                        AnalyzeMethodRecursive(TargetMethodIndex, OutDeps, VisitedMethods);
                    }

                    /* IrpNewObjCtor 的 Operands[0] 是类型索引，也需要分析类型依赖 */
                    if (Inst.Opcode == EIrpOpcode::IrpNewObjCtor)
                    {
                        int32_t TypeIdx = Inst.Operands[0];
                        if (TypeDefs && TypeIdx >= 0 && TypeIdx < TypeDefs->Num())
                        {
                            TSet<int32_t> VisitedTypes;
                            AnalyzeTypeRecursive(TypeIdx, OutDeps, VisitedTypes);
                        }
                    }

                    /* IrpUeSpawn 的 Operands[0] 是类型索引 */
                    if (Inst.Opcode == EIrpOpcode::IrpUeSpawn)
                    {
                        int32_t TypeIdx = Inst.Operands[0];
                        if (TypeDefs && TypeIdx >= 0 && TypeIdx < TypeDefs->Num())
                        {
                            TSet<int32_t> VisitedTypes;
                            AnalyzeTypeRecursive(TypeIdx, OutDeps, VisitedTypes);
                        }
                    }
                }

                /* 分析字段访问指令：提取字段索引并分析字段类型依赖 */
                if (Inst.Opcode == EIrpOpcode::IrpLdFld
                    || Inst.Opcode == EIrpOpcode::IrpStFld
                    || Inst.Opcode == EIrpOpcode::IrpLdSFld
                    || Inst.Opcode == EIrpOpcode::IrpStSFld
                    || Inst.Opcode == EIrpOpcode::IrpLdFlda)
                {
                    int32_t FieldIndex = Inst.Operands[0];
                    if (FieldDefs && FieldIndex >= 0 && FieldIndex < FieldDefs->Num())
                    {
                        OutDeps.DependentFieldIndices.Add(FieldIndex);
                        const FIrpFieldDefinition& FieldDef = (*FieldDefs)[FieldIndex];
                        if (TypeDefs && FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
                        {
                            TSet<int32_t> VisitedTypes;
                            AnalyzeTypeRecursive(FieldDef.FieldTypeIndex, OutDeps, VisitedTypes);
                        }
                    }
                }

                /* 分析类型操作指令：提取类型索引并分析类型依赖 */
                if (Inst.Opcode == EIrpOpcode::IrpNewObj
                    || Inst.Opcode == EIrpOpcode::IrpIsInst
                    || Inst.Opcode == EIrpOpcode::IrpCastClass
                    || Inst.Opcode == EIrpOpcode::IrpBox
                    || Inst.Opcode == EIrpOpcode::IrpUnbox
                    || Inst.Opcode == EIrpOpcode::IrpSizeof)
                {
                    int32_t TypeIdx = Inst.Operands[0];
                    if (TypeDefs && TypeIdx >= 0 && TypeIdx < TypeDefs->Num())
                    {
                        TSet<int32_t> VisitedTypes;
                        AnalyzeTypeRecursive(TypeIdx, OutDeps, VisitedTypes);
                    }
                }

                /* 分析数组创建指令：提取元素类型索引 */
                if (Inst.Opcode == EIrpOpcode::IrpNewArr)
                {
                    int32_t TypeIdx = Inst.Operands[0];
                    if (TypeDefs && TypeIdx >= 0 && TypeIdx < TypeDefs->Num())
                    {
                        TSet<int32_t> VisitedTypes;
                        AnalyzeTypeRecursive(TypeIdx, OutDeps, VisitedTypes);
                    }
                }

                /* 分析静态字段载入/存储指令（0x06xx 区域的 LdStaticField/StStaticField） */
                if (Inst.Opcode == EIrpOpcode::IrpLdStaticField
                    || Inst.Opcode == EIrpOpcode::IrpStStaticField)
                {
                    int32_t FieldIndex = Inst.Operands[0];
                    if (FieldDefs && FieldIndex >= 0 && FieldIndex < FieldDefs->Num())
                    {
                        OutDeps.DependentFieldIndices.Add(FieldIndex);
                        const FIrpFieldDefinition& FieldDef = (*FieldDefs)[FieldIndex];
                        if (TypeDefs && FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
                        {
                            TSet<int32_t> VisitedTypes;
                            AnalyzeTypeRecursive(FieldDef.FieldTypeIndex, OutDeps, VisitedTypes);
                        }
                    }
                }

                /* 分析 UE 反射指令：提取类型/方法引用 */
                if (Inst.Opcode == EIrpOpcode::IrpUeGetReflected
                    || Inst.Opcode == EIrpOpcode::IrpUeSetReflected)
                {
                    /* UE 反射属性访问，Operands[0] 为属性索引 */
                    int32_t FieldIndex = Inst.Operands[0];
                    if (FieldDefs && FieldIndex >= 0 && FieldIndex < FieldDefs->Num())
                    {
                        OutDeps.DependentFieldIndices.Add(FieldIndex);
                        const FIrpFieldDefinition& FieldDef = (*FieldDefs)[FieldIndex];
                        if (TypeDefs && FieldDef.FieldTypeIndex >= 0 && FieldDef.FieldTypeIndex < TypeDefs->Num())
                        {
                            TSet<int32_t> VisitedTypes;
                            AnalyzeTypeRecursive(FieldDef.FieldTypeIndex, OutDeps, VisitedTypes);
                        }
                    }
                }

                if (Inst.Opcode == EIrpOpcode::IrpUeCall)
                {
                    /* UE 反射函数调用，Operands[0] 为方法索引 */
                    int32_t TargetMethodIndex = Inst.Operands[0];
                    if (TargetMethodIndex >= 0 && MethodDefs && TargetMethodIndex < MethodDefs->Num())
                    {
                        AnalyzeMethodRecursive(TargetMethodIndex, OutDeps, VisitedMethods);
                    }
                }
            }
        }
    }
}
