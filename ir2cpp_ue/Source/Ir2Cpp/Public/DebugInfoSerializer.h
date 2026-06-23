#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

class FIrpMethod;
class FIrpMethodDefinition;

/**
 * 编译器端方法调试信息，记录方法源码位置和变量映射
 * 在编译阶段从 C# 元数据中提取，序列化到 DLL 的调试段
 */
struct FIrpCompilerMethodDebugInfo
{
    FString MethodName;             // 方法名
    FString SourceFile;             // 源文件路径
    /** IR偏移→源码行号映射（按IrOffset排序） */
    TArray<FIrpSerializedDebugLineEntry> LineEntries;
    /** 寄存器索引→变量名+类型映射 */
    TArray<FIrpSerializedDebugVarEntry> VarEntries;

    /** 默认构造 */
    FIrpCompilerMethodDebugInfo() {}
};

/**
 * 调试信息序列化器（编译器端）
 * 将编译阶段生成的调试信息序列化为二进制格式，写入补丁 DLL 的调试段
 * 调试段格式：
 * [MethodDebugInfoCount:4]
 * [FIrpSerializedMethodDebugInfo * MethodDebugInfoCount]
 * [LineEntryCount:4]
 * [FIrpSerializedDebugLineEntry * LineEntryCount]
 * [VarEntryCount:4]
 * [FIrpSerializedDebugVarEntry * VarEntryCount]
 */
class IR2CPP_API FIrDebugInfoSerializer
{
public:
    /** 构造调试信息序列化器 */
    FIrDebugInfoSerializer();
    /** 析构调试信息序列化器 */
    ~FIrDebugInfoSerializer();

    /**
     * 序列化调试信息到二进制数据
     * @param DebugInfos 编译器端方法调试信息数组
     * @param StringTable 字符串表（用于将字符串引用写入序列化数据）
     * @param OutData 输出的二进制数据
     * @return 序列化成功返回true
     */
    bool SerializeDebugInfo(const TArray<FIrpCompilerMethodDebugInfo>& DebugInfos,
                             const TArray<FString>& StringTable,
                             TArray<uint8>& OutData);

    /**
     * 为方法添加IR指令到源码行号的映射
     * @param MethodName 方法名
     * @param IrOffset IR指令偏移
     * @param SourceLine 源码行号
     */
    void AddLineMapping(const FString& MethodName, int32_t IrOffset, int32_t SourceLine);

    /**
     * 为方法添加变量名到寄存器的映射
     * @param MethodName 方法名
     * @param RegIndex 寄存器索引
     * @param VarName 变量名
     * @param TypeIndex 类型索引
     * @param bIsParameter 是否为参数
     */
    void AddVarMapping(const FString& MethodName, int32_t RegIndex, const FString& VarName,
                        int32_t TypeIndex, bool bIsParameter);

    /**
     * 设置方法的源文件路径
     * @param MethodName 方法名
     * @param SourceFile 源文件路径
     */
    void SetMethodSourceFile(const FString& MethodName, const FString& SourceFile);

    /**
     * 获取或创建方法调试信息
     * @param MethodName 方法名
     * @return 方法调试信息指针
     */
    FIrpCompilerMethodDebugInfo* GetOrCreateMethodDebugInfo(const FString& MethodName);

    /**
     * 获取所有方法调试信息
     * @return 方法调试信息数组
     */
    const TArray<FIrpCompilerMethodDebugInfo>& GetAllDebugInfos() const;

    /**
     * 清除所有调试信息
     */
    void Clear();

    /**
     * 获取序列化错误信息
     */
    const TArray<FString>& GetErrors() const;

private:
    /**
     * 在字符串表中查找或添加字符串，返回索引
     * @param Str 要查找/添加的字符串
     * @param StringTable 字符串表
     * @return 字符串索引
     */
    int32_t FindOrAddString(const FString& Str, TArray<FString>& StringTable);

    /** 写入 int32（小端序） */
    void WriteInt32(TArray<uint8>& Data, int32_t Value);
    /** 写入原始字节 */
    void WriteBytes(TArray<uint8>& Data, const void* Src, int32_t Size);

    /** 方法名→方法调试信息映射 */
    TMap<FString, int32_t> MethodNameToIndex;
    /** 所有方法调试信息 */
    TArray<FIrpCompilerMethodDebugInfo> AllDebugInfos;
    /** 错误信息列表 */
    TArray<FString> Errors;
};
