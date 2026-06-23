#include "CrossDomainCallAnalyzer.h"

FIrCrossDomainCallAnalyzer::FIrCrossDomainCallAnalyzer()
    : TypeDefs(nullptr)
    , MethodDefs(nullptr)
    , IrMethods(nullptr)
    , StringTable(nullptr)
{
}

FIrCrossDomainCallAnalyzer::~FIrCrossDomainCallAnalyzer()
{
}

void FIrCrossDomainCallAnalyzer::SetTypeDefs(const TArray<FIrpTypeDefinition>* InTypeDefs)
{
    TypeDefs = InTypeDefs;
}

void FIrCrossDomainCallAnalyzer::SetMethodDefs(const TArray<FIrpMethodDefinition>* InMethodDefs)
{
    MethodDefs = InMethodDefs;
}

void FIrCrossDomainCallAnalyzer::SetIrMethods(const TArray<FIrpMethod>* InIrMethods)
{
    IrMethods = InIrMethods;
}

void FIrCrossDomainCallAnalyzer::SetStringTable(const TArray<FString>* InStringTable)
{
    StringTable = InStringTable;
}

bool FIrCrossDomainCallAnalyzer::AnalyzeCrossDomainCalls(const TArray<FIrpMethodDefinition>& Methods)
{
    Clear();

    if (!MethodDefs || !IrMethods)
    {
        Errors.Add(TEXT("AnalyzeCrossDomainCalls: 方法定义表或IR方法体表未设置"));
        return false;
    }

    /* 遍历所有方法，分析方法体中的跨域调用 */
    for (int32_t MethodIndex = 0; MethodIndex < Methods.Num(); ++MethodIndex)
    {
        const FIrpMethodDefinition& MethodDef = Methods[MethodIndex];

        /* 只分析有IR代码的热更新方法 */
        if (MethodDef.IrCodeOffset < 0)
        {
            /* AOT方法没有IR代码，跳过 */
            continue;
        }

        AnalyzeMethodBody(MethodIndex);
    }

    /* 生成wrapper请求列表 */
    GenerateWrapperRequestList();

    return Errors.Num() == 0;
}

EIrAnalyzerCallDirection FIrCrossDomainCallAnalyzer::ClassifyCallDirection(int32_t CallerMethodId, int32_t CalleeMethodId) const
{
    bool bCallerIsHotUpdate = IsHotUpdateMethod(CallerMethodId);
    bool bCalleeIsHotUpdate = IsHotUpdateMethod(CalleeMethodId);

    if (!bCallerIsHotUpdate && bCalleeIsHotUpdate)
    {
        return EIrAnalyzerCallDirection::AotToHotUpdate;
    }
    else if (bCallerIsHotUpdate && !bCalleeIsHotUpdate)
    {
        return EIrAnalyzerCallDirection::HotUpdateToAot;
    }
    else
    {
        /* 同域调用（都是热更新或都是AOT） */
        return EIrAnalyzerCallDirection::HotUpdateToHotUpdate;
    }
}

const TArray<FIrBoxingSite>& FIrCrossDomainCallAnalyzer::CollectBoxingSites() const
{
    return BoxingSites;
}

const TArray<FIrWrapperRequest>& FIrCrossDomainCallAnalyzer::GenerateWrapperRequestList() const
{
    /* 如果已经生成过wrapper请求列表，直接返回 */
    if (WrapperRequests.Num() > 0)
    {
        return WrapperRequests;
    }

    /* 根据跨域调用点生成wrapper请求 */
    TSet<uint64> ProcessedMethods;

    for (const FIrCrossDomainCallSite& CallSite : CallSites)
    {
        /* 同域调用不需要wrapper */
        if (CallSite.Direction == EIrAnalyzerCallDirection::HotUpdateToHotUpdate)
        {
            continue;
        }

        /* 去重：每个方法+方向组合只生成一个wrapper请求
         * 使用uint64作为去重键，高32位为方法索引，低32位为方向，避免溢出 */
        uint64 DedupKey = (static_cast<uint64>(CallSite.CalleeMethodIndex) << 32) |
                          static_cast<uint64>(CallSite.Direction);
        if (ProcessedMethods.Contains(DedupKey))
        {
            continue;
        }
        ProcessedMethods.Add(DedupKey);

        FIrWrapperRequest Request;
        Request.MethodIndex = CallSite.CalleeMethodIndex;
        Request.Direction = CallSite.Direction;
        Request.WrapperType = CallSite.WrapperType;
        Request.MethodName = GetMethodName(CallSite.CalleeMethodIndex);
        Request.bNeedsBoxing = CallSite.bNeedsBoxing;
        Request.BoxedParamIndices = CallSite.BoxedParamIndices;

        /* 获取方法参数数量和返回值信息 */
        if (MethodDefs && CallSite.CalleeMethodIndex >= 0 &&
            CallSite.CalleeMethodIndex < MethodDefs->Num())
        {
            const FIrpMethodDefinition& MethodDef = (*MethodDefs)[CallSite.CalleeMethodIndex];
            Request.ParamCount = MethodDef.ParamCount;
            Request.bHasReturn = (MethodDef.ReturnTypeIndex >= 0);
            Request.bIsValueTypeReturn = IsValueType(MethodDef.ReturnTypeIndex);
        }

        WrapperRequests.Add(Request);
    }

    return WrapperRequests;
}

bool FIrCrossDomainCallAnalyzer::SerializeWrapperRequests(TArray<uint8>& OutData) const
{
    OutData.Empty();

    /* 确保wrapper请求列表已生成 */
    if (WrapperRequests.Num() == 0)
    {
        GenerateWrapperRequestList();
    }

    /* 文件头：魔数 + 版本 + 请求数量 */
    WriteInt32(OutData, 0x49524344); /* "IRCD" - IR Cross Domain */
    WriteInt32(OutData, 1);          /* 版本号 */
    WriteInt32(OutData, WrapperRequests.Num());

    /* 序列化每个wrapper请求 */
    for (const FIrWrapperRequest& Request : WrapperRequests)
    {
        WriteInt32(OutData, Request.MethodIndex);
        WriteInt32(OutData, static_cast<int32_t>(Request.Direction));
        WriteInt32(OutData, static_cast<int32_t>(Request.WrapperType));
        WriteString(OutData, Request.MethodName);
        WriteInt32(OutData, Request.ParamCount);
        WriteInt32(OutData, Request.bHasReturn ? 1 : 0);
        WriteInt32(OutData, Request.bIsValueTypeReturn ? 1 : 0);

        /* 序列化装箱参数索引列表 */
        WriteInt32(OutData, Request.BoxedParamIndices.Num());
        for (int32_t Index : Request.BoxedParamIndices)
        {
            WriteInt32(OutData, Index);
        }
    }

    return true;
}

const TArray<FIrCrossDomainCallSite>& FIrCrossDomainCallAnalyzer::GetCallSites() const
{
    return CallSites;
}

const TArray<FString>& FIrCrossDomainCallAnalyzer::GetErrors() const
{
    return Errors;
}

void FIrCrossDomainCallAnalyzer::Clear()
{
    CallSites.Empty();
    BoxingSites.Empty();
    WrapperRequests.Empty();
    Errors.Empty();
}

bool FIrCrossDomainCallAnalyzer::IsHotUpdateMethod(int32_t MethodIndex) const
{
    if (!MethodDefs || MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        return false;
    }

    const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];

    /* IrCodeOffset >= 0 表示有IR代码，是热更新方法 */
    return MethodDef.IrCodeOffset >= 0;
}

EIrAnalyzerWrapperType FIrCrossDomainCallAnalyzer::InferWrapperType(int32_t CallerMethodId, int32_t CalleeMethodId) const
{
    if (!MethodDefs || CalleeMethodId < 0 || CalleeMethodId >= MethodDefs->Num())
    {
        return EIrAnalyzerWrapperType::DirectCall;
    }

    const FIrpMethodDefinition& CalleeMethodDef = (*MethodDefs)[CalleeMethodId];

    /* 检查是否有值类型参数需要装箱 */
    bool bHasValueTypeParam = false;
    for (int32_t TypeIndex : CalleeMethodDef.ParameterTypeIndices)
    {
        if (IsValueType(TypeIndex))
        {
            bHasValueTypeParam = true;
            break;
        }
    }

    /* 检查返回值是否为值类型 */
    bool bIsValueTypeReturn = IsValueType(CalleeMethodDef.ReturnTypeIndex);

    /* 如果有值类型参数或值类型返回，需要装箱/拆箱thunk */
    if (bHasValueTypeParam || bIsValueTypeReturn)
    {
        return EIrAnalyzerWrapperType::BoxThunk;
    }

    /* 跨域调用使用适配器调用 */
    EIrAnalyzerCallDirection Direction = ClassifyCallDirection(CallerMethodId, CalleeMethodId);
    if (Direction == EIrAnalyzerCallDirection::AotToHotUpdate ||
        Direction == EIrAnalyzerCallDirection::HotUpdateToAot)
    {
        return EIrAnalyzerWrapperType::AdapterCall;
    }

    return EIrAnalyzerWrapperType::DirectCall;
}

TArray<int32_t> FIrCrossDomainCallAnalyzer::CollectBoxedParamIndices(int32_t MethodIndex) const
{
    TArray<int32_t> Indices;

    if (!MethodDefs || MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        return Indices;
    }

    const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];

    /* 收集所有值类型参数的索引 */
    for (int32_t i = 0; i < MethodDef.ParameterTypeIndices.Num(); ++i)
    {
        if (IsValueType(MethodDef.ParameterTypeIndices[i]))
        {
            Indices.Add(i);
        }
    }

    return Indices;
}

bool FIrCrossDomainCallAnalyzer::IsValueTypeReturn(int32_t MethodIndex) const
{
    if (!MethodDefs || MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        return false;
    }

    const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];
    return IsValueType(MethodDef.ReturnTypeIndex);
}

bool FIrCrossDomainCallAnalyzer::IsValueType(int32_t TypeIndex) const
{
    if (!TypeDefs || TypeIndex < 0 || TypeIndex >= TypeDefs->Num())
    {
        return false;
    }

    const FIrpTypeDefinition& TypeDef = (*TypeDefs)[TypeIndex];
    return TypeDef.bIsValueType || TypeDef.bIsEnum;
}

FString FIrCrossDomainCallAnalyzer::GetMethodName(int32_t MethodIndex) const
{
    if (!MethodDefs || !StringTable || MethodIndex < 0 || MethodIndex >= MethodDefs->Num())
    {
        return FString();
    }

    const FIrpMethodDefinition& MethodDef = (*MethodDefs)[MethodIndex];

    /* 通过字符串引用索引获取方法名 */
    if (MethodDef.NameStringRef >= 0 && MethodDef.NameStringRef < StringTable->Num())
    {
        return (*StringTable)[MethodDef.NameStringRef];
    }

    return FString();
}

void FIrCrossDomainCallAnalyzer::AnalyzeMethodBody(int32_t MethodIndex)
{
    if (!IrMethods || MethodIndex < 0)
    {
        return;
    }

    /* 通过MethodDefIndex查找对应的IR方法体
     * IrMethods数组的索引可能与MethodDefs数组的索引不一致
     * 需要遍历IrMethods查找MethodDefIndex匹配的项 */
    const FIrpMethod* IrMethod = nullptr;
    for (const FIrpMethod& Method : *IrMethods)
    {
        if (Method.MethodDefIndex == MethodIndex)
        {
            IrMethod = &Method;
            break;
        }
    }

    if (!IrMethod)
    {
        /* 未找到对应的IR方法体，跳过 */
        return;
    }

    /* 遍历方法体中的所有指令 */
    for (int32_t InstIndex = 0; InstIndex < IrMethod->Instructions.Num(); ++InstIndex)
    {
        const FIrpInstruction& Inst = IrMethod->Instructions[InstIndex];

        /* 检查是否为调用指令 */
        if (IsCallOpcode(Inst.Opcode))
        {
            /* 调用指令的操作数0为被调用方法索引 */
            int32_t CalleeMethodIndex = Inst.Operands[0];

            if (CalleeMethodIndex < 0)
            {
                continue;
            }

            /* 分类调用方向 */
            EIrAnalyzerCallDirection Direction = ClassifyCallDirection(MethodIndex, CalleeMethodIndex);

            /* 同域调用不需要wrapper，跳过 */
            if (Direction == EIrAnalyzerCallDirection::HotUpdateToHotUpdate)
            {
                /* 但仍需检查装箱/拆箱需求 */
                continue;
            }

            /* 记录跨域调用点 */
            FIrCrossDomainCallSite CallSite;
            CallSite.CallerMethodIndex = MethodIndex;
            CallSite.CalleeMethodIndex = CalleeMethodIndex;
            CallSite.Direction = Direction;
            CallSite.WrapperType = InferWrapperType(MethodIndex, CalleeMethodIndex);
            CallSite.CallInstructionOffset = InstIndex;
            CallSite.BoxedParamIndices = CollectBoxedParamIndices(CalleeMethodIndex);
            CallSite.bNeedsBoxing = (CallSite.BoxedParamIndices.Num() > 0);
            CallSite.bNeedsUnboxing = IsValueTypeReturn(CalleeMethodIndex);

            CallSites.Add(CallSite);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpBox)
        {
            /* 装箱指令 */
            FIrBoxingSite BoxingSite;
            BoxingSite.MethodIndex = MethodIndex;
            BoxingSite.InstructionOffset = InstIndex;
            BoxingSite.ValueTypeIndex = Inst.Operands[0];
            BoxingSite.bIsBox = true;
            BoxingSites.Add(BoxingSite);
        }
        else if (Inst.Opcode == EIrpOpcode::IrpUnbox)
        {
            /* 拆箱指令 */
            FIrBoxingSite BoxingSite;
            BoxingSite.MethodIndex = MethodIndex;
            BoxingSite.InstructionOffset = InstIndex;
            BoxingSite.ValueTypeIndex = Inst.Operands[0];
            BoxingSite.bIsBox = false;
            BoxingSites.Add(BoxingSite);
        }
    }
}

void FIrCrossDomainCallAnalyzer::WriteInt32(TArray<uint8>& OutData, int32_t Value) const
{
    /* 小端序写入int32 */
    OutData.Add(static_cast<uint8>(Value & 0xFF));
    OutData.Add(static_cast<uint8>((Value >> 8) & 0xFF));
    OutData.Add(static_cast<uint8>((Value >> 16) & 0xFF));
    OutData.Add(static_cast<uint8>((Value >> 24) & 0xFF));
}

void FIrCrossDomainCallAnalyzer::WriteString(TArray<uint8>& OutData, const FString& Str) const
{
    /* 字符串序列化格式：长度(4字节) + UTF-8数据 */
    FTCHARToUTF8 UTF8String(*Str);
    int32_t Length = UTF8String.Length();

    WriteInt32(OutData, Length);

    for (int32_t i = 0; i < Length; ++i)
    {
        OutData.Add(static_cast<uint8>(UTF8String.Get()[i]));
    }
}
