#include "Interpreter/StackFrame.h"
#include "HAL/PlatformMath.h"

FIrStackFrame::FIrStackFrame(int32_t InRegCount, int32_t InParamCount)
    : IntRegs(nullptr)
    , FloatRegs(nullptr)
    , RefRegs(nullptr)
    , RegTypes(nullptr)
    , RegCount(InRegCount)
    , ParamCount(InParamCount)
{
    if (RegCount > 0)
    {
        /* 分配整数寄存器数组，初始化为 0 */
        IntRegs = static_cast<int64_t*>(FMemory::Malloc(RegCount * sizeof(int64_t), alignof(int64_t)));
        FMemory::Memzero(IntRegs, RegCount * sizeof(int64_t));

        /* 分配浮点寄存器数组，初始化为 0 */
        FloatRegs = static_cast<double*>(FMemory::Malloc(RegCount * sizeof(double), alignof(double)));
        FMemory::Memzero(FloatRegs, RegCount * sizeof(double));

        /* 分配引用寄存器数组，初始化为 nullptr */
        RefRegs = static_cast<void**>(FMemory::Malloc(RegCount * sizeof(void*), alignof(void*)));
        FMemory::Memzero(RefRegs, RegCount * sizeof(void*));

        /* 分配寄存器类型数组，初始化为 I4 */
        RegTypes = static_cast<EIrpStackType*>(FMemory::Malloc(RegCount * sizeof(EIrpStackType), alignof(EIrpStackType)));
        for (int32_t i = 0; i < RegCount; ++i)
        {
            RegTypes[i] = EIrpStackType::I4;
        }
    }
}

FIrStackFrame::~FIrStackFrame()
{
    if (IntRegs)
    {
        FMemory::Free(IntRegs);
        IntRegs = nullptr;
    }
    if (FloatRegs)
    {
        FMemory::Free(FloatRegs);
        FloatRegs = nullptr;
    }
    if (RefRegs)
    {
        FMemory::Free(RefRegs);
        RefRegs = nullptr;
    }
    if (RegTypes)
    {
        FMemory::Free(RegTypes);
        RegTypes = nullptr;
    }

    /* 释放栈帧持有的动态分配内存块 */
    for (void* Block : OwnedMemoryBlocks)
    {
        if (Block)
        {
            FMemory::Free(Block);
        }
    }
    OwnedMemoryBlocks.Empty();

    /* 释放栈帧持有的独立堆分配字符串指针（修复 P0-3）
     *  必须调用 delete 以正确调用 FString 析构函数，释放内部缓冲区 */
    for (FString* StrPtr : OwnedStringPtrs)
    {
        if (StrPtr)
        {
            delete StrPtr;
        }
    }
    OwnedStringPtrs.Empty();

    /* 清空栈帧持有的字符串 */
    OwnedStrings.Empty();
}

int64_t FIrStackFrame::GetIntReg(int32_t Index) const
{
    /* 边界检查，越界返回 0 */
    if (Index < 0 || Index >= RegCount || !IntRegs)
    {
        return 0;
    }
    return IntRegs[Index];
}

void FIrStackFrame::SetIntReg(int32_t Index, int64_t Value)
{
    /* 边界检查，越界直接返回 */
    if (Index < 0 || Index >= RegCount || !IntRegs)
    {
        return;
    }
    IntRegs[Index] = Value;
}

double FIrStackFrame::GetFloatReg(int32_t Index) const
{
    /* 边界检查，越界返回 0.0 */
    if (Index < 0 || Index >= RegCount || !FloatRegs)
    {
        return 0.0;
    }
    return FloatRegs[Index];
}

void FIrStackFrame::SetFloatReg(int32_t Index, double Value)
{
    /* 边界检查，越界直接返回 */
    if (Index < 0 || Index >= RegCount || !FloatRegs)
    {
        return;
    }
    FloatRegs[Index] = Value;
}

void* FIrStackFrame::GetRefReg(int32_t Index) const
{
    /* 边界检查，越界返回 nullptr */
    if (Index < 0 || Index >= RegCount || !RefRegs)
    {
        return nullptr;
    }
    return RefRegs[Index];
}

void FIrStackFrame::SetRefReg(int32_t Index, void* Value)
{
    /* 边界检查，越界直接返回 */
    if (Index < 0 || Index >= RegCount || !RefRegs)
    {
        return;
    }
    RefRegs[Index] = Value;
}

EIrpStackType FIrStackFrame::GetRegType(int32_t Index) const
{
    /* 边界检查，越界返回 I4 作为默认值 */
    if (Index < 0 || Index >= RegCount || !RegTypes)
    {
        return EIrpStackType::I4;
    }
    return RegTypes[Index];
}

void FIrStackFrame::SetRegType(int32_t Index, EIrpStackType Type)
{
    /* 边界检查，越界直接返回 */
    if (Index < 0 || Index >= RegCount || !RegTypes)
    {
        return;
    }
    RegTypes[Index] = Type;
}
