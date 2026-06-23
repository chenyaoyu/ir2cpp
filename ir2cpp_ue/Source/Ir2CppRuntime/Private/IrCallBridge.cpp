#include "IrCallBridge.h"
#include "IrTypeRegistry.h"
#include "IrRuntimeTypes.h"
// UE 反射调用所需头文件
#include "UObject/UnrealType.h"
#include "UObject/Stack.h"

/** 构造函数 */
FIrCallBridge::FIrCallBridge()
    : TypeRegistry(nullptr)
{
}

/** 析构函数 */
FIrCallBridge::~FIrCallBridge()
{
    AotFunctionMap.Empty();
    AotFunctionIndexMap.Empty();
    UeFunctionMap.Empty();
    Errors.Empty();
    TypeRegistry = nullptr;
}

/** 设置类型注册表引用 */
void FIrCallBridge::SetTypeRegistry(FIrTypeRegistry* InRegistry)
{
    TypeRegistry = InRegistry;
}

/** 注册 AOT 函数（将原生函数指针与方法名关联） */
bool FIrCallBridge::RegisterAotFunction(const FString& MethodName, void* FunctionPtr)
{
    if (FunctionPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("RegisterAotFunction: 方法 %s 的函数指针为空"), *MethodName));
        return false;
    }

    // 添加名称到函数指针的映射
    AotFunctionMap.Add(MethodName, FunctionPtr);

    // 如果类型注册表可用，查找该方法名对应的索引并添加索引映射
    if (TypeRegistry != nullptr)
    {
        const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->FindMethodInfoByName(MethodName);
        if (MethodInfo != nullptr)
        {
            AotFunctionIndexMap.Add(MethodInfo->MethodDefIndex, FunctionPtr);
        }
    }

    return true;
}

/** 注册 UE 反射函数调用桥接 */
bool FIrCallBridge::RegisterUeFunction(const FString& FunctionName, UFunction* UFunc)
{
    if (UFunc == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("RegisterUeFunction: 函数 %s 的 UFunction 指针为空"), *FunctionName));
        return false;
    }

    UeFunctionMap.Add(FunctionName, UFunc);
    return true;
}

/** 通过方法名调用 AOT 函数 */
bool FIrCallBridge::CallAotFunction(const FString& MethodName, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    // 从映射中查找函数指针
    void** FuncPtrPtr = AotFunctionMap.Find(MethodName);
    if (FuncPtrPtr == nullptr || *FuncPtrPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("CallAotFunction: 未找到方法 %s 的 AOT 函数指针"), *MethodName));
        return false;
    }

    void* FuncPtr = *FuncPtrPtr;

    // 将函数指针转换为统一签名并调用
    // 当前使用简单的 void(*)(void*) 签名
    // 将参数数组打包为连续内存传递
    typedef void(*AotFuncType)(void*);
    AotFuncType AotFunc = reinterpret_cast<AotFuncType>(FuncPtr);

    // 将参数数组指针作为上下文传入
    // 调用方负责在 AOT 侧正确解析参数
    if (Args != nullptr && ArgCount > 0)
    {
        // 构建参数上下文结构：包含参数指针、参数数量和返回值指针
        struct FIrCallContext
        {
            FIrRuntimeValue* Args;      // 参数数组指针
            int32_t ArgCount;           // 参数数量
            FIrRuntimeValue* RetValue;  // 返回值指针
        };

        FIrCallContext Context;
        Context.Args = Args;
        Context.ArgCount = ArgCount;
        Context.RetValue = RetValue;

        AotFunc(&Context);
    }
    else
    {
        // 无参数调用
        AotFunc(nullptr);
    }

    return true;
}

/** 通过方法索引调用 AOT 函数 */
bool FIrCallBridge::CallAotFunctionByIndex(int32_t MethodIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    // 从索引映射中查找函数指针
    void** FuncPtrPtr = AotFunctionIndexMap.Find(MethodIndex);
    if (FuncPtrPtr == nullptr || *FuncPtrPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("CallAotFunctionByIndex: 未找到方法索引 %d 的 AOT 函数指针"), MethodIndex));
        return false;
    }

    void* FuncPtr = *FuncPtrPtr;

    // 将函数指针转换为统一签名并调用
    typedef void(*AotFuncType)(void*);
    AotFuncType AotFunc = reinterpret_cast<AotFuncType>(FuncPtr);

    // 构建调用上下文
    if (Args != nullptr && ArgCount > 0)
    {
        struct FIrCallContext
        {
            FIrRuntimeValue* Args;      // 参数数组指针
            int32_t ArgCount;           // 参数数量
            FIrRuntimeValue* RetValue;  // 返回值指针
        };

        FIrCallContext Context;
        Context.Args = Args;
        Context.ArgCount = ArgCount;
        Context.RetValue = RetValue;

        AotFunc(&Context);
    }
    else
    {
        AotFunc(nullptr);
    }

    return true;
}

/** 调用 UE 反射函数（UFunction::Invoke） */
bool FIrCallBridge::CallUeFunction(const FString& FunctionName, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    // 从映射中查找 UFunction
    UFunction** UFuncPtr = UeFunctionMap.Find(FunctionName);
    if (UFuncPtr == nullptr || *UFuncPtr == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("CallUeFunction: 未找到函数 %s 的 UFunction"), *FunctionName));
        return false;
    }

    UFunction* UFunc = *UFuncPtr;

    // 第一个参数应为目标 UObject
    if (Args == nullptr || ArgCount < 1 || Args[0].Obj == nullptr)
    {
        Errors.Add(FString::Printf(TEXT("CallUeFunction: 调用 %s 缺少目标 UObject 参数"), *FunctionName));
        return false;
    }

    UObject* TargetObject = static_cast<UObject*>(Args[0].Obj);

    // 创建 FFrame 用于函数调用
    FFrame Frame(UFunc, TargetObject, nullptr, nullptr);

    // 设置参数到栈帧
    // 从第二个参数开始（跳过 this 指针）遍历 UFunction 的参数属性
    int32_t ParamIndex = 1; // Args[0] 是 this，从 Args[1] 开始是实际参数
    for (TFieldIterator<FProperty> PropIt(UFunc); PropIt && (ParamIndex < ArgCount); ++PropIt)
    {
        FProperty* Prop = *PropIt;
        if (Prop->HasAnyPropertyFlags(CPF_Parm) && !Prop->HasAnyPropertyFlags(CPF_ReturnParm))
        {
            // 将 IR 运行时值写入属性地址
            void* PropData = Prop->ContainerPtrToValuePtr<void>(Frame.Locals);
            if (PropData != nullptr && ParamIndex < ArgCount)
            {
                // 简单的内存拷贝：将运行时值的原始数据拷贝到属性地址
                FMemory::Memcpy(PropData, &Args[ParamIndex], sizeof(FIrRuntimeValue));
            }
            ParamIndex++;
        }
    }

    // 准备返回值存储
    uint8 ReturnValueBuffer[256] = {0};
    FMemory::Memzero(ReturnValueBuffer, sizeof(ReturnValueBuffer));

    // 调用 UFunction::Invoke
    UFunc->Invoke(TargetObject, Frame, ReturnValueBuffer);

    // 拷贝返回值
    if (RetValue != nullptr)
    {
        FMemory::Memcpy(RetValue, ReturnValueBuffer, sizeof(FIrRuntimeValue));
    }

    return true;
}

/** 从 IR 代码中回调到 AOT 代码（Reverse P/Invoke 场景） */
bool FIrCallBridge::InvokeFromIr(int32_t MethodIndex, FIrRuntimeValue* RetValue, FIrRuntimeValue* Args, int32_t ArgCount)
{
    // 从索引映射中查找函数指针
    void** FuncPtrPtr = AotFunctionIndexMap.Find(MethodIndex);
    if (FuncPtrPtr == nullptr || *FuncPtrPtr == nullptr)
    {
        // 如果索引映射中没有，尝试通过类型注册表查找方法信息再按名称查找
        if (TypeRegistry != nullptr)
        {
            const FIrRuntimeMethodInfo* MethodInfo = TypeRegistry->GetMethodInfo(MethodIndex);
            if (MethodInfo != nullptr)
            {
                void** NameFuncPtrPtr = AotFunctionMap.Find(MethodInfo->MethodName);
                if (NameFuncPtrPtr != nullptr && *NameFuncPtrPtr != nullptr)
                {
                    // 找到了，同时补充索引映射
                    AotFunctionIndexMap.Add(MethodIndex, *NameFuncPtrPtr);

                    // 递归调用自身（此时索引映射已补充）
                    return InvokeFromIr(MethodIndex, RetValue, Args, ArgCount);
                }
            }
        }

        Errors.Add(FString::Printf(TEXT("InvokeFromIr: 未找到方法索引 %d 的 AOT 函数指针"), MethodIndex));
        return false;
    }

    void* FuncPtr = *FuncPtrPtr;

    // 将函数指针转换为统一签名并调用
    typedef void(*AotFuncType)(void*);
    AotFuncType AotFunc = reinterpret_cast<AotFuncType>(FuncPtr);

    // 构建调用上下文
    if (Args != nullptr && ArgCount > 0)
    {
        struct FIrCallContext
        {
            FIrRuntimeValue* Args;      // 参数数组指针
            int32_t ArgCount;           // 参数数量
            FIrRuntimeValue* RetValue;  // 返回值指针
        };

        FIrCallContext Context;
        Context.Args = Args;
        Context.ArgCount = ArgCount;
        Context.RetValue = RetValue;

        AotFunc(&Context);
    }
    else
    {
        AotFunc(nullptr);
    }

    return true;
}

/** 获取桥接错误信息 */
const TArray<FString>& FIrCallBridge::GetErrors() const
{
    return Errors;
}
