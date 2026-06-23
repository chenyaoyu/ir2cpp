#include "ir2cpp_runtime/StackFrame.h"

namespace ir2cpp_runtime
{

    FIrStackFrame::FIrStackFrame(int32_t InMethodIndex, const uint8_t* InMethodBody, int32_t InMethodBodySize)
        : PC(0)
        , MethodIndex(InMethodIndex)
        , MethodBody(InMethodBody)
        , MethodBodySize(InMethodBodySize)
        , PreviousFrame(nullptr)
        , CurrentException(nullptr)
        , HandlerChain(nullptr)
        , bInFinally(false)
        , FinallyReturnPC(-1)
        , bInFault(false)
        , ActiveFilterHandlerIdx(-1)
        , bFilterMatched(false)
        , ExTypeIndex(-1)
        , ExHandlers(nullptr)
        , ExHandlerCount(0)
        , PendingLeaveTarget(-1)
    {
    }

    FIrRuntimeValue& FIrStackFrame::GetLocal(int32_t Index)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Locals.size()));
        return Locals[Index];
    }

    void FIrStackFrame::SetLocal(int32_t Index, const FIrRuntimeValue& Value)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Locals.size()));
        Locals[Index] = Value;
    }

    FIrRuntimeValue& FIrStackFrame::GetArg(int32_t Index)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Args.size()));
        return Args[Index];
    }

    void FIrStackFrame::SetArg(int32_t Index, const FIrRuntimeValue& Value)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Args.size()));
        Args[Index] = Value;
    }

    FIrRuntimeValue& FIrStackFrame::GetReg(int32_t Index)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Regs.size()));
        return Regs[Index];
    }

    void FIrStackFrame::SetReg(int32_t Index, const FIrRuntimeValue& Value)
    {
        assert(Index >= 0 && Index < static_cast<int32_t>(Regs.size()));
        Regs[Index] = Value;
    }

    void FIrStackFrame::AdvancePC(int32_t ConsumedBytes)
    {
        PC += ConsumedBytes;
    }

    void FIrStackFrame::SetPC(int32_t AbsoluteOffset)
    {
        assert(AbsoluteOffset >= 0 && AbsoluteOffset < MethodBodySize);
        PC = AbsoluteOffset;
    }

    void FIrStackFrame::InitLocals(int32_t Count)
    {
        Locals.resize(Count);
        std::memset(Locals.data(), 0, sizeof(FIrRuntimeValue) * Count);
    }

    void FIrStackFrame::InitArgs(int32_t Count)
    {
        Args.resize(Count);
        std::memset(Args.data(), 0, sizeof(FIrRuntimeValue) * Count);
    }

    void FIrStackFrame::InitRegs(int32_t Count)
    {
        Regs.resize(Count);
        std::memset(Regs.data(), 0, sizeof(FIrRuntimeValue) * Count);
    }

} // namespace ir2cpp_runtime
