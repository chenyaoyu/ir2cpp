#include "IrVTableBuilder.h"
#include "IrNameKey.h"

/**
 * 构造函数 
 */
FIrVTableBuilder::FIrVTableBuilder()
{
}

/**
 * 析构函数 
 */
FIrVTableBuilder::~FIrVTableBuilder()
{
}

/**
 * 设置全局类型定义表
 * @param InTypeDefs 类型定义数组
 */
void FIrVTableBuilder::SetTypeDefs(const TArray<FIrpTypeDefinition>& InTypeDefs)
{
    TypeDefs = &InTypeDefs;
}

/**
 * 设置全局方法定义表
 * @param InMethodDefs 方法定义数组
 */
void FIrVTableBuilder::SetMethodDefs(const TArray<FIrpMethodDefinition>& InMethodDefs)
{
    MethodDefs = &InMethodDefs;
}

/**
 * 设置全局字符串表
 * @param InStringTable 字符串表引用，用于解析 NameStringRef 为实际方法名
 */
void FIrVTableBuilder::SetStringTable(const TArray<FString>& InStringTable)
{
    StringTable = &InStringTable;
}

/**
 * 为指定类型构建虚函数表
 * 构建流程（参考 il2cpp MethodTable.ResolveTable）：
 * 1. 收集基类的虚函数表槽位（继承的虚方法）
 * 2. 处理当前类型的方法重写（隐式重写：同名同签名覆盖基类槽位；
 *    显式重写/NewSlot：创建新槽位）
 * 3. 处理接口方法映射（将接口方法映射到虚函数表槽位）
 * 4. 构建 EntryMap（方法名→槽位索引映射）
 * @param TypeIndex 类型索引
 * @param OutResult 输出的虚函数表构建结果
 * @return true 表示构建成功
 */
bool FIrVTableBuilder::BuildVTable(int32_t TypeIndex, FIrVTableBuildResult& OutResult)
{
    if (!TypeDefs || !MethodDefs)
    {
        Errors.Add(TEXT("Type or method definitions not set"));
        return false;
    }

    if (TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        Errors.Add(FString::Printf(TEXT("Invalid type index: %d"), TypeIndex));
        return false;
    }

    /* 初始化构建结果 */
    OutResult.Slots.Reset();
    OutResult.InterfaceMethodMap.Reset();
    OutResult.EntryMap.Reset();

    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];

    /* 步骤 1：收集基类的虚函数表槽位 */
    if (TypeDef.ParentTypeIndex >= 0 && TypeDef.ParentTypeIndex < TypeDefs->Num())
    {
        CollectBaseVTableSlots(TypeDef.ParentTypeIndex, OutResult);
    }

    /* 步骤 2：处理当前类型的方法重写 */
    ProcessMethodOverrides(TypeIndex, OutResult);

    /* 步骤 3：处理接口方法映射 */
    ProcessInterfaceMethods(TypeIndex, OutResult);

    return true;
}

/**
 * 解析虚调用目标
 * 给定类型和虚方法槽位，沿继承链查找实际实现的方法索引
 * 查找逻辑（参考 il2cpp 的虚方法分发）：
 * 1. 从当前类型开始，查找虚函数表中对应槽位的方法
 * 2. 如果当前类型没有该槽位的方法，沿继承链向上查找
 * 3. 如果找到则返回方法索引，否则返回 INDEX_NONE
 * @param TypeIndex 类型索引
 * @param SlotIndex 虚方法槽位索引
 * @return 实际实现的方法索引，-1 表示未找到
 */
int32_t FIrVTableBuilder::ResolveVirtualCall(int32_t TypeIndex, int32_t SlotIndex) const
{
    if (!TypeDefs || !MethodDefs)
    {
        return INDEX_NONE;
    }

    if (TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        return INDEX_NONE;
    }

    /* 在当前类型的虚函数表中查找对应槽位 */
    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];

    /* 遍历当前类型的方法，查找匹配槽位的虚方法 */
    for (int32_t MethodIndex : TypeDef.MethodIndices)
    {
        if (MethodIndex >= 0 && MethodIndex < MethodDefs->Num())
        {
            const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];
            if (MethodDef.bIsVirtual && MethodDef.Slot == SlotIndex && !MethodDef.bIsAbstract)
            {
                return MethodIndex;
            }
        }
    }

    /* 当前类型未找到，沿继承链向上查找 */
    if (TypeDef.ParentTypeIndex >= 0 && TypeDef.ParentTypeIndex < TypeDefs->Num())
    {
        return ResolveVirtualCall(TypeDef.ParentTypeIndex, SlotIndex);
    }

    return INDEX_NONE;
}

/**
 * 获取构建错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrVTableBuilder::GetErrors() const
{
    return Errors;
}

/**
 * 收集基类的虚函数表槽位
 * 递归收集基类链上所有虚方法的槽位信息，
 * 构建继承的虚函数表骨架
 * @param BaseIndex 基类类型索引
 * @param OutResult 输出的虚函数表构建结果
 */
void FIrVTableBuilder::CollectBaseVTableSlots(int32_t BaseIndex, FIrVTableBuildResult& OutResult)
{
    if (!TypeDefs || !MethodDefs)
    {
        return;
    }

    if (BaseIndex < 0 || BaseIndex >= TypeDefs->Num())
    {
        return;
    }

    const FIrpTypeDefinition& BaseTypeDef = (*TypeDefs)[BaseIndex];

    /* 先递归收集更上层基类的槽位 */
    if (BaseTypeDef.ParentTypeIndex >= 0 && BaseTypeDef.ParentTypeIndex < TypeDefs->Num())
    {
        CollectBaseVTableSlots(BaseTypeDef.ParentTypeIndex, OutResult);
    }

    /* 收集当前基类的虚方法槽位 */
    for (int32_t MethodIndex : BaseTypeDef.MethodIndices)
    {
        if (MethodIndex >= 0 && MethodIndex < MethodDefs->Num())
        {
            const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];
            if (MethodDef.bIsVirtual && MethodDef.Slot >= 0)
            {
                /* 检查槽位是否已存在（避免重复添加） */
                bool bSlotExists = false;
                for (const FIrVTableSlotInfo& Slot : OutResult.Slots)
                {
                    if (Slot.SlotIndex == MethodDef.Slot)
                    {
                        bSlotExists = true;
                        break;
                    }
                }

                if (!bSlotExists)
                {
                    FIrVTableSlotInfo SlotInfo;
                    SlotInfo.MethodIndex = MethodIndex;
                    SlotInfo.SlotIndex = MethodDef.Slot;
                    SlotInfo.bIsNewSlot = false;
                    SlotInfo.bIsInterfaceMethod = false;
                    SlotInfo.OverriddenMethodIndex = INDEX_NONE;
                    OutResult.Slots.Add(SlotInfo);

                    /* 添加到 EntryMap，使用实际方法名而非 "Method_N" 格式 */
                    FString MethodName = ResolveStringRef(MethodDef.NameStringRef);
                    if (MethodName.IsEmpty())
                    {
                        MethodName = FString::Printf(TEXT("Method_%d"), MethodIndex);
                    }
                    /* 如果有声明类型信息，生成包含声明类型的完整键 */
                    if (MethodDef.DeclaringTypeIndex >= 0 && TypeDefs != nullptr
                        && MethodDef.DeclaringTypeIndex < TypeDefs->Num())
                    {
                        const FIrpTypeDefinition& DeclaringType = (*TypeDefs)[MethodDef.DeclaringTypeIndex];
                        FString DeclaringTypeName = ResolveStringRef(DeclaringType.NameStringRef);
                        if (!DeclaringTypeName.IsEmpty())
                        {
                            FString FullKey = DeclaringTypeName + TEXT("::") + MethodName;
                            if (!OutResult.EntryMap.Contains(FullKey))
                            {
                                OutResult.EntryMap.Add(FullKey, MethodDef.Slot);
                            }
                        }
                    }
                    if (!OutResult.EntryMap.Contains(MethodName))
                    {
                        OutResult.EntryMap.Add(MethodName, MethodDef.Slot);
                    }
                }
            }
        }
    }
}

/**
 * 处理方法重写（隐式重写和显式重写）
 * 遍历当前类型的虚方法，处理以下情况：
 * 1. 隐式重写：子类虚方法与基类虚方法同名同签名，
 *    覆盖基类槽位中的方法索引
 * 2. 显式重写/NewSlot：子类虚方法标记为 NewSlot，
 *    创建新的槽位而不是覆盖基类槽位
 * 参考 il2cpp 的虚方法重写解析逻辑
 * @param TypeIndex 当前类型索引
 * @param OutResult 输出的虚函数表构建结果
 */
void FIrVTableBuilder::ProcessMethodOverrides(int32_t TypeIndex, FIrVTableBuildResult& OutResult)
{
    if (!TypeDefs || !MethodDefs)
    {
        return;
    }

    if (TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        return;
    }

    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];
    int32_t NextSlotIndex = OutResult.Slots.Num();

    for (int32_t MethodIndex : TypeDef.MethodIndices)
    {
        if (MethodIndex >= 0 && MethodIndex < MethodDefs->Num())
        {
            const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];
            if (!MethodDef.bIsVirtual)
            {
                continue;
            }

            /* 检查是否为 NewSlot（显式重写） */
            bool bIsNewSlot = (MethodDef.Flags & 0x0100) != 0;

            if (bIsNewSlot)
            {
                /* NewSlot：创建新槽位 */
                FIrVTableSlotInfo SlotInfo;
                SlotInfo.MethodIndex = MethodIndex;
                SlotInfo.SlotIndex = NextSlotIndex;
                SlotInfo.bIsNewSlot = true;
                SlotInfo.bIsInterfaceMethod = false;
                SlotInfo.OverriddenMethodIndex = INDEX_NONE;
                OutResult.Slots.Add(SlotInfo);

                /* 添加到 EntryMap，使用实际方法名 */
                FString MethodName = ResolveStringRef(MethodDef.NameStringRef);
                if (MethodName.IsEmpty())
                {
                    MethodName = FString::Printf(TEXT("Method_%d"), MethodIndex);
                }
                if (!OutResult.EntryMap.Contains(MethodName))
                {
                    OutResult.EntryMap.Add(MethodName, NextSlotIndex);
                }

                ++NextSlotIndex;
            }
            else
            {
                /* 隐式重写：查找基类中同名同签名的虚方法槽位 */
                bool bOverridden = false;
                /* 通过字符串表解析当前方法的实际方法名 */
                FString CurrentMethodName = ResolveStringRef(MethodDef.NameStringRef);
                for (FIrVTableSlotInfo& Slot : OutResult.Slots)
                {
                    if (Slot.SlotIndex >= 0 && Slot.SlotIndex < OutResult.Slots.Num())
                    {
                        /* 检查基类方法是否可被当前方法重写 */
                        if (Slot.MethodIndex >= 0 && Slot.MethodIndex < MethodDefs->Num())
                        {
                            const FIrpMethodDefinition& BaseMethodDef = (*MethodDefs)[Slot.MethodIndex];
                            /* 通过字符串表解析基类方法的实际方法名后比较 */
                            FString BaseMethodName = ResolveStringRef(BaseMethodDef.NameStringRef);
                            if (!CurrentMethodName.IsEmpty() && CurrentMethodName == BaseMethodName)
                            {
                                Slot.OverriddenMethodIndex = Slot.MethodIndex;
                                Slot.MethodIndex = MethodIndex;
                                bOverridden = true;
                                break;
                            }
                        }
                    }
                }

                /* 如果没有找到可重写的基类方法，创建新槽位 */
                if (!bOverridden)
                {
                    FIrVTableSlotInfo SlotInfo;
                    SlotInfo.MethodIndex = MethodIndex;
                    SlotInfo.SlotIndex = NextSlotIndex;
                    SlotInfo.bIsNewSlot = false;
                    SlotInfo.bIsInterfaceMethod = false;
                    SlotInfo.OverriddenMethodIndex = INDEX_NONE;
                    OutResult.Slots.Add(SlotInfo);

                    /* 添加到 EntryMap，使用实际方法名 */
                    FString MethodName = ResolveStringRef(MethodDef.NameStringRef);
                    if (MethodName.IsEmpty())
                    {
                        MethodName = FString::Printf(TEXT("Method_%d"), MethodIndex);
                    }
                    if (!OutResult.EntryMap.Contains(MethodName))
                    {
                        OutResult.EntryMap.Add(MethodName, NextSlotIndex);
                    }

                    ++NextSlotIndex;
                }
            }
        }
    }
}

/**
 * 处理接口方法映射
 * 遍历当前类型实现的接口，为每个接口方法建立到虚函数表槽位的映射，
 * 参考 il2cpp 的接口方法分发机制：
 * 1. 遍历接口的方法列表
 * 2. 在当前类型的虚函数表中查找对应的实现方法
 * 3. 建立接口方法→虚函数表槽位的映射关系
 * @param TypeIndex 当前类型索引
 * @param OutResult 输出的虚函数表构建结果
 */
void FIrVTableBuilder::ProcessInterfaceMethods(int32_t TypeIndex, FIrVTableBuildResult& OutResult)
{
    if (!TypeDefs || !MethodDefs)
    {
        return;
    }

    if (TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        return;
    }

    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];

    /* 遍历接口列表 */
    for (int32_t InterfaceIndex : TypeDef.InterfaceIndices)
    {
        if (InterfaceIndex < 0 || InterfaceIndex >= TypeDefs->Num())
        {
            continue;
        }

        const FIrpTypeDefinition& InterfaceDef = (*TypeDefs)[InterfaceIndex];
        TArray<int32_t> InterfaceMethodSlots;

        /* 遍历接口方法，查找实现 */
        for (int32_t MethodIndex : InterfaceDef.MethodIndices)
        {
            if (MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
            {
                continue;
            }

            const FIrpMethodDefinition& InterfaceMethodDef = (*MethodDefs)[MethodIndex];
            if (!InterfaceMethodDef.bIsVirtual)
            {
                continue;
            }

            /* 在当前类型的虚函数表中查找接口方法的实现 */
            int32_t ImplSlotIndex = INDEX_NONE;
            /* 通过字符串表解析接口方法的实际方法名 */
            FString InterfaceMethodName = ResolveStringRef(InterfaceMethodDef.NameStringRef);
            for (const FIrVTableSlotInfo& Slot : OutResult.Slots)
            {
                if (Slot.MethodIndex >= 0 && Slot.MethodIndex < MethodDefs->Num())
                {
                    const FIrpMethodDefinition& ImplMethodDef = (*MethodDefs)[Slot.MethodIndex];
                    /* 通过字符串表解析实现方法的实际方法名后比较 */
                    FString ImplMethodName = ResolveStringRef(ImplMethodDef.NameStringRef);
                    if (!InterfaceMethodName.IsEmpty() && InterfaceMethodName == ImplMethodName)
                    {
                        ImplSlotIndex = Slot.SlotIndex;
                        break;
                    }
                }
            }

            /* 如果找到实现，添加到接口方法映射 */
            if (ImplSlotIndex >= 0)
            {
                InterfaceMethodSlots.Add(ImplSlotIndex);
            }
            else
            {
                /* 接口方法未找到实现，记录为 -1（抽象类可能不实现所有接口方法） */
                InterfaceMethodSlots.Add(INDEX_NONE);
            }
        }

        /* 添加接口方法映射 */
        OutResult.InterfaceMethodMap.Add(InterfaceIndex, InterfaceMethodSlots);
    }
}

/**
 * 通过字符串表索引解析实际字符串
 * NameStringRef 为 -1 或 StringTable 未设置时返回空串
 * @param NameStringRef 字符串表索引
 * @return 解析出的实际字符串
 */
FString FIrVTableBuilder::ResolveStringRef(int32_t NameStringRef) const
{
    if (StringTable == nullptr || NameStringRef < 0 || NameStringRef >= StringTable->Num())
    {
        return TEXT("");
    }
    return (*StringTable)[NameStringRef];
}
