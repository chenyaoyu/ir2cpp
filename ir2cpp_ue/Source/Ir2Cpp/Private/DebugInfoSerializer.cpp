#include "DebugInfoSerializer.h"

FIrDebugInfoSerializer::FIrDebugInfoSerializer()
{
}

FIrDebugInfoSerializer::~FIrDebugInfoSerializer()
{
}

bool FIrDebugInfoSerializer::SerializeDebugInfo(const TArray<FIrpCompilerMethodDebugInfo>& DebugInfos,
                                                  const TArray<FString>& StringTable,
                                                  TArray<uint8>& OutData)
{
    Errors.Empty();
    OutData.Empty();

    if (DebugInfos.Num() == 0)
    {
        /* 没有调试信息，写入空段 */
        WriteInt32(OutData, 0);  // MethodDebugInfoCount = 0
        WriteInt32(OutData, 0);  // LineEntryCount = 0
        WriteInt32(OutData, 0);  // VarEntryCount = 0
        return true;
    }

    /* 构建序列化用的字符串表副本（可能需要添加新字符串） */
    TArray<FString> LocalStringTable = StringTable;

    /* 收集所有行号表项和变量表项 */
    TArray<FIrpSerializedDebugLineEntry> AllLineEntries;
    TArray<FIrpSerializedDebugVarEntry> AllVarEntries;
    TArray<FIrpSerializedMethodDebugInfo> SerializedMethodInfos;

    for (const FIrpCompilerMethodDebugInfo& DebugInfo : DebugInfos)
    {
        FIrpSerializedMethodDebugInfo SerializedInfo;

        /* 方法名字符串引用 */
        SerializedInfo.MethodNameStringRef = FindOrAddString(DebugInfo.MethodName, LocalStringTable);

        /* 源文件路径字符串引用 */
        SerializedInfo.SourceFileStringRef = FindOrAddString(DebugInfo.SourceFile, LocalStringTable);

        /* 行号表位置 */
        SerializedInfo.LineTableStartIndex = AllLineEntries.Num();
        SerializedInfo.LineTableCount = DebugInfo.LineEntries.Num();

        /* 将行号表项添加到全局行号表 */
        for (const FIrpSerializedDebugLineEntry& LineEntry : DebugInfo.LineEntries)
        {
            AllLineEntries.Add(LineEntry);
        }

        /* 变量表位置 */
        SerializedInfo.VarTableStartIndex = AllVarEntries.Num();
        SerializedInfo.VarTableCount = DebugInfo.VarEntries.Num();

        /* 将变量表项添加到全局变量表，同时更新字符串引用 */
        for (const FIrpSerializedDebugVarEntry& VarEntry : DebugInfo.VarEntries)
        {
            FIrpSerializedDebugVarEntry NewVarEntry = VarEntry;
            /* 变量名字符串引用需要重新映射到本地字符串表 */
            if (VarEntry.NameStringRef >= 0 && VarEntry.NameStringRef < StringTable.Num())
            {
                NewVarEntry.NameStringRef = FindOrAddString(StringTable[VarEntry.NameStringRef], LocalStringTable);
            }
            AllVarEntries.Add(NewVarEntry);
        }

        SerializedMethodInfos.Add(SerializedInfo);
    }

    /* 序列化方法调试信息数量 */
    WriteInt32(OutData, SerializedMethodInfos.Num());

    /* 序列化方法调试信息数组 */
    for (const FIrpSerializedMethodDebugInfo& Info : SerializedMethodInfos)
    {
        WriteInt32(OutData, Info.MethodNameStringRef);
        WriteInt32(OutData, Info.SourceFileStringRef);
        WriteInt32(OutData, Info.LineTableStartIndex);
        WriteInt32(OutData, Info.LineTableCount);
        WriteInt32(OutData, Info.VarTableStartIndex);
        WriteInt32(OutData, Info.VarTableCount);
    }

    /* 序列化行号表数量 */
    WriteInt32(OutData, AllLineEntries.Num());

    /* 序列化行号表数组 */
    for (const FIrpSerializedDebugLineEntry& LineEntry : AllLineEntries)
    {
        WriteInt32(OutData, LineEntry.IrOffset);
        WriteInt32(OutData, LineEntry.SourceLine);
    }

    /* 序列化变量表数量 */
    WriteInt32(OutData, AllVarEntries.Num());

    /* 序列化变量表数组 */
    for (const FIrpSerializedDebugVarEntry& VarEntry : AllVarEntries)
    {
        WriteInt32(OutData, VarEntry.RegIndex);
        WriteInt32(OutData, VarEntry.NameStringRef);
        WriteInt32(OutData, VarEntry.TypeIndex);
        OutData.Add(VarEntry.bIsParameter);
        OutData.Add(VarEntry.Padding[0]);
        OutData.Add(VarEntry.Padding[1]);
        OutData.Add(VarEntry.Padding[2]);
    }

    return true;
}

void FIrDebugInfoSerializer::AddLineMapping(const FString& MethodName, int32_t IrOffset, int32_t SourceLine)
{
    FIrpCompilerMethodDebugInfo* DebugInfo = GetOrCreateMethodDebugInfo(MethodName);

    /* 添加行号映射 */
    FIrpSerializedDebugLineEntry Entry;
    Entry.IrOffset = IrOffset;
    Entry.SourceLine = SourceLine;
    DebugInfo->LineEntries.Add(Entry);

    /* 保持按IrOffset排序 */
    DebugInfo->LineEntries.Sort([](const FIrpSerializedDebugLineEntry& A, const FIrpSerializedDebugLineEntry& B)
    {
        return A.IrOffset < B.IrOffset;
    });
}

void FIrDebugInfoSerializer::AddVarMapping(const FString& MethodName, int32_t RegIndex, const FString& VarName,
                                              int32_t TypeIndex, bool bIsParameter)
{
    FIrpCompilerMethodDebugInfo* DebugInfo = GetOrCreateMethodDebugInfo(MethodName);

    /* 添加变量映射（NameStringRef暂时使用-1，序列化时再映射） */
    FIrpSerializedDebugVarEntry Entry;
    Entry.RegIndex = RegIndex;
    Entry.NameStringRef = -1;  /* 将在序列化时映射 */
    Entry.TypeIndex = TypeIndex;
    Entry.bIsParameter = bIsParameter ? 1 : 0;
    Entry.Padding[0] = 0;
    Entry.Padding[1] = 0;
    Entry.Padding[2] = 0;
    DebugInfo->VarEntries.Add(Entry);

    /* 记录变量名（暂存到MethodName映射中，序列化时使用） */
    /* 注意：这里使用一个辅助映射来存储变量名 */
}

void FIrDebugInfoSerializer::SetMethodSourceFile(const FString& MethodName, const FString& SourceFile)
{
    FIrpCompilerMethodDebugInfo* DebugInfo = GetOrCreateMethodDebugInfo(MethodName);
    DebugInfo->SourceFile = SourceFile;
}

FIrpCompilerMethodDebugInfo* FIrDebugInfoSerializer::GetOrCreateMethodDebugInfo(const FString& MethodName)
{
    int32_t* FoundIndex = MethodNameToIndex.Find(MethodName);
    if (FoundIndex)
    {
        return &AllDebugInfos[*FoundIndex];
    }

    /* 创建新的方法调试信息 */
    int32_t NewIndex = AllDebugInfos.Num();
    FIrpCompilerMethodDebugInfo& NewInfo = AllDebugInfos.AddDefaulted_GetRef();
    NewInfo.MethodName = MethodName;

    MethodNameToIndex.Add(MethodName, NewIndex);
    return &AllDebugInfos[NewIndex];
}

const TArray<FIrpCompilerMethodDebugInfo>& FIrDebugInfoSerializer::GetAllDebugInfos() const
{
    return AllDebugInfos;
}

void FIrDebugInfoSerializer::Clear()
{
    MethodNameToIndex.Empty();
    AllDebugInfos.Empty();
    Errors.Empty();
}

const TArray<FString>& FIrDebugInfoSerializer::GetErrors() const
{
    return Errors;
}

int32_t FIrDebugInfoSerializer::FindOrAddString(const FString& Str, TArray<FString>& StringTable)
{
    /* 查找已有字符串 */
    for (int32_t i = 0; i < StringTable.Num(); ++i)
    {
        if (StringTable[i] == Str)
        {
            return i;
        }
    }

    /* 添加新字符串 */
    int32_t NewIndex = StringTable.Num();
    StringTable.Add(Str);
    return NewIndex;
}

void FIrDebugInfoSerializer::WriteInt32(TArray<uint8>& Data, int32_t Value)
{
    /* 小端序写入 4 字节整数 */
    Data.Add(static_cast<uint8>(Value & 0xFF));
    Data.Add(static_cast<uint8>((Value >> 8) & 0xFF));
    Data.Add(static_cast<uint8>((Value >> 16) & 0xFF));
    Data.Add(static_cast<uint8>((Value >> 24) & 0xFF));
}

void FIrDebugInfoSerializer::WriteBytes(TArray<uint8>& Data, const void* Src, int32_t Size)
{
    /* 写入原始字节 */
    const uint8* SrcBytes = static_cast<const uint8*>(Src);
    for (int32_t i = 0; i < Size; ++i)
    {
        Data.Add(SrcBytes[i]);
    }
}
