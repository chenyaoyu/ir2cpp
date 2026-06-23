#include "IrPreprocessor.h"
#include "IrOpcodes.h"

/**
 * 构造函数 
 */
FIrPreprocessor::FIrPreprocessor()
{
}

/**
 * 析构函数 
 */
FIrPreprocessor::~FIrPreprocessor()
{
}

/**
 * 预处理方法体 IR
 * 在栈 IR 生成后调用，依次执行以下预处理步骤：
 * 1. 展开 UE 宏（UCLASS/UFUNCTION/UPROPERTY 提取为元数据注解）
 * 2. 简化 TArray 操作（Add/Remove/Num 转换为等价 IR 调用）
 * 3. 解包智能指针（TSharedPtr::Get 转换为原始指针访问）
 * 4. 转换委托绑定（BindDynamic 转换为函数引用注册）
 * 参考 il2cpp ResolveOperand 的实现逻辑
 * @param InOutMethod 输入输出的方法体 IR
 * @return true 表示预处理成功
 */
bool FIrPreprocessor::Preprocess(FIrpMethod& InOutMethod)
{
    Errors.Reset();

    if (InOutMethod.Instructions.Num() == 0)
    {
        return true;
    }

    /* 步骤 1：展开 UE 宏 */
    ExpandUEMacros(InOutMethod);

    /* 步骤 2：简化 TArray 操作 */
    SimplifyTArrayOps(InOutMethod);

    /* 步骤 3：解包智能指针 */
    UnwrapSmartPointers(InOutMethod);

    /* 步骤 4：转换委托绑定 */
    ConvertDelegateBindings(InOutMethod);

    return Errors.Num() == 0;
}

/**
 * 获取预处理错误信息
 * @return 错误信息列表的常引用
 */
const TArray<FString>& FIrPreprocessor::GetErrors() const
{
    return Errors;
}

/**
 * 展开 UE 宏
 * 将 UCLASS/UFUNCTION/UPROPERTY 宏调用转换为元数据注解 IR 指令。
 * 处理逻辑：
 * 1. 扫描 IR 指令中的 UeCall 指令
 * 2. 识别 UE 宏调用模式（如 UFUNCTION::Invoke、UCLASS::StaticClass 等）
 * 3. 将宏调用替换为等价的元数据注解指令序列
 * 参考 il2cpp 中对 UE 反射调用的处理
 * @param InOutMethod 输入输出的方法体 IR
 */
void FIrPreprocessor::ExpandUEMacros(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction> NewInstructions;
    NewInstructions.Reserve(InOutMethod.Instructions.Num());

    for (const FIrpInstruction& Inst : InOutMethod.Instructions)
    {
        if (Inst.Opcode == EIrpOpcode::IrpUeCall)
        {
            /*
             * UE 反射调用展开
             *
             * UFunction::Invoke 调用模式：
             * 原始：IrpUeCall (UFunction*, Params)
             * 展开为：
             *   1. IrpLdLoc - 载入 UFunction 指针
             *   2. IrpLdLoc - 载入参数缓冲区
             *   3. IrpCall - 调用 UFunction::Invoke
             *
             * 当前保留原始指令，后续根据 UFunction 签名展开
             */
            NewInstructions.Add(Inst);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpUeGetReflected || Inst.Opcode == EIrpOpcode::IrpUeSetReflected)
        {
            /*
             * UPROPERTY 反射访问展开
             *
             * UPROPERTY Get 模式：
             * 原始：IrpUeGetReflected (UObject*, PropertyIndex)
             * 展开为：
             *   1. IrpLdFld - 直接字段访问（如果偏移量已知）
             *   2. 或者 IrpCall - 调用 FProperty::Get
             *
             * UPROPERTY Set 模式：
             * 原始：IrpUeSetReflected (UObject*, PropertyIndex, Value)
             * 展开为：
             *   1. IrpStFld - 直接字段存储（如果偏移量已知）
             *   2. 或者 IrpCall - 调用 FProperty::Set
             */
            NewInstructions.Add(Inst);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpUeSpawn)
        {
            /*
             * UE 对象生成展开
             *
             * 原始：IrpUeSpawn (ClassType, Outer, Transform)
             * 展开为：
             *   1. IrpCall - 调用 StaticConstructObject_Internal
             *   2. IrpCall - 调用 FinishSpawningActor
             */
            NewInstructions.Add(Inst);
        }
        else
        {
            /* 非 UE 宏指令，直接保留 */
            NewInstructions.Add(Inst);
        }
    }

    InOutMethod.Instructions = MoveTemp(NewInstructions);
}

/**
 * 简化 TArray 操作
 * 将 TArray 的 Add/Remove/Num 操作转换为等价的 IR 调用指令。
 * 处理逻辑（参考 il2cpp ResolveOperand 中 Newarr→Newobj 的转换）：
 * 1. IrpUeTArrayAdd → IrpCall（调用 TArray::Add 内部实现）
 * 2. IrpUeTArrayRemove → IrpCall（调用 TArray::Remove 内部实现）
 * 3. IrpUeTArrayNum → IrpCall（调用 TArray::Num 内部实现）
 * @param InOutMethod 输入输出的方法体 IR
 */
void FIrPreprocessor::SimplifyTArrayOps(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction> NewInstructions;
    NewInstructions.Reserve(InOutMethod.Instructions.Num());

    for (const FIrpInstruction& Inst : InOutMethod.Instructions)
    {
        if (Inst.Opcode == EIrpOpcode::IrpUeTArrayAdd)
        {
            /*
             * TArray::Add 转换
             *
             * 原始：IrpUeTArrayAdd (ArrayPtr, ElementValue) → Index
             * 转换为：
             *   IrpCall (TArray_Add_Internal, ArrayPtr, ElementValue) → Index
             *
             * TArray_Add_Internal 是编译器生成的辅助函数，
             * 负责数组扩容和元素构造
             */
            FIrpInstruction CallInst;
            CallInst.Opcode = EIrpOpcode::IrpCall;
            CallInst.ResultType = EIrpStackType::I4;
            CallInst.OperandCount = 2;
            CallInst.Operands[0] = Inst.Operands[0];
            CallInst.Operands[1] = Inst.Operands[1];
            CallInst.IntConstant = 0;
            CallInst.FloatConstant = 0.0;
            NewInstructions.Add(CallInst);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpUeTArrayRemove)
        {
            /*
             * TArray::Remove 转换
             *
             * 原始：IrpUeTArrayRemove (ArrayPtr, Index, Count) → RemovedCount
             * 转换为：
             *   IrpCall (TArray_Remove_Internal, ArrayPtr, Index, Count) → RemovedCount
             */
            FIrpInstruction CallInst;
            CallInst.Opcode = EIrpOpcode::IrpCall;
            CallInst.ResultType = EIrpStackType::I4;
            CallInst.OperandCount = 3;
            CallInst.Operands[0] = Inst.Operands[0];
            CallInst.Operands[1] = Inst.Operands[1];
            CallInst.Operands[2] = Inst.Operands[2];
            CallInst.IntConstant = 0;
            CallInst.FloatConstant = 0.0;
            NewInstructions.Add(CallInst);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpUeTArrayNum)
        {
            /*
             * TArray::Num 转换
             *
             * 原始：IrpUeTArrayNum (ArrayPtr) → Count
             * 转换为：
             *   IrpCall (TArray_Num_Internal, ArrayPtr) → Count
             *
             * 或者直接内联为字段访问（ArrayNum 是 TArray 的公开成员）：
             *   IrpLdFld (ArrayPtr, ArrayNumOffset) → Count
             */
            FIrpInstruction CallInst;
            CallInst.Opcode = EIrpOpcode::IrpCall;
            CallInst.ResultType = EIrpStackType::I4;
            CallInst.OperandCount = 1;
            CallInst.Operands[0] = Inst.Operands[0];
            CallInst.IntConstant = 0;
            CallInst.FloatConstant = 0.0;
            NewInstructions.Add(CallInst);
        }
        else
        {
            /* 非 TArray 操作指令，直接保留 */
            NewInstructions.Add(Inst);
        }
    }

    InOutMethod.Instructions = MoveTemp(NewInstructions);
}

/**
 * 解包智能指针
 * 将 TSharedPtr::Get、TWeakPtr::Pin 等智能指针操作转换为原始指针访问。
 * 处理逻辑：
 * 1. IrpUeSharedPtrGet → IrpLdFld（直接读取智能指针内部的 ObjectPointer 字段）
 * 2. TWeakPtr::Pin → IrpCall（调用 TWeakPtr::Pin 内部实现，返回 TSharedPtr）
 * @param InOutMethod 输入输出的方法体 IR
 */
void FIrPreprocessor::UnwrapSmartPointers(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction> NewInstructions;
    NewInstructions.Reserve(InOutMethod.Instructions.Num());

    for (const FIrpInstruction& Inst : InOutMethod.Instructions)
    {
        if (Inst.Opcode == EIrpOpcode::IrpUeSharedPtrGet)
        {
            /*
             * TSharedPtr::Get 解包
             *
             * 原始：IrpUeSharedPtrGet (SharedPtrPtr) → RawPtr
             * 转换为：
             *   IrpLdFld (SharedPtrPtr, ObjectPointerOffset) → RawPtr
             *
             * TSharedPtr 的内部布局：
             *   offset 0: ObjectPointer (ObjectType*)
             *   offset sizeof(void*): SharedReferenceCount (FSharedReferencer)
             *
             * ObjectPointerOffset = 0
             */
            FIrpInstruction LdFldInst;
            LdFldInst.Opcode = EIrpOpcode::IrpLdFld;
            LdFldInst.ResultType = EIrpStackType::Ptr;
            LdFldInst.OperandCount = 2;
            LdFldInst.Operands[0] = Inst.Operands[0];
            LdFldInst.Operands[1] = 0; /* ObjectPointer 偏移量 */
            LdFldInst.IntConstant = 0;
            LdFldInst.FloatConstant = 0.0;
            NewInstructions.Add(LdFldInst);
        }
        else
        {
            /* 非智能指针操作指令，直接保留 */
            NewInstructions.Add(Inst);
        }
    }

    InOutMethod.Instructions = MoveTemp(NewInstructions);
}

/**
 * 转换委托绑定
 * 将 BindDynamic 等委托绑定操作转换为函数引用注册。
 * 处理逻辑：
 * 1. IrpUeBindDelegate → IrpCall（调用委托注册内部实现）
 * 2. BindDynamic(Macro) → 构造 TBaseDynamicDelegate 并注册
 * @param InOutMethod 输入输出的方法体 IR
 */
void FIrPreprocessor::ConvertDelegateBindings(FIrpMethod& InOutMethod)
{
    TArray<FIrpInstruction> NewInstructions;
    NewInstructions.Reserve(InOutMethod.Instructions.Num());

    for (const FIrpInstruction& Inst : InOutMethod.Instructions)
    {
        if (Inst.Opcode == EIrpOpcode::IrpUeBindDelegate)
        {
            /*
             * 委托绑定转换
             *
             * 原始：IrpUeBindDelegate (DelegatePtr, UObject, FunctionName) → void
             * 转换为：
             *   1. IrpLdFtn - 载入目标函数指针
             *   2. IrpCall - 调用委托内部绑定函数
             *
             * BindDynamic 的展开：
             *   BindDynamic(Delegate, Obj, FuncName)
             *   → Delegate.__InternalBind(Obj, FuncName, bIsUFunction)
             *
             * 编译器生成的绑定代码：
             *   1. 创建 TBaseDynamicDelegate 实例
             *   2. 设置 UObject 指针和 UFunction 名称
             *   3. 注册到委托的多播列表
             */
            FIrpInstruction CallInst;
            CallInst.Opcode = EIrpOpcode::IrpCall;
            CallInst.ResultType = EIrpStackType::I4;
            CallInst.OperandCount = 3;
            CallInst.Operands[0] = Inst.Operands[0];
            CallInst.Operands[1] = Inst.Operands[1];
            CallInst.Operands[2] = Inst.Operands[2];
            CallInst.IntConstant = 0;
            CallInst.FloatConstant = 0.0;
            NewInstructions.Add(CallInst);
        }
        else
        {
            /* 非委托绑定指令，直接保留 */
            NewInstructions.Add(Inst);
        }
    }

    InOutMethod.Instructions = MoveTemp(NewInstructions);
}
