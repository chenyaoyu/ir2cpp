#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrTypeDef;

/**
 * 动态 UClass 构建器 
 * 动态创建热更新 UObject 的 UClass，注册到 Unreal 反射系统 
 */
class FIrUClassBuilder
{
public:
    /** 构造函数 */
    FIrUClassBuilder();
    /** 析构函数 */
    ~FIrUClassBuilder();

    /** 为热更新类型动态构建 UClass */
    UClass* BuildUClass(FIrTypeDef* IrType);

    /** 销毁指定类型的 UClass */
    void DestroyUClass(const FString& TypeName);

    /** 销毁所有动态构建的 UClass */
    void DestroyAllUClasses();

    /** 查找已构建的 UClass */
    UClass* FindUClass(const FString& TypeName) const;

    /** 获取已构建的 UClass 数量 */
    int32_t GetUClassCount() const;

private:
    /** 创建 UClass 基本结构 */
    UClass* CreateUClassSkeleton(FIrTypeDef* IrType);

    /** 为 UClass 添加 FProperty（对应 IrFieldDef） */
    void AddProperties(UClass* Class, FIrTypeDef* IrType);

    /** 为 UClass 添加 UFunction（对应 IrMethodDef） */
    void AddFunctions(UClass* Class, FIrTypeDef* IrType);

    /** 设置继承关系 */
    void SetSuperClass(UClass* Class, FIrTypeDef* IrType);

    /** 已构建的 UClass 映射（类型名→UClass） */
    TMap<FString, TWeakObjectPtr<UClass>> BuiltClasses;
};
