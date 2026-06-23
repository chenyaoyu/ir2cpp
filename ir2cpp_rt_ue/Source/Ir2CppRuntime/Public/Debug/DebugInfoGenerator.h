#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"
#include "Metadata/MetadataTypes.h"

/**
 * 调试行号映射项，IR指令偏移到源码行号的映射
 */
struct FIrDebugLineEntry
{
    int32_t IrOffset;               // IR指令偏移（字节）
    int32_t SourceLine;             // 源码行号

    /** 默认构造 */
    FIrDebugLineEntry()
        : IrOffset(0)
        , SourceLine(0)
    {}

    /** 带参构造 */
    FIrDebugLineEntry(int32_t InIrOffset, int32_t InSourceLine)
        : IrOffset(InIrOffset)
        , SourceLine(InSourceLine)
    {}
};

/**
 * 调试变量映射项，寄存器索引到变量名和类型的映射
 */
struct FIrDebugVarEntry
{
    int32_t RegIndex;               // 寄存器索引
    FString VarName;                // 变量名
    EIrTypeKind VarType;            // 变量类型
    bool bIsParameter;              // 是否为参数

    /** 默认构造 */
    FIrDebugVarEntry()
        : RegIndex(-1)
        , VarType(EIrTypeKind::Void)
        , bIsParameter(false)
    {}

    /** 带参构造 */
    FIrDebugVarEntry(int32_t InRegIndex, const FString& InVarName, EIrTypeKind InVarType, bool bInIsParameter)
        : RegIndex(InRegIndex)
        , VarName(InVarName)
        , VarType(InVarType)
        , bIsParameter(bInIsParameter)
    {}
};

/**
 * 方法调试信息，包含一个方法的完整调试信息
 * 包括源文件路径、行号映射表和变量映射表
 */
struct FIrMethodDebugInfo
{
    FString MethodName;             // 方法名
    FString SourceFile;             // 源文件路径
    /** IR偏移→源码行号映射表（按IrOffset排序，支持二分查找） */
    TArray<FIrDebugLineEntry> LineNumberTable;
    /** 寄存器索引→变量名+类型映射表 */
    TArray<FIrDebugVarEntry> LocalVariableTable;
    /** 参数索引→参数名+类型映射表 */
    TArray<FIrDebugVarEntry> ParameterTable;

    /** 默认构造 */
    FIrMethodDebugInfo() {}

    /**
     * 根据IR偏移查找源码行号（二分查找）
     * @param IrOffset IR指令偏移
     * @return 源码行号（0表示未找到）
     */
    int32_t FindSourceLine(int32_t IrOffset) const
    {
        /* 行号表按IrOffset排序，使用二分查找 */
        int32_t Lo = 0;
        int32_t Hi = LineNumberTable.Num() - 1;
        int32_t BestLine = 0;

        while (Lo <= Hi)
        {
            int32_t Mid = (Lo + Hi) / 2;
            if (LineNumberTable[Mid].IrOffset <= IrOffset)
            {
                BestLine = LineNumberTable[Mid].SourceLine;
                Lo = Mid + 1;
            }
            else
            {
                Hi = Mid - 1;
            }
        }

        return BestLine;
    }

    /**
     * 根据寄存器索引查找局部变量信息
     * @param RegIndex 寄存器索引
     * @return 变量信息指针（nullptr表示未找到）
     */
    const FIrDebugVarEntry* FindLocalVar(int32_t RegIndex) const
    {
        for (const FIrDebugVarEntry& Entry : LocalVariableTable)
        {
            if (Entry.RegIndex == RegIndex)
            {
                return &Entry;
            }
        }
        return nullptr;
    }

    /**
     * 根据寄存器索引查找参数信息
     * @param RegIndex 寄存器索引
     * @return 参数信息指针（nullptr表示未找到）
     */
    const FIrDebugVarEntry* FindParameter(int32_t RegIndex) const
    {
        for (const FIrDebugVarEntry& Entry : ParameterTable)
        {
            if (Entry.RegIndex == RegIndex)
            {
                return &Entry;
            }
        }
        return nullptr;
    }
};

/**
 * 调试信息生成器，负责为方法和类型生成调试信息
 * 从 DLL 的调试段中加载序列化的调试信息并构建运行时查询结构
 * 支持IR指令偏移到源码行号的映射、变量名到寄存器索引的映射
 */
class FIrDebugInfoGenerator
{
public:
    /** 构造调试信息生成器 */
    FIrDebugInfoGenerator();
    /** 析构调试信息生成器 */
    ~FIrDebugInfoGenerator();

    /**
     * 为方法生成调试信息
     * @param Method 方法定义指针
     * @return 生成的调试信息指针（调用方不拥有，由生成器管理生命周期）
     */
    FIrMethodDebugInfo* GenerateMethodDebugInfo(FIrMethodDef* Method);

    /**
     * 为类型生成调试信息（为类型的所有方法生成调试信息）
     * @param Type 类型定义指针
     */
    void GenerateTypeDebugInfo(FIrTypeDef* Type);

    /**
     * 从序列化的调试数据加载调试信息
     * @param DebugData 调试段数据指针
     * @param DebugDataSize 调试段数据大小
     * @param StringTable 字符串表指针
     * @param StringTableSize 字符串表大小
     * @return 加载成功返回true
     */
    bool LoadFromSerializedData(const uint8* DebugData, int32_t DebugDataSize,
                                 const TArray<FString>& StringTable);

    /**
     * 根据方法和IR偏移查找源码行号
     * @param Method 方法定义指针
     * @param IrOffset IR指令偏移
     * @return 源码行号（0表示未找到）
     */
    int32_t FindSourceLine(FIrMethodDef* Method, int32_t IrOffset) const;

    /**
     * 根据方法查找源文件路径
     * @param Method 方法定义指针
     * @return 源文件路径
     */
    FString FindSourceFile(FIrMethodDef* Method) const;

    /**
     * 根据方法名查找方法调试信息
     * @param MethodName 方法名
     * @return 方法调试信息指针（nullptr表示未找到）
     */
    FIrMethodDebugInfo* FindMethodDebugInfo(const FString& MethodName) const;

    /**
     * 清除所有已生成的调试信息
     */
    void Clear();

private:
    /**
     * 从序列化行号表项构建运行时行号映射
     * @param LineEntries 序列化行号表项数组
     * @param StartIndex 起始索引
     * @param Count 条目数量
     * @param OutTable 输出行号映射表
     */
    void BuildLineTable(const TArray<FIrpSerializedDebugLineEntry>& LineEntries,
                         int32_t StartIndex, int32_t Count,
                         TArray<FIrDebugLineEntry>& OutTable);

    /**
     * 从序列化变量表项构建运行时变量映射
     * @param VarEntries 序列化变量表项数组
     * @param StartIndex 起始索引
     * @param Count 条目数量
     * @param StringTable 字符串表
     * @param bIsParameter 是否为参数
     * @param OutTable 输出变量映射表
     */
    void BuildVarTable(const TArray<FIrpSerializedDebugVarEntry>& VarEntries,
                        int32_t StartIndex, int32_t Count,
                        const TArray<FString>& StringTable,
                        bool bIsParameter,
                        TArray<FIrDebugVarEntry>& OutTable);

    /** 方法名→方法调试信息映射 */
    TMap<FString, FIrMethodDebugInfo*> MethodDebugInfoMap;
    /** 所有已分配的方法调试信息（用于统一释放） */
    TArray<FIrMethodDebugInfo*> AllMethodDebugInfos;
    /** 调试信息锁 */
    mutable FCriticalSection GeneratorLock;
};
