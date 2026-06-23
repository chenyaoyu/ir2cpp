#include "ir2cpp_runtime/Interpreter.h"
#include "ir2cpp_runtime/CallDispatcher.h"
#include "ir2cpp_runtime/ObjectAllocator.h"
#include "ir2cpp_runtime/TypeRegistry.h"

namespace ir2cpp_runtime
{

    FIrInterpreter::FIrInterpreter(int32_t InMaxCallDepth)
        : CurrentFrame_(nullptr)
        , MaxCallDepth_(InMaxCallDepth)
        , CurrentCallDepth_(0)
    {
    }

    FIrInterpreter::~FIrInterpreter()
    {
        // 清理残留的栈帧
        FIrStackFrame* Frame = CurrentFrame_;
        while (Frame != nullptr)
        {
            FIrStackFrame* Prev = Frame->PreviousFrame;
            delete Frame;
            Frame = Prev;
        }
        CurrentFrame_ = nullptr;
    }

    int32_t FIrInterpreter::ExecuteMethod(int32_t MethodIndex, FIrRuntimeValue* Args, int32_t ArgCount, FIrRuntimeValue& OutResult)
    {
        // 查找方法条目
        FIrMethodEntry* Entry = FindMethodEntry(MethodIndex);
        if (Entry == nullptr)
        {
            // 方法未注册，委托给调用分发器
            return FIrCallDispatcher::DispatchCall(MethodIndex, Args, ArgCount, OutResult);
        }

        // AOT方法无IR体，委托给调用分发器
        if (Entry->bIsAot)
        {
            return FIrCallDispatcher::DispatchCall(MethodIndex, Args, ArgCount, OutResult);
        }

        // 检查调用栈深度
        if (CurrentCallDepth_ >= MaxCallDepth_)
        {
            // 调用栈溢出，分配并抛出 StackOverflowException 
            FIrTypeRegistry* TypeReg = FIrObjectAllocator::Get().GetTypeRegistry();
            int32_t SoTypeIdx = -1;
            int32_t SoInstanceSize = 0;
            void* SoVTablePtr = nullptr;
            if (TypeReg != nullptr)
            {
                SoTypeIdx = TypeReg->FindByName("System.StackOverflowException");
                if (SoTypeIdx >= 0)
                {
                    const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(SoTypeIdx);
                    if (TypeInfo != nullptr)
                    {
                        SoInstanceSize = TypeInfo->InstanceSize;
                        SoVTablePtr = TypeInfo->VTablePtr;
                    }
                }
                // 未找到特定类型时回退到 System.Exception 
                if (SoTypeIdx < 0)
                {
                    SoTypeIdx = TypeReg->FindByName("System.Exception");
                    if (SoTypeIdx >= 0)
                    {
                        const FIrRuntimeTypeInfo* TypeInfo = TypeReg->GetRuntimeType(SoTypeIdx);
                        if (TypeInfo != nullptr)
                        {
                            SoInstanceSize = TypeInfo->InstanceSize;
                            SoVTablePtr = TypeInfo->VTablePtr;
                        }
                    }
                }
            }
            void* SoExObj = FIrObjectAllocator::Get().Allocate(SoTypeIdx, SoInstanceSize);
            if (SoExObj != nullptr)
            {
                FIrRuntimeObjectHeader* SoHeader = FIrObjectAllocator::GetObjectHeader(SoExObj);
                SoHeader->TypeDefIndex = SoTypeIdx;
                SoHeader->VTablePtr = SoVTablePtr;
                SoHeader->MonitorLock = 0;
                SoHeader->RefCount = 0;
            }
            // 将异常对象设置到当前栈帧，返回 -2 表示异常退出 
            if (CurrentFrame_ != nullptr)
            {
                CurrentFrame_->CurrentException = SoExObj;
                CurrentFrame_->ExTypeIndex = SoTypeIdx;
            }
            OutResult.I4 = 0;
            return -2;
        }

        // 创建新栈帧
        FIrStackFrame* NewFrame = new FIrStackFrame(MethodIndex, Entry->MethodBody, Entry->MethodBodySize);
        NewFrame->PreviousFrame = CurrentFrame_;
        // 保存当前方法的异常处理表到栈帧，供 IrpLeave 查找 finally 使用
        NewFrame->ExHandlers = Entry->ExHandlers;
        NewFrame->ExHandlerCount = Entry->ExHandlerCount;
        CurrentFrame_ = NewFrame;
        CurrentCallDepth_++;

        // 解析方法体头部，初始化局部变量、参数、寄存器
        int32_t InstrStartOffset = ParseMethodBodyHeader(*NewFrame, Entry->MethodBody, Entry->MethodBodySize);

        // 复制参数到栈帧
        int32_t CopyCount = (ArgCount < Entry->ParamCount) ? ArgCount : Entry->ParamCount;
        for (int32_t i = 0; i < CopyCount; ++i)
        {
            NewFrame->SetArg(i, Args[i]);
        }

        // 设置PC到指令区起始
        NewFrame->SetPC(InstrStartOffset);

        // 主执行循环
        int32_t ExecResult = 0;
        while (NewFrame->PC < NewFrame->MethodBodySize)
        {
            // 优先检查异常状态：异常分发优先于正常指令执行
            if (NewFrame->CurrentException != nullptr)
            {
                // 检查是否是 filter 匹配成功后等待跳转到 catch 块
                if (NewFrame->bFilterMatched && NewFrame->ActiveFilterHandlerIdx >= 0)
                {
                    // filter 成功：跳转到对应 catch 块的 HandlerStart
                    const FIrpSerializedExHandler& FilterHandler = Entry->ExHandlers[NewFrame->ActiveFilterHandlerIdx];
                    NewFrame->bFilterMatched = false;
                    NewFrame->ActiveFilterHandlerIdx = -1;
                    NewFrame->SetPC(FilterHandler.HandlerStart);
                    continue;
                }

                // 缓存异常类型索引（避免重复计算）
                if (NewFrame->ExTypeIndex < 0)
                {
                    NewFrame->ExTypeIndex = GetExceptionTypeIndex(NewFrame->CurrentException);
                }

                // 计算查找起始索引：filter 失败后从下一个处理器继续查找
                int32_t StartFrom = (NewFrame->ActiveFilterHandlerIdx >= 0)
                    ? NewFrame->ActiveFilterHandlerIdx + 1 : 0;

                // 查找匹配的异常处理器
                const FIrpSerializedExHandler* Handler = FindExceptionHandler(
                    *NewFrame, Entry->ExHandlers, Entry->ExHandlerCount,
                    NewFrame->ExTypeIndex, StartFrom);

                if (Handler != nullptr)
                {
                    // 计算处理器在数组中的索引
                    int32_t HandlerIdx = static_cast<int32_t>(Handler - Entry->ExHandlers);

                    if (Handler->HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Filter))
                    {
                        // filter 处理器：记录当前正在尝试的 filter 索引，跳转到 filter 块
                        NewFrame->ActiveFilterHandlerIdx = HandlerIdx;
                        NewFrame->SetPC(Handler->FilterStart);
                    }
                    else if (Handler->HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Finally))
                    {
                        // finally 处理器：保存当前 PC 用于 EndFinally 恢复查找，进入 finally 块
                        NewFrame->FinallyReturnPC = NewFrame->PC;
                        NewFrame->bInFinally = true;
                        NewFrame->SetPC(Handler->HandlerStart);
                    }
                    else if (Handler->HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Fault))
                    {
                        // fault 处理器：仅在异常时执行，标记 bInFault，进入 fault 块
                        NewFrame->bInFault = true;
                        NewFrame->SetPC(Handler->HandlerStart);
                    }
                    else
                    {
                        // catch 处理器：清除 filter 标记，进入 catch 块
                        NewFrame->ActiveFilterHandlerIdx = -1;
                        NewFrame->SetPC(Handler->HandlerStart);
                    }
                    continue;
                }
                else
                {
                    // 当前方法无法处理异常，向上抛出到调用者
                    ExecResult = -2; // -2 表示未处理异常
                    break;
                }
            }

            // 解码并执行指令
            int32_t Consumed = ExecuteInstruction(*NewFrame);

            // 检查是否为返回指令
            // 返回指令通过特殊标记处理：PC不变且Consumed==0且非分支
            // 实际上通过检测Ret操作码后的PC状态来判断

            // 如果Consumed > 0，自动推进PC
            if (Consumed > 0)
            {
                NewFrame->AdvancePC(Consumed);
            }
            // Consumed == 0 表示分支指令已手动设置PC，或Ret指令
        }

        // 获取返回值（Ret指令将返回值存储在特定寄存器）
        // TODO: 需要更精确的返回值获取机制
        OutResult = NewFrame->GetReg(0);

        // 保存异常状态（用于跨方法传播）：在 delete 前取出 CurrentException
        void* PendingException = NewFrame->CurrentException;

        // 恢复调用栈
        CurrentFrame_ = NewFrame->PreviousFrame;
        CurrentCallDepth_--;
        delete NewFrame;

        // 跨方法异常传播：如果当前方法未处理异常，提升到调用者帧
        if (ExecResult == -2 && PendingException != nullptr && CurrentFrame_ != nullptr)
        {
            CurrentFrame_->CurrentException = PendingException;
            CurrentFrame_->ExTypeIndex = -1; // 重置缓存，强制重新计算
        }

        return ExecResult;
    }

    int32_t FIrInterpreter::ExecuteInstruction(FIrStackFrame& Frame)
    {
        // 解码指令
        FIrpInstruction Instr;
        int32_t InstrSize = DecodeInstruction(Frame.MethodBody, Frame.PC, Instr);

        if (InstrSize <= 0)
        {
            // 解码失败
            return 0;
        }

        // 检查是否为返回指令
        if (Instr.Opcode == EIrpOpcode::IrpRet)
        {
            // 返回指令：设置PC到方法体末尾以退出循环
            Frame.PC = Frame.MethodBodySize;
            return 0;
        }

        // 分派到对应的指令处理器
        int32_t Consumed = DispatchInstruction(Frame, Instr);

        // 如果处理器返回0，表示分支指令已手动设置PC
        // 如果处理器返回>0，使用处理器返回值作为消耗字节数
        // 如果处理器返回0且非分支指令，使用解码得到的指令大小
        if (Consumed > 0)
        {
            return Consumed;
        }

        // 分支指令返回0，不自动推进PC
        if (IsBranchOpcode(Instr.Opcode))
        {
            return 0;
        }

        // 非分支指令返回0，使用解码大小
        return InstrSize;
    }

    int32_t FIrInterpreter::DecodeInstruction(const uint8_t* Code, int32_t Offset, FIrpInstruction& OutInstr)
    {
        // 指令编码格式：
        // Opcode(2字节) + ResultType(1字节) + OperandCount(1字节) + Operands(N*4字节) + 可选常量载荷
        const uint8_t* Ptr = Code + Offset;

        // 读取Opcode（2字节，小端序）
        uint16_t OpcodeVal = static_cast<uint16_t>(Ptr[0]) | (static_cast<uint16_t>(Ptr[1]) << 8);
        OutInstr.Opcode = static_cast<EIrpOpcode>(OpcodeVal);
        Ptr += 2;

        // 读取ResultType（1字节）
        OutInstr.ResultType = static_cast<EIrpStackType>(*Ptr);
        Ptr += 1;

        // 读取OperandCount（1字节）
        OutInstr.OperandCount = *Ptr;
        Ptr += 1;

        // 读取操作数（每个4字节，小端序）
        // 前4个操作数存入Operands[4]，超过4个存入ExtraOperands 
        OutInstr.ExtraOperands.clear();
        for (uint16_t i = 0; i < OutInstr.OperandCount; ++i)
        {
            int32_t Operand = 0;
            std::memcpy(&Operand, Ptr, sizeof(int32_t));
            if (i < 4)
            {
                OutInstr.Operands[i] = Operand;
            }
            else
            {
                /* 超过4个的操作数存入ExtraOperands */
                OutInstr.ExtraOperands.push_back(Operand);
            }
            Ptr += sizeof(int32_t);
        }
        // 填充剩余操作数为0
        for (uint8_t i = OutInstr.OperandCount; i < 4; ++i)
        {
            OutInstr.Operands[i] = 0;
        }

        // 初始化常量值
        OutInstr.IntConstant = 0;
        OutInstr.FloatConstant = 0.0;

        // 计算基础指令大小
        int32_t BaseSize = 2 + 1 + 1 + OutInstr.OperandCount * sizeof(int32_t);

        // 读取可选的常量载荷
        switch (OutInstr.Opcode)
        {
        case EIrpOpcode::IrpLdcI4:
        {
            // 4字节整数常量
            int32_t ConstVal = 0;
            std::memcpy(&ConstVal, Ptr, sizeof(int32_t));
            OutInstr.IntConstant = static_cast<int64_t>(ConstVal);
            BaseSize += sizeof(int32_t);
            break;
        }

        case EIrpOpcode::IrpLdcI8:
        {
            // 8字节整数常量
            int64_t ConstVal = 0;
            std::memcpy(&ConstVal, Ptr, sizeof(int64_t));
            OutInstr.IntConstant = ConstVal;
            BaseSize += sizeof(int64_t);
            break;
        }

        case EIrpOpcode::IrpLdcR4:
        {
            // 4字节浮点常量
            float ConstVal = 0.0f;
            std::memcpy(&ConstVal, Ptr, sizeof(float));
            OutInstr.FloatConstant = static_cast<double>(ConstVal);
            BaseSize += sizeof(float);
            break;
        }

        case EIrpOpcode::IrpLdcR8:
        {
            // 8字节浮点常量
            double ConstVal = 0.0;
            std::memcpy(&ConstVal, Ptr, sizeof(double));
            OutInstr.FloatConstant = ConstVal;
            BaseSize += sizeof(double);
            break;
        }

        case EIrpOpcode::IrpSwitch:
        {
            // 读取Switch跳转目标数量
            int32_t TargetCount = 0;
            std::memcpy(&TargetCount, Ptr, sizeof(int32_t));
            Ptr += sizeof(int32_t);
            BaseSize += sizeof(int32_t);
            OutInstr.SwitchTargetCount = TargetCount;
            // 读取Switch跳转目标数组（字节偏移）
            OutInstr.SwitchTargets.resize(TargetCount);
            for (int32_t i = 0; i < TargetCount; ++i)
            {
                int32_t TargetOffset = 0;
                std::memcpy(&TargetOffset, Ptr, sizeof(int32_t));
                Ptr += sizeof(int32_t);
                OutInstr.SwitchTargets[i] = TargetOffset;
            }
            BaseSize += TargetCount * sizeof(int32_t);
            break;
        }

        default:
            // 无常量载荷
            // 非Switch指令初始化SwitchTargetCount为-1
            OutInstr.SwitchTargetCount = -1;
            break;
        }

        return BaseSize;
    }

    FIrStackFrame* FIrInterpreter::GetCurrentFrame() const
    {
        return CurrentFrame_;
    }

    void FIrInterpreter::RegisterMethod(int32_t MethodIndex, const FIrMethodEntry& Entry)
    {
        MethodRegistry_[MethodIndex] = Entry;
    }

    void FIrInterpreter::RegisterType(int32_t TypeIndex, const FIrTypeEntry& Entry)
    {
        TypeRegistry_[TypeIndex] = Entry;
    }

    FIrMethodEntry* FIrInterpreter::FindMethodEntry(int32_t MethodIndex)
    {
        auto It = MethodRegistry_.find(MethodIndex);
        if (It != MethodRegistry_.end())
        {
            return &It->second;
        }
        return nullptr;
    }

    FIrTypeEntry* FIrInterpreter::FindTypeEntry(int32_t TypeIndex)
    {
        auto It = TypeRegistry_.find(TypeIndex);
        if (It != TypeRegistry_.end())
        {
            return &It->second;
        }
        return nullptr;
    }

    void FIrInterpreter::RegisterString(int32_t Index, const FString& Str)
    {
        StringTable_[Index] = Str;
    }

    FString FIrInterpreter::FindString(int32_t Index) const
    {
        auto It = StringTable_.find(Index);
        if (It != StringTable_.end())
        {
            return It->second;
        }
        return FString();
    }

    FString FIrInterpreter::FindStringGlobal(int32_t Index)
    {
        // 通过解释器实例访问字符串表
        FIrInterpreter* Interp = FIrCallDispatcher::GetInterpreter();
        if (Interp != nullptr)
        {
            return Interp->FindString(Index);
        }
        return FString();
    }

    int32_t FIrInterpreter::ParseMethodBodyHeader(FIrStackFrame& Frame, const uint8_t* MethodBody, int32_t MethodBodySize)
    {
        // 方法体头部格式：
        // LocalCount(4) + ParamCount(4) + RegCount(4) + ReturnType(1) + InstrCount(4) + ExHandlerCnt(4)
        // + LocalTypes(LocalCount * 1) + ParamTypes(ParamCount * 1)
        // 指令区起始偏移 = 22 + LocalCount + ParamCount

        if (MethodBody == nullptr || MethodBodySize < 22)
        {
            return 0;
        }

        const uint8_t* Ptr = MethodBody;

        // 读取LocalCount
        int32_t LocalCount = 0;
        std::memcpy(&LocalCount, Ptr, sizeof(int32_t));
        Ptr += sizeof(int32_t);

        // 读取ParamCount
        int32_t ParamCount = 0;
        std::memcpy(&ParamCount, Ptr, sizeof(int32_t));
        Ptr += sizeof(int32_t);

        // 读取RegCount
        int32_t RegCount = 0;
        std::memcpy(&RegCount, Ptr, sizeof(int32_t));
        Ptr += sizeof(int32_t);

        // 读取ReturnType
        EIrpStackType ReturnType = static_cast<EIrpStackType>(*Ptr);
        Ptr += 1;

        // 读取InstrCount
        int32_t InstrCount = 0;
        std::memcpy(&InstrCount, Ptr, sizeof(int32_t));
        Ptr += sizeof(int32_t);

        // 读取ExHandlerCnt
        int32_t ExHandlerCnt = 0;
        std::memcpy(&ExHandlerCnt, Ptr, sizeof(int32_t));
        Ptr += sizeof(int32_t);

        // 初始化栈帧的局部变量、参数、寄存器
        Frame.InitLocals(LocalCount);
        Frame.InitArgs(ParamCount);
        Frame.InitRegs(RegCount);

        // 跳过LocalTypes和ParamTypes数组
        int32_t InstrStartOffset = 22 + LocalCount + ParamCount;

        // 读取异常处理表（在类型数组之后、指令区之前或之后）
        // 异常处理表位于指令区之后，在执行时按需解析
        (void)InstrCount;
        (void)ExHandlerCnt;
        (void)ReturnType;

        return InstrStartOffset;
    }

    const FIrpSerializedExHandler* FIrInterpreter::FindExceptionHandler(const FIrStackFrame& Frame,
        const FIrpSerializedExHandler* ExHandlers, int32_t HandlerCount,
        int32_t ExTypeIndex, int32_t StartFrom)
    {
        if (ExHandlers == nullptr || HandlerCount <= 0)
        {
            return nullptr;
        }

        int32_t PC = Frame.PC;

        // 按源码顺序扫描处理表，返回第一个匹配的处理器
        for (int32_t i = StartFrom; i < HandlerCount; ++i)
        {
            const FIrpSerializedExHandler& Handler = ExHandlers[i];

            // 检查 PC 是否在 try 块范围内（字节偏移比较）
            if (PC >= Handler.TryStart && PC < Handler.TryEnd)
            {
                // finally 和 fault 处理器总是匹配（不依赖异常类型）
                if (Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Finally)
                    || Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Fault))
                {
                    return &Handler;
                }

                // filter 处理器：总是进入 filter 块执行判断
                if (Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Filter))
                {
                    return &Handler;
                }

                // catch 处理器：检查类型兼容性
                if (Handler.CatchTypeIndex == -1)
                {
                    // catch all（C# 的 catch {} 或 catch(object)）
                    return &Handler;
                }

                // 完整的类型兼容性检查（含继承链和接口）
                if (IsExceptionTypeCompatible(ExTypeIndex, Handler.CatchTypeIndex))
                {
                    return &Handler;
                }
            }
        }

        return nullptr;
    }

    bool FIrInterpreter::IsExceptionTypeCompatible(int32_t ExTypeIndex, int32_t CatchTypeIndex, int32_t Depth)
    {
        // 递归深度限制，防止循环接口继承导致栈溢出 
        if (Depth > 64)
        {
            return false;
        }

        if (ExTypeIndex < 0 || CatchTypeIndex < 0)
        {
            return false;
        }

        // 精确匹配
        if (ExTypeIndex == CatchTypeIndex)
        {
            return true;
        }

        // 沿继承链向上查找
        int32_t CurrentTypeIdx = ExTypeIndex;
        int32_t Guard = 0; // 防止循环继承导致死循环
        while (CurrentTypeIdx >= 0 && Guard < 1024)
        {
            auto It = TypeRegistry_.find(CurrentTypeIdx);
            if (It == TypeRegistry_.end())
            {
                break;
            }

            const FIrTypeEntry& TypeEntry = It->second;
            if (TypeEntry.ParentTypeIndex == CatchTypeIndex)
            {
                return true;
            }
            // 接口类型检查：遍历异常类型的接口列表
            for (int32_t IfaceIdx : TypeEntry.InterfaceIndices)
            {
                if (IfaceIdx == CatchTypeIndex)
                {
                    return true;
                }
                // 递归检查接口的继承链（接口继承接口）
                if (IsExceptionTypeCompatible(IfaceIdx, CatchTypeIndex, Depth + 1))
                {
                    return true;
                }
            }
            CurrentTypeIdx = TypeEntry.ParentTypeIndex;
            ++Guard;
        }

        return false;
    }

    int32_t FIrInterpreter::GetExceptionTypeIndex(void* ExceptionObj)
    {
        if (ExceptionObj == nullptr)
        {
            return -1;
        }

        // 从对象头获取运行时类型索引
        // 托管对象布局：[FIrRuntimeObjectHeader][实例数据]
        // 异常对象指针指向实例数据起始，头部在前
        const FIrRuntimeObjectHeader* Header = reinterpret_cast<const FIrRuntimeObjectHeader*>(ExceptionObj) - 1;
        return Header->TypeDefIndex;
    }

    const FIrpSerializedExHandler* FIrInterpreter::FindFinallyForPC(
        const FIrpSerializedExHandler* ExHandlers, int32_t HandlerCount, int32_t PC)
    {
        if (ExHandlers == nullptr || HandlerCount <= 0)
        {
            return nullptr;
        }

        // 查找包含 PC 的 finally 处理器（仅匹配 Finally 类型，不匹配 Fault）
        for (int32_t i = 0; i < HandlerCount; ++i)
        {
            const FIrpSerializedExHandler& Handler = ExHandlers[i];
            if (PC >= Handler.TryStart && PC < Handler.TryEnd
                && Handler.HandlerKind == static_cast<uint8_t>(EIrpHandlerKind::Finally))
            {
                return &Handler;
            }
        }

        return nullptr;
    }

    int32_t FIrInterpreter::DispatchInstruction(FIrStackFrame& Frame, const FIrpInstruction& Instr)
    {
        uint8_t Category = GetOpcodeCategory(Instr.Opcode);

        switch (Category)
        {
        case 0x01: // 常量载入
            return FIrInstHandlers::HandleConstantLoad(Frame, Instr);

        case 0x02: // 算术运算
            return FIrInstHandlers::HandleArithmetic(Frame, Instr);

        case 0x03: // 位运算
            return FIrInstHandlers::HandleBitwise(Frame, Instr);

        case 0x04: // 比较运算
            return FIrInstHandlers::HandleComparison(Frame, Instr);

        case 0x05: // 类型转换
            return FIrInstHandlers::HandleConversion(Frame, Instr);

        case 0x06: // 变量读写
            return FIrInstHandlers::HandleVariableAccess(Frame, Instr);

        case 0x07: // 对象操作
            return FIrInstHandlers::HandleObjectOp(Frame, Instr);

        case 0x08: // 方法调用
            return FIrInstHandlers::HandleMethodCall(Frame, Instr);

        case 0x09: // 控制流
            return FIrInstHandlers::HandleControlFlow(Frame, Instr);

        case 0x0A: // 类型操作
            return FIrInstHandlers::HandleTypeOp(Frame, Instr);

        case 0x0B: // 数组操作
            return FIrInstHandlers::HandleArrayOp(Frame, Instr);

        case 0x0C: // 间接访问
            return FIrInstHandlers::HandleIndirect(Frame, Instr);

        case 0x0D: // 异常处理
            return FIrInstHandlers::HandleException(Frame, Instr);

        case 0x0E: // Unity特有
            return FIrInstHandlers::HandleUnity(Frame, Instr);

        default:
            // 未知指令类别
            return 0;
        }
    }

} // namespace ir2cpp_runtime
