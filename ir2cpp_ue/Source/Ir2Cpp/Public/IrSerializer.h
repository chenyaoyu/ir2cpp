#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

class FIrpMethod;
class FIrpTypeDefinition;
class FIrpMethodDefinition;
class FIrpFieldDefinition;

/**
 * IR 序列化器 
 * 将寄存器 IR 序列化为二进制格式，用于 DLL 打包 
 */
class IR2CPP_API FIrSerializer
{
public:
    /** 构造函数 */
    FIrSerializer();
    /** 析构函数 */
    ~FIrSerializer();

    /** 序列化类型定义列表 */
    bool SerializeTypeDefs(const TArray<FIrpTypeDefinition>& TypeDefs, TArray<uint8>& OutData);

    /** 序列化方法定义列表 */
    bool SerializeMethodDefs(const TArray<FIrpMethodDefinition>& MethodDefs, TArray<uint8>& OutData);

    /** 序列化字段定义列表 */
    bool SerializeFieldDefs(const TArray<FIrpFieldDefinition>& FieldDefs, TArray<uint8>& OutData);

    /** 序列化异常处理表 */
    bool SerializeExHandlers(const TArray<FIrpExHandler>& ExHandlers, TArray<uint8>& OutData);

    /** 序列化 IR 方法体（将 FIrpMethod 的指令序列化为字节码） */
    bool SerializeIrMethod(const FIrpMethod& Method, TArray<uint8>& OutData);

    /** 序列化字符串表 */
    bool SerializeStringTable(const TArray<FString>& Strings, TArray<uint8>& OutData);

    /** 获取序列化错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 写入 int32（小端序） */
    void WriteInt32(TArray<uint8>& Data, int32_t Value);
    /** 写入 uint32（小端序） */
    void WriteUInt32(TArray<uint8>& Data, uint32_t Value);
    /** 写入 int16（小端序） */
    void WriteInt16(TArray<uint8>& Data, int16_t Value);
    /** 写入 uint16（小端序） */
    void WriteUInt16(TArray<uint8>& Data, uint16_t Value);
    /** 写入 int64（小端序） */
    void WriteInt64(TArray<uint8>& Data, int64_t Value);
    /** 写入 uint64（小端序） */
    void WriteUInt64(TArray<uint8>& Data, uint64_t Value);
    /** 写入 float（小端序） */
    void WriteFloat(TArray<uint8>& Data, float Value);
    /** 写入 double（小端序） */
    void WriteDouble(TArray<uint8>& Data, double Value);
    /** 写入 UTF-8 字符串（null 终止） */
    void WriteString(TArray<uint8>& Data, const FString& Value);

    /** 错误信息列表 */
    TArray<FString> Errors;
};
