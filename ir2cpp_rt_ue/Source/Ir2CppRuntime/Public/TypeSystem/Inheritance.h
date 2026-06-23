#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeDef;

/**
 * 继承关系管理器 
 * 管理热更新继承 AOT、热更新间继承 
 * 参考 il2cpp MethodTable 的隐式/显式重写和 NewSlot 处理 
 */
class FIrInheritance
{
public:
    /** 构造函数 */
    FIrInheritance();
    /** 析构函数 */
    ~FIrInheritance();

    /** 注册类型的继承关系 */
    bool RegisterInheritance(FIrTypeDef* ChildType, FIrTypeDef* ParentType);

    /** 查找类型的所有祖先类型（从近到远） */
    TArray<FIrTypeDef*> GetAncestors(FIrTypeDef* Type) const;

    /** 查找类型的所有后代类型 */
    TArray<FIrTypeDef*> GetDescendants(FIrTypeDef* Type) const;

    /** 判断 ChildType 是否为 ParentType 的子类 */
    bool IsSubclassOf(FIrTypeDef* ChildType, FIrTypeDef* ParentType) const;

    /** 查找方法在继承链中的最具体实现 */
    FIrMethodDef* FindMostSpecificMethod(FIrTypeDef* Type, const FString& MethodName) const;

    /** 清空所有继承关系 */
    void Clear();

private:
    /** 子类型→父类型映射 */
    TMap<FIrTypeDef*, FIrTypeDef*> ChildToParent;
    /** 父类型→子类型列表映射 */
    TMap<FIrTypeDef*, TArray<FIrTypeDef*>> ParentToChildren;
};
