#pragma once

#include "CoreMinimal.h"
#include "IrMethod.h"

/**
 * 指令预处理器
 * 在栈 IR 生成阶段预处理复杂 C++ 构造，将其转换为等价的简单 IR 序列
 * 参考 il2cpp ResolveOperand（Newarr→Newobj、Ldelem→Call、Stelem→Call） 
 */
class IR2CPP_API FIrPreprocessor
{
public:
    FIrPreprocessor();
    ~FIrPreprocessor();

    /** 预处理方法体 IR（在栈 IR 生成后调用） */
    bool Preprocess(FIrpMethod& InOutMethod);

    /** 获取预处理错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 展开 UE 宏（UCLASS/UFUNCTION/UPROPERTY 提取为元数据注解） */
    void ExpandUEMacros(FIrpMethod& InOutMethod);
    /** 简化 TArray 操作（Add/Remove/Num 转换为等价 IR 调用） */
    void SimplifyTArrayOps(FIrpMethod& InOutMethod);
    /** 解包智能指针（TSharedPtr::Get 转换为原始指针访问） */
    void UnwrapSmartPointers(FIrpMethod& InOutMethod);
    /** 转换委托绑定（BindDynamic 转换为函数引用注册） */
    void ConvertDelegateBindings(FIrpMethod& InOutMethod);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
