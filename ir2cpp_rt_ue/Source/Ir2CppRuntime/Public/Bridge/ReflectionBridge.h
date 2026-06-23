#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

/**
 * Unreal 反射桥接
 * 建立热更新类型系统与 Unreal 反射系统的双向映射 
 */
class FIrReflectionBridge
{
public:
    /** 初始化反射桥接 */
    bool Initialize();
    /** 关闭反射桥接 */
    void Shutdown();

    /** 注册热更新类型到 Unreal 反射系统 */
    UClass* RegisterIrType(FIrTypeDef* IrType);
    /** 查找 IrTypeDef 对应的 UClass */
    UClass* FindUClass(FIrTypeDef* IrType) const;
    /** 查找 UClass 对应的 IrTypeDef */
    FIrTypeDef* FindIrType(UClass* Class) const;

    /** 为热更新方法生成 UFunction 桩 */
    UFunction* CreateUFunctionStub(FIrMethodDef* IrMethod, UClass* OuterClass);
    /** 动态创建热更新 UObject 的 UClass */
    UClass* BuildUClass(FIrTypeDef* IrType);

    /** IR 参数转换为 FProperty 格式 */
    bool ConvertIrParamToFProperty(void* IrValue, FProperty* Property, void* OutBuffer);
    /** FProperty 格式转换为 IR 参数 */
    bool ConvertFPropertyToIrParam(FProperty* Property, void* InBuffer, void* OutIrValue);

    /** 调用 AOT 侧的 UFunction */
    bool CallUFunction(UFunction* Function, void* Params, void* RetValue);

private:
    /** IrTypeDef 到UClass映射 */
    TMap<FIrTypeDef*, TWeakObjectPtr<UClass>> IrTypeToUeClass;
    /** UClass 到IrTypeDef映射 */
    TMap<TWeakObjectPtr<UClass>, FIrTypeDef*> UeClassToIrType;
};
