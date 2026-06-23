#include "Debug/DebugInfoGenerator.h"
#include "Metadata/MetadataTypes.h"
#include "DllFormat.h"

FIrDebugInfoGenerator::FIrDebugInfoGenerator()
{
}

FIrDebugInfoGenerator::~FIrDebugInfoGenerator()
{
    Clear();
}

FIrMethodDebugInfo* FIrDebugInfoGenerator::GenerateMethodDebugInfo(FIrMethodDef* Method)
{
    FScopeLock Lock(&GeneratorLock);

    if (!Method)
    {
        return nullptr;
    }

    /* 检查是否已生成 */
    FIrMethodDebugInfo** Existing = MethodDebugInfoMap.Find(Method->Name);
    if (Existing && *Existing)
    {
        return *Existing;
    }

    /* 创建新的方法调试信息 */
    FIrMethodDebugInfo* DebugInfo = new FIrMethodDebugInfo();
    DebugInfo->MethodName = Method->Name;

    /* 从方法定义中提取参数信息 */
    for (int32_t i = 0; i < Method->ParamCount && i < Method->ParamTypes.Num(); ++i)
    {
        FIrDebugVarEntry ParamEntry;
        ParamEntry.RegIndex = i;
        ParamEntry.VarName = FString::Printf(TEXT("param%d"), i);
        ParamEntry.VarType = Method->ParamTypes[i];
        ParamEntry.bIsParameter = true;
        DebugInfo->ParameterTable.Add(ParamEntry);
    }

    /* 从方法定义中提取局部变量信息 */
    for (int32_t i = 0; i < Method->LocalCount && i < Method->LocalTypes.Num(); ++i)
    {
        FIrDebugVarEntry LocalEntry;
        LocalEntry.RegIndex = Method->ParamCount + i;
        LocalEntry.VarName = FString::Printf(TEXT("local%d"), i);
        LocalEntry.VarType = Method->LocalTypes[i];
        LocalEntry.bIsParameter = false;
        DebugInfo->LocalVariableTable.Add(LocalEntry);
    }

    /* 注册到映射表 */
    MethodDebugInfoMap.Add(Method->Name, DebugInfo);
    AllMethodDebugInfos.Add(DebugInfo);

    return DebugInfo;
}

void FIrDebugInfoGenerator::GenerateTypeDebugInfo(FIrTypeDef* Type)
{
    FScopeLock Lock(&GeneratorLock);

    if (!Type)
    {
        return;
    }

    /* 为类型的所有方法生成调试信息 */
    for (FIrMethodDef* Method : Type->Methods)
    {
        if (Method && Method->bIsHotUpdate)
        {
            GenerateMethodDebugInfo(Method);
        }
    }
}

bool FIrDebugInfoGenerator::LoadFromSerializedData(const uint8* DebugData, int32_t DebugDataSize,
                                                     const TArray<FString>& StringTable)
{
    FScopeLock Lock(&GeneratorLock);

    if (!DebugData || DebugDataSize <= 0)
    {
        return false;
    }

    /* 调试段数据格式：
     * [MethodDebugInfoCount:4]
     * [FIrpSerializedMethodDebugInfo * MethodDebugInfoCount]
     * [LineEntryCount:4]
     * [FIrpSerializedDebugLineEntry * LineEntryCount]
     * [VarEntryCount:4]
     * [FIrpSerializedDebugVarEntry * VarEntryCount]
     */
    const uint8* Ptr = DebugData;
    int32_t Offset = 0;

    /* 读取方法调试信息数量 */
    int32_t MethodDebugInfoCount = *reinterpret_cast<const int32_t*>(Ptr + Offset);
    Offset += sizeof(int32_t);

    /* 读取序列化方法调试信息数组 */
    TArray<FIrpSerializedMethodDebugInfo> SerializedMethodInfos;
    SerializedMethodInfos.SetNumUninitialized(MethodDebugInfoCount);
    FMemory::Memcpy(SerializedMethodInfos.GetData(), Ptr + Offset,
                     MethodDebugInfoCount * sizeof(FIrpSerializedMethodDebugInfo));
    Offset += MethodDebugInfoCount * sizeof(FIrpSerializedMethodDebugInfo);

    /* 读取行号表数量 */
    int32_t LineEntryCount = *reinterpret_cast<const int32_t*>(Ptr + Offset);
    Offset += sizeof(int32_t);

    /* 读取序列化行号表数组 */
    TArray<FIrpSerializedDebugLineEntry> SerializedLineEntries;
    SerializedLineEntries.SetNumUninitialized(LineEntryCount);
    FMemory::Memcpy(SerializedLineEntries.GetData(), Ptr + Offset,
                     LineEntryCount * sizeof(FIrpSerializedDebugLineEntry));
    Offset += LineEntryCount * sizeof(FIrpSerializedDebugLineEntry);

    /* 读取变量表数量 */
    int32_t VarEntryCount = *reinterpret_cast<const int32_t*>(Ptr + Offset);
    Offset += sizeof(int32_t);

    /* 读取序列化变量表数组 */
    TArray<FIrpSerializedDebugVarEntry> SerializedVarEntries;
    SerializedVarEntries.SetNumUninitialized(VarEntryCount);
    FMemory::Memcpy(SerializedVarEntries.GetData(), Ptr + Offset,
                     VarEntryCount * sizeof(FIrpSerializedDebugVarEntry));
    Offset += VarEntryCount * sizeof(FIrpSerializedDebugVarEntry);

    /* 构建运行时调试信息 */
    for (int32_t i = 0; i < MethodDebugInfoCount; ++i)
    {
        const FIrpSerializedMethodDebugInfo& SerializedInfo = SerializedMethodInfos[i];

        FIrMethodDebugInfo* DebugInfo = new FIrMethodDebugInfo();

        /* 从字符串表获取方法名 */
        if (SerializedInfo.MethodNameStringRef >= 0 && SerializedInfo.MethodNameStringRef < StringTable.Num())
        {
            DebugInfo->MethodName = StringTable[SerializedInfo.MethodNameStringRef];
        }

        /* 从字符串表获取源文件路径 */
        if (SerializedInfo.SourceFileStringRef >= 0 && SerializedInfo.SourceFileStringRef < StringTable.Num())
        {
            DebugInfo->SourceFile = StringTable[SerializedInfo.SourceFileStringRef];
        }

        /* 构建行号映射表 */
        BuildLineTable(SerializedLineEntries, SerializedInfo.LineTableStartIndex,
                        SerializedInfo.LineTableCount, DebugInfo->LineNumberTable);

        /* 构建变量映射表（局部变量和参数分开构建） */
        TArray<FIrDebugVarEntry> AllVars;
        BuildVarTable(SerializedVarEntries, SerializedInfo.VarTableStartIndex,
                       SerializedInfo.VarTableCount, StringTable, false, AllVars);

        /* 根据bIsParameter标志分离局部变量和参数 */
        for (FIrDebugVarEntry& Var : AllVars)
        {
            if (Var.bIsParameter)
            {
                DebugInfo->ParameterTable.Add(Var);
            }
            else
            {
                DebugInfo->LocalVariableTable.Add(Var);
            }
        }

        /* 注册到映射表 */
        MethodDebugInfoMap.Add(DebugInfo->MethodName, DebugInfo);
        AllMethodDebugInfos.Add(DebugInfo);
    }

    return true;
}

int32_t FIrDebugInfoGenerator::FindSourceLine(FIrMethodDef* Method, int32_t IrOffset) const
{
    FScopeLock Lock(&GeneratorLock);

    if (!Method)
    {
        return 0;
    }

    FIrMethodDebugInfo* const* Found = MethodDebugInfoMap.Find(Method->Name);
    if (Found && *Found)
    {
        return (*Found)->FindSourceLine(IrOffset);
    }

    return 0;
}

FString FIrDebugInfoGenerator::FindSourceFile(FIrMethodDef* Method) const
{
    FScopeLock Lock(&GeneratorLock);

    if (!Method)
    {
        return TEXT("");
    }

    FIrMethodDebugInfo* const* Found = MethodDebugInfoMap.Find(Method->Name);
    if (Found && *Found)
    {
        return (*Found)->SourceFile;
    }

    return TEXT("");
}

FIrMethodDebugInfo* FIrDebugInfoGenerator::FindMethodDebugInfo(const FString& MethodName) const
{
    FScopeLock Lock(&GeneratorLock);

    FIrMethodDebugInfo* const* Found = MethodDebugInfoMap.Find(MethodName);
    if (Found)
    {
        return *Found;
    }

    return nullptr;
}

void FIrDebugInfoGenerator::Clear()
{
    FScopeLock Lock(&GeneratorLock);

    /* 释放所有方法调试信息 */
    for (FIrMethodDebugInfo* DebugInfo : AllMethodDebugInfos)
    {
        delete DebugInfo;
    }

    AllMethodDebugInfos.Empty();
    MethodDebugInfoMap.Empty();
}

void FIrDebugInfoGenerator::BuildLineTable(const TArray<FIrpSerializedDebugLineEntry>& LineEntries,
                                              int32_t StartIndex, int32_t Count,
                                              TArray<FIrDebugLineEntry>& OutTable)
{
    OutTable.Reserve(Count);

    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t EntryIndex = StartIndex + i;
        if (EntryIndex >= 0 && EntryIndex < LineEntries.Num())
        {
            const FIrpSerializedDebugLineEntry& Entry = LineEntries[EntryIndex];
            OutTable.Add(FIrDebugLineEntry(Entry.IrOffset, Entry.SourceLine));
        }
    }

    /* 按IrOffset排序，确保二分查找正确 */
    OutTable.Sort([](const FIrDebugLineEntry& A, const FIrDebugLineEntry& B)
    {
        return A.IrOffset < B.IrOffset;
    });
}

void FIrDebugInfoGenerator::BuildVarTable(const TArray<FIrpSerializedDebugVarEntry>& VarEntries,
                                             int32_t StartIndex, int32_t Count,
                                             const TArray<FString>& StringTable,
                                             bool bIsParameter,
                                             TArray<FIrDebugVarEntry>& OutTable)
{
    OutTable.Reserve(Count);

    for (int32_t i = 0; i < Count; ++i)
    {
        int32_t EntryIndex = StartIndex + i;
        if (EntryIndex >= 0 && EntryIndex < VarEntries.Num())
        {
            const FIrpSerializedDebugVarEntry& Entry = VarEntries[EntryIndex];

            FIrDebugVarEntry VarEntry;
            VarEntry.RegIndex = Entry.RegIndex;
            VarEntry.VarType = static_cast<EIrTypeKind>(Entry.TypeIndex);
            VarEntry.bIsParameter = (Entry.bIsParameter != 0);

            /* 从字符串表获取变量名 */
            if (Entry.NameStringRef >= 0 && Entry.NameStringRef < StringTable.Num())
            {
                VarEntry.VarName = StringTable[Entry.NameStringRef];
            }
            else
            {
                VarEntry.VarName = FString::Printf(TEXT("var%d"), Entry.RegIndex);
            }

            OutTable.Add(VarEntry);
        }
    }
}
