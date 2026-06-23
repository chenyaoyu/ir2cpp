#include "TypeSystem/VTable.h"
#include "TypeSystem/Inheritance.h"
#include "Metadata/MetadataTypes.h"

FIrVTableManager::FIrVTableManager() = default;

FIrVTableManager::~FIrVTableManager() = default;

bool FIrVTableManager::BuildVTable(FIrTypeDef* Type)
{
    if (!Type)
    {
        Errors.Add(TEXT("类型定义不能为空"));
        return false;
    }

    /* 清空已有的虚函数表 */
    FIrVTable& VTable = Type->VTable;
    VTable.Slots.Empty();
    VTable.EntryMap.Empty();

    /* 第一步：收集基类虚函数表槽位 */
    CollectBaseVTableSlots(Type, VTable);

    /* 第二步：处理当前类型的方法重写 */
    ProcessOverrides(Type, VTable);

    /* 第三步：添加当前类型新增的虚方法 */
    for (FIrMethodDef* Method : Type->Methods)
    {
        if (!Method || !Method->bIsVirtual)
        {
            continue;
        }

        /* 检查是否已在虚表中（重写的方法已在 ProcessOverrides 中处理） */
        if (VTable.EntryMap.Contains(Method->Name))
        {
            continue;
        }

        /* 新增虚方法，添加到虚表末尾 */
        int32_t SlotIndex = VTable.Slots.Num();
        FIrVTableSlot Slot;
        Slot.Method = Method;
        Slot.Impl.IrCode = Method->IrCode;
        Slot.bIsHotUpdate = Method->bIsHotUpdate;
        VTable.Slots.Add(Slot);
        VTable.EntryMap.Add(Method->Name, SlotIndex);

        /* 记录方法槽位索引 */
        Method->Slot = static_cast<int16_t>(SlotIndex);
    }

    return true;
}

FIrMethodDef* FIrVTableManager::ResolveVirtualCall(FIrTypeDef* Type, const FString& MethodName)
{
    if (!Type)
    {
        return nullptr;
    }

    /* 确保虚函数表已构建 */
    if (Type->VTable.Slots.Num() == 0)
    {
        BuildVTable(Type);
    }

    /* 在虚表中查找方法名对应的槽位 */
    const int32* SlotIndex = Type->VTable.EntryMap.Find(MethodName);
    if (SlotIndex && *SlotIndex >= 0 && *SlotIndex < Type->VTable.Slots.Num())
    {
        return Type->VTable.Slots[*SlotIndex].Method;
    }

    /* 在继承链中向上查找 */
    FIrTypeDef* Current = Type->Parent;
    while (Current)
    {
        if (Current->VTable.Slots.Num() > 0)
        {
            const int32* ParentSlot = Current->VTable.EntryMap.Find(MethodName);
            if (ParentSlot && *ParentSlot >= 0 && *ParentSlot < Current->VTable.Slots.Num())
            {
                return Current->VTable.Slots[*ParentSlot].Method;
            }
        }
        Current = Current->Parent;
    }

    return nullptr;
}

FIrMethodDef* FIrVTableManager::ResolveVirtualCallBySlot(FIrTypeDef* Type, int32_t SlotIndex)
{
    if (!Type || SlotIndex < 0)
    {
        return nullptr;
    }

    /* 确保虚函数表已构建 */
    if (Type->VTable.Slots.Num() == 0)
    {
        BuildVTable(Type);
    }

    /* 直接通过槽位索引获取方法，O(1) 复杂度 */
    if (SlotIndex < Type->VTable.Slots.Num())
    {
        return Type->VTable.Slots[SlotIndex].Method;
    }

    return nullptr;
}

int32_t FIrVTableManager::GetVTableSlotCount(FIrTypeDef* Type) const
{
    if (!Type)
    {
        return 0;
    }
    return Type->VTable.Slots.Num();
}

const TArray<FString>& FIrVTableManager::GetErrors() const
{
    return Errors;
}

void FIrVTableManager::CollectBaseVTableSlots(FIrTypeDef* Type, FIrVTable& OutVTable)
{
    if (!Type)
    {
        return;
    }

    /* 收集所有基类的虚函数表槽位（从远到近） */
    TArray<FIrTypeDef*, TInlineAllocator<16>> AncestorChain;
    FIrTypeDef* Current = Type->Parent;
    while (Current)
    {
        AncestorChain.Add(Current);
        Current = Current->Parent;
    }

    /* 从最远的基类开始，逐层收集虚表槽位 */
    for (int32_t i = AncestorChain.Num() - 1; i >= 0; --i)
    {
        FIrTypeDef* Ancestor = AncestorChain[i];
        if (!Ancestor)
        {
            continue;
        }

        /* 确保基类虚表已构建 */
        if (Ancestor->VTable.Slots.Num() == 0)
        {
            BuildVTable(Ancestor);
        }

        /* 复制基类虚表槽位 */
        for (int32_t j = 0; j < Ancestor->VTable.Slots.Num(); ++j)
        {
            const FIrVTableSlot& SrcSlot = Ancestor->VTable.Slots[j];
            if (!SrcSlot.Method)
            {
                continue;
            }

            /* 检查是否已存在同名槽位（来自更远的基类） */
            if (!OutVTable.EntryMap.Contains(SrcSlot.Method->Name))
            {
                int32_t NewSlotIndex = OutVTable.Slots.Num();
                FIrVTableSlot NewSlot;
                NewSlot.Method = SrcSlot.Method;
                NewSlot.Impl.IrCode = SrcSlot.Impl.IrCode;
                NewSlot.bIsHotUpdate = SrcSlot.bIsHotUpdate;
                OutVTable.Slots.Add(NewSlot);
                OutVTable.EntryMap.Add(SrcSlot.Method->Name, NewSlotIndex);
            }
        }
    }
}

void FIrVTableManager::ProcessOverrides(FIrTypeDef* Type, FIrVTable& OutVTable)
{
    if (!Type)
    {
        return;
    }

    /* 遍历当前类型的虚方法，处理重写 */
    for (FIrMethodDef* Method : Type->Methods)
    {
        if (!Method || !Method->bIsVirtual)
        {
            continue;
        }

        /* 检查是否重写了基类虚方法（同名方法） */
        int32_t* ExistingSlot = OutVTable.EntryMap.Find(Method->Name);
        if (ExistingSlot && *ExistingSlot >= 0 && *ExistingSlot < OutVTable.Slots.Num())
        {
            /* 重写基类虚方法：替换槽位中的方法定义 */
            FIrVTableSlot& Slot = OutVTable.Slots[*ExistingSlot];
            Slot.Method = Method;
            Slot.Impl.IrCode = Method->IrCode;
            Slot.bIsHotUpdate = Method->bIsHotUpdate;

            /* 更新方法的槽位索引 */
            Method->Slot = static_cast<int16_t>(*ExistingSlot);
        }
    }
}
