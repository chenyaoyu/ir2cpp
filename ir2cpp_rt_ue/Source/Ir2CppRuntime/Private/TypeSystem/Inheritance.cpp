#include "TypeSystem/Inheritance.h"
#include "Metadata/MetadataTypes.h"

FIrInheritance::FIrInheritance() = default;

FIrInheritance::~FIrInheritance() = default;

bool FIrInheritance::RegisterInheritance(FIrTypeDef* ChildType, FIrTypeDef* ParentType)
{
    if (!ChildType || !ParentType)
    {
        return false;
    }

    /* 检查循环继承 */
    FIrTypeDef* Current = ParentType;
    while (Current)
    {
        if (Current == ChildType)
        {
            return false; /* 检测到循环继承 */
        }
        Current = ChildToParent.FindRef(Current);
    }

    /* 检查是否已注册 */
    FIrTypeDef** Existing = ChildToParent.Find(ChildType);
    if (Existing && *Existing == ParentType)
    {
        return true; /* 已注册相同的继承关系 */
    }

    /* 如果之前有其他父类，先移除旧关系 */
    if (Existing)
    {
        FIrTypeDef* OldParent = *Existing;
        TArray<FIrTypeDef*>* Children = ParentToChildren.Find(OldParent);
        if (Children)
        {
            Children->Remove(ChildType);
        }
    }

    /* 注册新的继承关系 */
    ChildToParent.Add(ChildType, ParentType);

    /* 更新父→子映射 */
    TArray<FIrTypeDef*>& Children = ParentToChildren.FindOrAdd(ParentType);
    if (!Children.Contains(ChildType))
    {
        Children.Add(ChildType);
    }

    /* 同步更新 FIrTypeDef 的 Parent 字段 */
    ChildType->Parent = ParentType;

    return true;
}

TArray<FIrTypeDef*> FIrInheritance::GetAncestors(FIrTypeDef* Type) const
{
    TArray<FIrTypeDef*> Ancestors;

    if (!Type)
    {
        return Ancestors;
    }

    /* 从近到远遍历继承链 */
    FIrTypeDef* Current = ChildToParent.FindRef(Type);
    while (Current)
    {
        Ancestors.Add(Current);
        Current = ChildToParent.FindRef(Current);
    }

    return Ancestors;
}

TArray<FIrTypeDef*> FIrInheritance::GetDescendants(FIrTypeDef* Type) const
{
    TArray<FIrTypeDef*> Descendants;

    if (!Type)
    {
        return Descendants;
    }

    /* 使用广度优先搜索收集所有后代 */
    TArray<FIrTypeDef*> Queue;
    const TArray<FIrTypeDef*>* DirectChildren = ParentToChildren.Find(Type);
    if (DirectChildren)
    {
        Queue.Append(*DirectChildren);
    }

    while (Queue.Num() > 0)
    {
        FIrTypeDef* Child = Queue[0];
        Queue.RemoveAt(0);

        if (Child)
        {
            Descendants.Add(Child);

            /* 将子类型的子类型加入队列 */
            const TArray<FIrTypeDef*>* GrandChildren = ParentToChildren.Find(Child);
            if (GrandChildren)
            {
                Queue.Append(*GrandChildren);
            }
        }
    }

    return Descendants;
}

bool FIrInheritance::IsSubclassOf(FIrTypeDef* ChildType, FIrTypeDef* ParentType) const
{
    if (!ChildType || !ParentType)
    {
        return false;
    }

    /* 自身比较 */
    if (ChildType == ParentType)
    {
        return true;
    }

    /* 沿继承链向上查找 */
    FIrTypeDef* Current = ChildType;
    while (Current)
    {
        FIrTypeDef* Parent = ChildToParent.FindRef(Current);
        if (Parent == ParentType)
        {
            return true;
        }
        Current = Parent;
    }

    return false;
}

FIrMethodDef* FIrInheritance::FindMostSpecificMethod(FIrTypeDef* Type, const FString& MethodName) const
{
    if (!Type)
    {
        return nullptr;
    }

    /* 从当前类型开始，沿继承链向上查找最具体的方法实现 */
    FIrTypeDef* Current = Type;
    while (Current)
    {
        FIrMethodDef* Method = Current->FindMethod(MethodName);
        if (Method)
        {
            return Method;
        }
        Current = ChildToParent.FindRef(Current);
    }

    return nullptr;
}

void FIrInheritance::Clear()
{
    ChildToParent.Empty();
    ParentToChildren.Empty();
}
