#pragma once

#include "CoreMinimal.h"
#include "UObject/UnrealType.h"
#include "Metadata/MetadataTypes.h"

class FIrMethodDef;

/**
 * UFunction 桩管理器 
 * 为热更新函数生成 UFunction 桩，使 AOT 侧可通过标准 Unreal 反射机制调用热更新方法 
 */
class FIrUFunctionStub
{
public:
    /** 构造函数 */
    FIrUFunctionStub();
    /** 析构函数 */
    ~FIrUFunctionStub();

    /** 为热更新方法创建 UFunction 桩 */
    UFunction* CreateStub(FIrMethodDef* IrMethod, UClass* OuterClass);

    /** 销毁指定方法的 UFunction 桩 */
    void DestroyStub(const FString& MethodName);

    /** 销毁所有 UFunction 桩 */
    void DestroyAllStubs();

    /** 查找已创建的 UFunction 桩 */
    UFunction* FindStub(const FString& MethodName) const;

    /** 获取已创建的桩数量 */
    int32_t GetStubCount() const;

private:
    /** 根据方法签名创建函数参数 FProperty 列表 */
    void CreateParameterProperties(FIrMethodDef* IrMethod, UFunction* Function);

    /** 根据返回类型创建返回值 FProperty */
    void CreateReturnProperty(FIrMethodDef* IrMethod, UFunction* Function);

    /** EIrTypeKind 到 FProperty 类型的映射 */
    FProperty* CreatePropertyForType(EIrTypeKind TypeKind, const FString& Name, UFunction* Outer);

    /** 已创建的 UFunction 桩映射（方法名→UFunction） */
    TMap<FString, TWeakObjectPtr<UFunction>> Stubs;
};
