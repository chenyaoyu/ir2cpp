#pragma once

#include "CoreMinimal.h"
#include "Metadata/MetadataTypes.h"

class FIrMethodDef;

/**
 * 参数转换器 
 * IR 参数与 FProperty 格式的双向转换 
 */
class FIrParamConverter
{
public:
    /** 构造函数 */
    FIrParamConverter();
    /** 析构函数 */
    ~FIrParamConverter();

    /** 将 IR 值转换为 FProperty 格式（写入缓冲区） */
    bool ConvertIrToFProperty(EIrTypeKind IrType, const void* IrValue, FProperty* Property, void* Buffer);

    /** 将 FProperty 格式转换为 IR 值（从缓冲区读取） */
    bool ConvertFPropertyToIr(FProperty* Property, const void* Buffer, EIrTypeKind IrType, void* OutIrValue);

    /** 分配 IR 值内存 */
    void* AllocateIrValue(EIrTypeKind Type);

    /** 释放 IR 值内存 */
    void FreeIrValue(void* Value, EIrTypeKind Type);

    /** 获取 IR 类型的大小 */
    int32_t GetIrTypeSize(EIrTypeKind Type) const;

    /** 获取最后的错误信息 */
    FString GetLastError() const;

private:
    /** 最后的错误信息 */
    FString LastError;
};
