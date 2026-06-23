#pragma once

#include "CoreMinimal.h"
#include "IrRuntimeTypes.h"

/**
 * AOT 桥接层
 * 处理 IR 解释代码与原生 AOT C++ 代码之间的互调
 * 参考 il2cpp 的 icalls 和 HybridCLR 的 ReversePInvoke
 */
class IR2CPPRUNTIME_API FIrCallBridge
{
public:
    /** 构造函数 */
    FIrCallBridge();
    /** 析构函数 */
    ~FIrCallBridge();

    /** 设置类型注册表引用 */
    void SetTypeRegistry(class FIrTypeRegistry* InRegistry);

    /** 注册 AOT 函数（将原生函数指针与方法名关联） */
    bool RegisterAotFunction(const FString& MethodName, void* FunctionPtr);

    /** 注册 UE 反射函数调用桥接 */
    bool RegisterUeFunction(const FString& FunctionName, class UFunction* UFunc);

    /** 通过方法名调用 AOT 函数 */
    bool CallAotFunction(const FString& MethodName, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 通过方法索引调用 AOT 函数 */
    bool CallAotFunctionByIndex(int32_t MethodIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 调用 UE 反射函数（UFunction::Invoke） */
    bool CallUeFunction(const FString& FunctionName, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 从 IR 代码中回调到 AOT 代码（Reverse P/Invoke 场景） */
    bool InvokeFromIr(int32_t MethodIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount);

    /** 获取桥接错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 类型注册表引用 */
    FIrTypeRegistry* TypeRegistry;
    /** AOT 函数映射（方法名→函数指针） */
    TMap<FString, void*> AotFunctionMap;
    /** AOT 函数映射（方法索引→函数指针） */
    TMap<int32_t, void*> AotFunctionIndexMap;
    /** UE 反射函数映射（函数名→UFunction 指针） */
    TMap<FString, UFunction*> UeFunctionMap;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
