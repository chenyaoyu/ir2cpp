#pragma once

#include "CoreMinimal.h"
#include "DllFormat.h"

class FIrpMethod;
class FIrpTypeDefinition;
class FIrpMethodDefinition;
class FIrpFieldDefinition;

/**
 * DLL 打包器 
 * 将元数据 + IR + 字符串表打包为热更新 DLL
 */
class IR2CPP_API FIrDllPackager
{
public:
    /** 构造函数 */
    FIrDllPackager();
    /** 析构函数 */
    ~FIrDllPackager();

    /** 打包热更新 DLL */
    bool Package(
        const TArray<FIrpTypeDefinition>& TypeDefs,
        const TArray<FIrpMethodDefinition>& MethodDefs,
        const TArray<FIrpFieldDefinition>& FieldDefs,
        const TArray<FIrpMethod>& IrMethods,
        const TArray<FString>& StringTable,
        uint64_t AotSignatureHash,
        const FString& OutputPath
    );

    /** 获取打包错误信息 */
    const TArray<FString>& GetErrors() const;

private:
    /** 构建文件头 */
    FIrpDllHeader BuildHeader(
        uint32_t MetadataSize, uint32_t IrCodeSize, uint32_t StringTableSize,
        uint32_t TypeDefCount, uint32_t MethodDefCount, uint32_t FieldDefCount,
        uint64_t AotSignatureHash
    ) const;

    /** 错误信息列表 */
    TArray<FString> Errors;
};
