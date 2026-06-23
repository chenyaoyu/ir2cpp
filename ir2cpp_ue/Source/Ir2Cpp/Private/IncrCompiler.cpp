#include "IncrCompiler.h"
#include "IrSerializer.h"
#include "DllPackager.h"
#include "VersionSigner.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "IrOpcodes.h"
#include "IrStackType.h"
#include "HAL/PlatformFileManager.h"

/**
 * 构造函数 
 */
FIrIncrCompiler::FIrIncrCompiler()
{
}

/**
 * 析构函数 
 */
FIrIncrCompiler::~FIrIncrCompiler()
{
}

/**
 * 设置基线 DLL 路径 
 * 设置后标记基线未加载，下次 DetectChanges 时重新加载 
 * @param DllPath 基线 DLL 文件路径 
 */
void FIrIncrCompiler::SetBaselineDll(const FString& DllPath)
{
    BaselineDllPath = DllPath;
    bBaselineLoaded = false;
    bBaselineTypeHashesLoaded = false;
    bBaselineFieldHashesLoaded = false;
    BaselineMethodHashes.Reset();
    BaselineTypeHashes.Reset();
    BaselineFieldHashes.Reset();
    BaselineAotSignatureHash = 0;
}

/**
 * 加载基线方法哈希表 
 * 从基线 DLL 文件中读取文件头和方法定义， 
 * 为每个方法计算签名哈希并存入 BaselineMethodHashes
 * @return true 表示加载成功 
 */
bool FIrIncrCompiler::LoadBaselineHashes()
{
    if (bBaselineLoaded)
    {
        return true;
    }

    if (BaselineDllPath.IsEmpty())
    {
        Errors.Add(TEXT("基线 DLL 路径未设置"));
        return false;
    }

    IFileManager& FileManager = IFileManager::Get();
    IFileHandle* FileHandle = FileManager.CreateFileReader(*BaselineDllPath);
    if (!FileHandle)
    {
        Errors.Add(FString::Printf(TEXT("无法打开基线 DLL 文件：%s"), *BaselineDllPath));
        return false;
    }

    /* 读取文件头 */
    FIrpDllHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));
    if (!FileHandle->Read(reinterpret_cast<uint8_t*>(&Header), sizeof(FIrpDllHeader)))
    {
        Errors.Add(TEXT("读取基线 DLL 文件头失败"));
        delete FileHandle;
        return false;
    }

    /* 校验魔数 */
    if (Header.Magic != IR2CPP_DLL_MAGIC)
    {
        Errors.Add(TEXT("基线 DLL 文件魔数不匹配"));
        delete FileHandle;
        return false;
    }

    /* 校验版本号 */
    if (Header.Version != IR2CPP_DLL_VERSION)
    {
        Errors.Add(FString::Printf(TEXT("基线 DLL 版本不匹配：期望 %u，实际 %u"),
            IR2CPP_DLL_VERSION, Header.Version));
        delete FileHandle;
        return false;
    }

    /* 保存基线 AOT 签名哈希 */
    BaselineAotSignatureHash = Header.AotSignatureHash;

    /* 读取元数据段 */
    if (Header.MetadataSize == 0 || Header.MethodDefCount == 0)
    {
        /* 基线无方法，直接标记为已加载 */
        bBaselineLoaded = true;
        delete FileHandle;
        return true;
    }

    TArray<uint8> MetadataBuffer;
    MetadataBuffer.SetNum(Header.MetadataSize);
    FileHandle->Seek(Header.MetadataOffset);
    if (!FileHandle->Read(MetadataBuffer.GetData(), Header.MetadataSize))
    {
        Errors.Add(TEXT("读取基线 DLL 元数据段失败"));
        delete FileHandle;
        return false;
    }

    delete FileHandle;

    /* 解析元数据段头 */
    FIrpMetadataSectionHeader MetaSectionHeader;
    FMemory::Memzero(&MetaSectionHeader, sizeof(MetaSectionHeader));
    if (MetadataBuffer.Num() >= static_cast<int32_t>(sizeof(FIrpMetadataSectionHeader)))
    {
        FMemory::Memcpy(&MetaSectionHeader, MetadataBuffer.GetData(), sizeof(FIrpMetadataSectionHeader));
    }

    /* 解析方法定义段，提取每个方法的签名哈希 */
    FIrVersionSigner Signer;
    int32_t MethodDefsOffset = MetaSectionHeader.MethodDefsOffset;

    if (MethodDefsOffset < 0 || MethodDefsOffset >= MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 方法定义偏移无效"));
        return false;
    }

    /* 读取方法定义数量 */
    int32_t MethodCount = 0;
    if (MethodDefsOffset + 4 > MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 元数据段不完整，无法读取方法数量"));
        return false;
    }
    FMemory::Memcpy(&MethodCount, MetadataBuffer.GetData() + MethodDefsOffset, 4);

    /* 逐个解析方法定义并计算哈希 */
    int32_t ReadOffset = MethodDefsOffset + 4;
    for (int32_t i = 0; i < MethodCount; ++i)
    {
        /* 读取方法定义关键字段用于签名计算 */
        FIrpMethodDefinition MethodDef;
        FMemory::Memzero(&MethodDef, sizeof(MethodDef));

        /* NameStringRef */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.NameStringRef, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* DeclaringTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.DeclaringTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* ReturnTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.ReturnTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* ParamTypeStartIndex (int32) */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t ParamTypeStartIndex = 0;
        FMemory::Memcpy(&ParamTypeStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* ParamCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.ParamCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* IrCodeOffset */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.IrCodeOffset, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* IrCodeSize */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.IrCodeSize, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* LocalCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.LocalCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* RegCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.RegCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* Slot (int16) */
        if (ReadOffset + 2 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.Slot, MetadataBuffer.GetData() + ReadOffset, 2);
        ReadOffset += 2;

        /* Flags (uint16) */
        if (ReadOffset + 2 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&MethodDef.Flags, MetadataBuffer.GetData() + ReadOffset, 2);
        ReadOffset += 2;

        /* ExHandlerStartIndex (int32) */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t ExHandlerStartIndex = 0;
        FMemory::Memcpy(&ExHandlerStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* ExHandlerCount (int32) */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t ExHandlerCount = 0;
        FMemory::Memcpy(&ExHandlerCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* 参数类型索引数组 */
        MethodDef.ParameterTypeIndices.SetNum(MethodDef.ParamCount);
        for (int32_t j = 0; j < MethodDef.ParamCount; ++j)
        {
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&MethodDef.ParameterTypeIndices[j], MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
        }

        /* 异常处理器数组 */
        MethodDef.ExHandlers.SetNum(ExHandlerCount);
        for (int32_t j = 0; j < ExHandlerCount; ++j)
        {
            FIrpExHandler& Ex = MethodDef.ExHandlers[j];
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.TryStart, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.TryEnd, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.HandlerStart, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.HandlerEnd, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.FilterStart, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.CatchTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
            if (ReadOffset + 1 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&Ex.HandlerKind, MetadataBuffer.GetData() + ReadOffset, 1);
            ReadOffset += 1;
        }

        /* 计算方法签名哈希并存入基线表 */
        MethodDef.MethodIndex = i;
        uint64_t MethodHash = Signer.GenerateMethodSignature(MethodDef);
        BaselineMethodHashes.Add(i, MethodHash);
    }

    bBaselineLoaded = true;
    return true;
}

/**
 * 计算方法变更列表 
 * 对比当前方法定义与基线方法的签名哈希，找出变更的方法索引 
 * @param CurrentMethods 当前方法定义数组 
 * @param OutChangedMethodIndices 输出变更方法索引列表 
 * @return true 表示检测成功 
 */
bool FIrIncrCompiler::DetectChanges(
    const TArray<FIrpMethodDefinition>& CurrentMethods,
    TArray<int32_t>& OutChangedMethodIndices)
{
    Errors.Reset();
    OutChangedMethodIndices.Reset();

    /* 加载基线哈希表 */
    if (!LoadBaselineHashes())
    {
        return false;
    }

    FIrVersionSigner Signer;

    for (int32_t i = 0; i < CurrentMethods.Num(); ++i)
    {
        uint64_t CurrentHash = Signer.GenerateMethodSignature(CurrentMethods[i]);

        /* 查找基线中是否有对应方法 */
        const uint64_t* BaselineHash = BaselineMethodHashes.Find(i);
        if (!BaselineHash)
        {
            /* 新增方法 */
            OutChangedMethodIndices.Add(i);
            continue;
        }

        /* 对比哈希 */
        if (!Signer.IsSignatureCompatible(*BaselineHash, CurrentHash))
        {
            /* 方法签名变更 */
            OutChangedMethodIndices.Add(i);
        }
    }

    /* 检查基线中是否有被删除的方法 */
    for (auto It = BaselineMethodHashes.CreateConstIterator(); It; ++It)
    {
        if (It.Key() >= CurrentMethods.Num())
        {
            /* 基线方法在新版本中被删除，标记为变更 */
            OutChangedMethodIndices.Add(It.Key());
        }
    }

    return true;
}

/**
 * 生成差异补丁 DLL
 * 仅包含变更方法的 IR 代码和元数据 
 * 补丁 DLL 使用与完整 DLL 相同的格式，但仅包含变更方法 
 * @param ChangedMethods 变更方法的 IR 方法体数组 
 * @param ChangedMethodDefs 变更方法的方法定义数组 
 * @param OutputPath 输出补丁 DLL 路径 
 * @return true 表示生成成功 
 */
bool FIrIncrCompiler::GeneratePatchDll(
    const TArray<FIrpMethod>& ChangedMethods,
    const TArray<FIrpMethodDefinition>& ChangedMethodDefs,
    const FString& OutputPath)
{
    Errors.Reset();

    if (ChangedMethods.Num() != ChangedMethodDefs.Num())
    {
        Errors.Add(TEXT("变更方法体与变更方法定义数量不匹配"));
        return false;
    }

    /* 补丁 DLL 使用空类型定义和字段定义，仅包含变更方法 */
    TArray<FIrpTypeDefinition> EmptyTypeDefs;
    TArray<FIrpFieldDefinition> EmptyFieldDefs;
    TArray<FString> EmptyStringTable;

    /* 收集变更方法中的字符串引用（此处使用空表，实际场景中需要收集） */
    FIrDllPackager Packager;

    /* 使用零 AOT 签名表示补丁 DLL */
    uint64_t PatchAotSignature = 0;

    if (!Packager.Package(
        EmptyTypeDefs,
        ChangedMethodDefs,
        EmptyFieldDefs,
        ChangedMethods,
        EmptyStringTable,
        PatchAotSignature,
        OutputPath))
    {
        Errors.Append(Packager.GetErrors());
        Errors.Add(TEXT("生成差异补丁 DLL 失败"));
        return false;
    }

    return true;
}

/**
 * 计算方法的签名哈希 
 * 将方法的所有指令序列化后计算 FNV-1a 哈希，用于变更检测 
 * @param Method IR 方法 
 * @return 方法哈希值 
 */
uint64_t FIrIncrCompiler::ComputeMethodHash(const FIrpMethod& Method) const
{
    /* 使用 FNV-1a 对方法体进行哈希 */
    uint64_t Hash = 0xcbf29ce484222325ULL;
    constexpr uint64_t FnvPrime = 0x00000100000001B3ULL;

    /* 哈希方法定义索引 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Method.MethodDefIndex);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希局部变量数、参数数、寄存器数 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Method.LocalCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Method.ParamCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&Method.RegCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希返回类型 */
    {
        uint8_t TypeVal = static_cast<uint8_t>(Method.ReturnType);
        Hash ^= static_cast<uint64_t>(TypeVal);
        Hash *= FnvPrime;
    }

    /* 哈希局部变量类型 */
    for (int32_t i = 0; i < Method.LocalTypes.Num(); ++i)
    {
        uint8_t TypeVal = static_cast<uint8_t>(Method.LocalTypes[i]);
        Hash ^= static_cast<uint64_t>(TypeVal);
        Hash *= FnvPrime;
    }

    /* 哈希参数类型 */
    for (int32_t i = 0; i < Method.ParamTypes.Num(); ++i)
    {
        uint8_t TypeVal = static_cast<uint8_t>(Method.ParamTypes[i]);
        Hash ^= static_cast<uint64_t>(TypeVal);
        Hash *= FnvPrime;
    }

    /* 哈希所有指令 */
    for (int32_t i = 0; i < Method.Instructions.Num(); ++i)
    {
        const FIrpInstruction& Instr = Method.Instructions[i];

        /* 操作码 */
        uint16_t OpCodeVal = static_cast<uint16_t>(Instr.Opcode);
        const uint8_t* OpBytes = reinterpret_cast<const uint8_t*>(&OpCodeVal);
        Hash ^= static_cast<uint64_t>(OpBytes[0]);
        Hash *= FnvPrime;
        Hash ^= static_cast<uint64_t>(OpBytes[1]);
        Hash *= FnvPrime;

        /* 结果类型 */
        Hash ^= static_cast<uint64_t>(Instr.ResultType);
        Hash *= FnvPrime;

        /* 操作数数量 */
        Hash ^= static_cast<uint64_t>(Instr.OperandCount);
        Hash *= FnvPrime;

        /* 操作数 */
        for (uint8_t j = 0; j < Instr.OperandCount && j < 4; ++j)
        {
            const uint8_t* OperandBytes = reinterpret_cast<const uint8_t*>(&Instr.Operands[j]);
            for (int32_t k = 0; k < 4; ++k)
            {
                Hash ^= static_cast<uint64_t>(OperandBytes[k]);
                Hash *= FnvPrime;
            }
        }

        /* 常量值 */
        const uint16_t OpCode = static_cast<uint16_t>(Instr.Opcode);
        if (OpCode == static_cast<uint16_t>(EIrpOpcode::IrpLdcI4))
        {
            int32_t Val = static_cast<int32_t>(Instr.IntConstant);
            const uint8_t* ValBytes = reinterpret_cast<const uint8_t*>(&Val);
            for (int32_t k = 0; k < 4; ++k)
            {
                Hash ^= static_cast<uint64_t>(ValBytes[k]);
                Hash *= FnvPrime;
            }
        }
        else if (OpCode == static_cast<uint16_t>(EIrpOpcode::IrpLdcI8))
        {
            const uint8_t* ValBytes = reinterpret_cast<const uint8_t*>(&Instr.IntConstant);
            for (int32_t k = 0; k < 8; ++k)
            {
                Hash ^= static_cast<uint64_t>(ValBytes[k]);
                Hash *= FnvPrime;
            }
        }
        else if (OpCode == static_cast<uint16_t>(EIrpOpcode::IrpLdcR4))
        {
            float Val = static_cast<float>(Instr.FloatConstant);
            const uint8_t* ValBytes = reinterpret_cast<const uint8_t*>(&Val);
            for (int32_t k = 0; k < 4; ++k)
            {
                Hash ^= static_cast<uint64_t>(ValBytes[k]);
                Hash *= FnvPrime;
            }
        }
        else if (OpCode == static_cast<uint16_t>(EIrpOpcode::IrpLdcR8))
        {
            const uint8_t* ValBytes = reinterpret_cast<const uint8_t*>(&Instr.FloatConstant);
            for (int32_t k = 0; k < 8; ++k)
            {
                Hash ^= static_cast<uint64_t>(ValBytes[k]);
                Hash *= FnvPrime;
            }
        }
    }

    /* 哈希异常处理器 */
    for (int32_t i = 0; i < Method.ExHandlers.Num(); ++i)
    {
        const FIrpExHandler& Ex = Method.ExHandlers[i];
        const uint8_t* ExBytes = reinterpret_cast<const uint8_t*>(&Ex);
        for (int32_t k = 0; k < static_cast<int32_t>(sizeof(FIrpExHandler)); ++k)
        {
            Hash ^= static_cast<uint64_t>(ExBytes[k]);
            Hash *= FnvPrime;
        }
    }

    return Hash;
}

/**
 * 获取编译错误信息
 * @return 错误信息列表
 */
const TArray<FString>& FIrIncrCompiler::GetErrors() const
{
    return Errors;
}

/**
 * 加载基线类型哈希表
 * 从基线 DLL 文件中读取文件头和类型定义，
 * 为每个类型计算签名哈希并存入 BaselineTypeHashes
 * @return true 表示加载成功
 */
bool FIrIncrCompiler::LoadBaselineTypeHashes()
{
    if (bBaselineTypeHashesLoaded)
    {
        return true;
    }

    if (BaselineDllPath.IsEmpty())
    {
        Errors.Add(TEXT("基线 DLL 路径未设置"));
        return false;
    }

    IFileManager& FileManager = IFileManager::Get();
    IFileHandle* FileHandle = FileManager.CreateFileReader(*BaselineDllPath);
    if (!FileHandle)
    {
        Errors.Add(FString::Printf(TEXT("无法打开基线 DLL 文件：%s"), *BaselineDllPath));
        return false;
    }

    /* 读取文件头 */
    FIrpDllHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));
    if (!FileHandle->Read(reinterpret_cast<uint8_t*>(&Header), sizeof(FIrpDllHeader)))
    {
        Errors.Add(TEXT("读取基线 DLL 文件头失败"));
        delete FileHandle;
        return false;
    }

    /* 校验魔数 */
    if (Header.Magic != IR2CPP_DLL_MAGIC)
    {
        Errors.Add(TEXT("基线 DLL 文件魔数不匹配"));
        delete FileHandle;
        return false;
    }

    /* 保存基线 AOT 签名哈希 */
    BaselineAotSignatureHash = Header.AotSignatureHash;

    /* 读取元数据段 */
    if (Header.MetadataSize == 0 || Header.TypeDefCount == 0)
    {
        /* 基线无类型定义，直接标记为已加载 */
        bBaselineTypeHashesLoaded = true;
        delete FileHandle;
        return true;
    }

    TArray<uint8> MetadataBuffer;
    MetadataBuffer.SetNum(Header.MetadataSize);
    FileHandle->Seek(Header.MetadataOffset);
    if (!FileHandle->Read(MetadataBuffer.GetData(), Header.MetadataSize))
    {
        Errors.Add(TEXT("读取基线 DLL 元数据段失败"));
        delete FileHandle;
        return false;
    }

    delete FileHandle;

    /* 解析元数据段头 */
    FIrpMetadataSectionHeader MetaSectionHeader;
    FMemory::Memzero(&MetaSectionHeader, sizeof(MetaSectionHeader));
    if (MetadataBuffer.Num() >= static_cast<int32_t>(sizeof(FIrpMetadataSectionHeader)))
    {
        FMemory::Memcpy(&MetaSectionHeader, MetadataBuffer.GetData(), sizeof(FIrpMetadataSectionHeader));
    }

    /* 解析类型定义段，提取每个类型的签名哈希 */
    int32_t TypeDefsOffset = MetaSectionHeader.TypeDefsOffset;

    if (TypeDefsOffset < 0 || TypeDefsOffset >= MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 类型定义偏移无效"));
        return false;
    }

    /* 读取类型定义数量 */
    int32_t TypeCount = 0;
    if (TypeDefsOffset + 4 > MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 元数据段不完整，无法读取类型数量"));
        return false;
    }
    FMemory::Memcpy(&TypeCount, MetadataBuffer.GetData() + TypeDefsOffset, 4);

    /* 逐个解析类型定义并计算哈希 */
    int32_t ReadOffset = TypeDefsOffset + 4;
    for (int32_t i = 0; i < TypeCount; ++i)
    {
        /* 读取类型定义关键字段用于签名计算 */
        FIrpTypeDefinition TypeDef;
        FMemory::Memzero(&TypeDef, sizeof(TypeDef));

        /* NameStringRef */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.NameStringRef, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* NamespaceStringRef */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.NamespaceStringRef, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* ParentTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.ParentTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* OuterTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.OuterTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* FieldStartIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t FieldStartIndex = 0;
        FMemory::Memcpy(&FieldStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* FieldCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t FieldCount = 0;
        FMemory::Memcpy(&FieldCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* MethodStartIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t MethodStartIndex = 0;
        FMemory::Memcpy(&MethodStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* MethodCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t MethodCount = 0;
        FMemory::Memcpy(&MethodCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* InterfaceStartIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t InterfaceStartIndex = 0;
        FMemory::Memcpy(&InterfaceStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* InterfaceCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t InterfaceCount = 0;
        FMemory::Memcpy(&InterfaceCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* GenericArgStartIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t GenericArgStartIndex = 0;
        FMemory::Memcpy(&GenericArgStartIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* GenericArgCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        int32_t GenericArgCount = 0;
        FMemory::Memcpy(&GenericArgCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* InstanceSize */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.InstanceSize, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* Alignment */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.Alignment, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* Flags */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.Flags, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* VirtualMethodCount */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&TypeDef.VirtualMethodCount, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* 布尔标志字节 */
        if (ReadOffset + 1 > MetadataBuffer.Num()) break;
        uint8_t BoolFlags = 0;
        FMemory::Memcpy(&BoolFlags, MetadataBuffer.GetData() + ReadOffset, 1);
        ReadOffset += 1;
        TypeDef.bIsValueType = (BoolFlags & 0x01) != 0;
        TypeDef.bIsAbstract = (BoolFlags & 0x02) != 0;
        TypeDef.bIsInterface = (BoolFlags & 0x04) != 0;
        TypeDef.bIsSealed = (BoolFlags & 0x08) != 0;
        TypeDef.bIsEnum = (BoolFlags & 0x10) != 0;
        TypeDef.bIsDelegate = (BoolFlags & 0x20) != 0;

        /* 字段索引数组 */
        TypeDef.FieldIndices.SetNum(FieldCount);
        for (int32_t j = 0; j < FieldCount; ++j)
        {
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&TypeDef.FieldIndices[j], MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
        }

        /* 方法索引数组 */
        TypeDef.MethodIndices.SetNum(MethodCount);
        for (int32_t j = 0; j < MethodCount; ++j)
        {
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&TypeDef.MethodIndices[j], MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
        }

        /* 接口索引数组 */
        TypeDef.InterfaceIndices.SetNum(InterfaceCount);
        for (int32_t j = 0; j < InterfaceCount; ++j)
        {
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&TypeDef.InterfaceIndices[j], MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
        }

        /* 泛型参数索引数组 */
        TypeDef.GenericArgIndices.SetNum(GenericArgCount);
        for (int32_t j = 0; j < GenericArgCount; ++j)
        {
            if (ReadOffset + 4 > MetadataBuffer.Num()) break;
            FMemory::Memcpy(&TypeDef.GenericArgIndices[j], MetadataBuffer.GetData() + ReadOffset, 4);
            ReadOffset += 4;
        }

        /* 计算类型签名哈希并存入基线表 */
        TypeDef.TypeIndex = i;
        uint64_t TypeHash = ComputeTypeHash(TypeDef);
        BaselineTypeHashes.Add(i, TypeHash);
    }

    bBaselineTypeHashesLoaded = true;
    return true;
}

/**
 * 加载基线字段哈希表
 * 从基线 DLL 文件中读取文件头和字段定义，
 * 为每个字段计算签名哈希并存入 BaselineFieldHashes
 * @return true 表示加载成功
 */
bool FIrIncrCompiler::LoadBaselineFieldHashes()
{
    if (bBaselineFieldHashesLoaded)
    {
        return true;
    }

    if (BaselineDllPath.IsEmpty())
    {
        Errors.Add(TEXT("基线 DLL 路径未设置"));
        return false;
    }

    IFileManager& FileManager = IFileManager::Get();
    IFileHandle* FileHandle = FileManager.CreateFileReader(*BaselineDllPath);
    if (!FileHandle)
    {
        Errors.Add(FString::Printf(TEXT("无法打开基线 DLL 文件：%s"), *BaselineDllPath));
        return false;
    }

    /* 读取文件头 */
    FIrpDllHeader Header;
    FMemory::Memzero(&Header, sizeof(Header));
    if (!FileHandle->Read(reinterpret_cast<uint8_t*>(&Header), sizeof(FIrpDllHeader)))
    {
        Errors.Add(TEXT("读取基线 DLL 文件头失败"));
        delete FileHandle;
        return false;
    }

    /* 校验魔数 */
    if (Header.Magic != IR2CPP_DLL_MAGIC)
    {
        Errors.Add(TEXT("基线 DLL 文件魔数不匹配"));
        delete FileHandle;
        return false;
    }

    /* 保存基线 AOT 签名哈希 */
    BaselineAotSignatureHash = Header.AotSignatureHash;

    /* 读取元数据段 */
    if (Header.MetadataSize == 0 || Header.FieldDefCount == 0)
    {
        /* 基线无字段定义，直接标记为已加载 */
        bBaselineFieldHashesLoaded = true;
        delete FileHandle;
        return true;
    }

    TArray<uint8> MetadataBuffer;
    MetadataBuffer.SetNum(Header.MetadataSize);
    FileHandle->Seek(Header.MetadataOffset);
    if (!FileHandle->Read(MetadataBuffer.GetData(), Header.MetadataSize))
    {
        Errors.Add(TEXT("读取基线 DLL 元数据段失败"));
        delete FileHandle;
        return false;
    }

    delete FileHandle;

    /* 解析元数据段头 */
    FIrpMetadataSectionHeader MetaSectionHeader;
    FMemory::Memzero(&MetaSectionHeader, sizeof(MetaSectionHeader));
    if (MetadataBuffer.Num() >= static_cast<int32_t>(sizeof(FIrpMetadataSectionHeader)))
    {
        FMemory::Memcpy(&MetaSectionHeader, MetadataBuffer.GetData(), sizeof(FIrpMetadataSectionHeader));
    }

    /* 解析字段定义段，提取每个字段的签名哈希 */
    int32_t FieldDefsOffset = MetaSectionHeader.FieldDefsOffset;

    if (FieldDefsOffset < 0 || FieldDefsOffset >= MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 字段定义偏移无效"));
        return false;
    }

    /* 读取字段定义数量 */
    int32_t FieldCount = 0;
    if (FieldDefsOffset + 4 > MetadataBuffer.Num())
    {
        Errors.Add(TEXT("基线 DLL 元数据段不完整，无法读取字段数量"));
        return false;
    }
    FMemory::Memcpy(&FieldCount, MetadataBuffer.GetData() + FieldDefsOffset, 4);

    /* 逐个解析字段定义并计算哈希 */
    int32_t ReadOffset = FieldDefsOffset + 4;
    for (int32_t i = 0; i < FieldCount; ++i)
    {
        /* 读取字段定义关键字段用于签名计算 */
        FIrpFieldDefinition FieldDef;
        FMemory::Memzero(&FieldDef, sizeof(FieldDef));

        /* NameStringRef */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&FieldDef.NameStringRef, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* DeclaringTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&FieldDef.DeclaringTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* FieldTypeIndex */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&FieldDef.FieldTypeIndex, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* Offset */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&FieldDef.Offset, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* Flags */
        if (ReadOffset + 4 > MetadataBuffer.Num()) break;
        FMemory::Memcpy(&FieldDef.Flags, MetadataBuffer.GetData() + ReadOffset, 4);
        ReadOffset += 4;

        /* 计算字段签名哈希并存入基线表 */
        FieldDef.FieldIndex = i;
        uint64_t FieldHash = ComputeFieldHash(FieldDef);
        BaselineFieldHashes.Add(i, FieldHash);
    }

    bBaselineFieldHashesLoaded = true;
    return true;
}

/**
 * 检测类型定义的变更
 * 对比当前类型定义与基线类型的签名哈希，找出变更的类型
 * 包括字段增删改、接口变更等
 * @param CurrentTypes 当前类型定义数组
 * @param OutChangedTypes 输出变更类型列表
 * @return true 表示检测成功
 */
bool FIrIncrCompiler::DetectTypeChanges(
    const TArray<FIrpTypeDefinition>& CurrentTypes,
    TArray<FIrpTypeChangeEntry>& OutChangedTypes)
{
    Errors.Reset();
    OutChangedTypes.Reset();

    /* 加载基线类型哈希表 */
    if (!LoadBaselineTypeHashes())
    {
        return false;
    }

    for (int32_t i = 0; i < CurrentTypes.Num(); ++i)
    {
        uint64_t CurrentHash = ComputeTypeHash(CurrentTypes[i]);

        /* 查找基线中是否有对应类型 */
        const uint64_t* BaselineHash = BaselineTypeHashes.Find(i);
        if (!BaselineHash)
        {
            /* 新增类型 */
            FIrpTypeChangeEntry Entry;
            Entry.TypeIndex = i;
            Entry.ChangeType = EIrTypeChangeType::Added;
            OutChangedTypes.Add(Entry);
            continue;
        }

        /* 对比哈希 */
        if (*BaselineHash != CurrentHash)
        {
            /* 类型定义变更 */
            FIrpTypeChangeEntry Entry;
            Entry.TypeIndex = i;
            Entry.ChangeType = EIrTypeChangeType::Modified;
            OutChangedTypes.Add(Entry);
        }
    }

    /* 检查基线中是否有被删除的类型 */
    for (auto It = BaselineTypeHashes.CreateConstIterator(); It; ++It)
    {
        if (It.Key() >= CurrentTypes.Num())
        {
            /* 基线类型在新版本中被删除 */
            FIrpTypeChangeEntry Entry;
            Entry.TypeIndex = It.Key();
            Entry.ChangeType = EIrTypeChangeType::Deleted;
            OutChangedTypes.Add(Entry);
        }
    }

    return true;
}

/**
 * 检测字段定义的变更
 * 对比当前字段定义与基线字段的签名哈希，找出变更的字段
 * @param CurrentFields 当前字段定义数组
 * @param OutChangedFields 输出变更字段列表
 * @return true 表示检测成功
 */
bool FIrIncrCompiler::DetectFieldChanges(
    const TArray<FIrpFieldDefinition>& CurrentFields,
    TArray<FIrpFieldChangeEntry>& OutChangedFields)
{
    Errors.Reset();
    OutChangedFields.Reset();

    /* 加载基线字段哈希表 */
    if (!LoadBaselineFieldHashes())
    {
        return false;
    }

    for (int32_t i = 0; i < CurrentFields.Num(); ++i)
    {
        uint64_t CurrentHash = ComputeFieldHash(CurrentFields[i]);

        /* 查找基线中是否有对应字段 */
        const uint64_t* BaselineHash = BaselineFieldHashes.Find(i);
        if (!BaselineHash)
        {
            /* 新增字段 */
            FIrpFieldChangeEntry Entry;
            Entry.FieldIndex = i;
            Entry.ChangeType = EIrFieldChangeType::Added;
            OutChangedFields.Add(Entry);
            continue;
        }

        /* 对比哈希 */
        if (*BaselineHash != CurrentHash)
        {
            /* 字段定义变更 */
            FIrpFieldChangeEntry Entry;
            Entry.FieldIndex = i;
            Entry.ChangeType = EIrFieldChangeType::Modified;
            OutChangedFields.Add(Entry);
        }
    }

    /* 检查基线中是否有被删除的字段 */
    for (auto It = BaselineFieldHashes.CreateConstIterator(); It; ++It)
    {
        if (It.Key() >= CurrentFields.Num())
        {
            /* 基线字段在新版本中被删除 */
            FIrpFieldChangeEntry Entry;
            Entry.FieldIndex = It.Key();
            Entry.ChangeType = EIrFieldChangeType::Deleted;
            OutChangedFields.Add(Entry);
        }
    }

    return true;
}

/**
 * 生成包含类型/方法/字段完整变更信息的差分补丁 DLL
 * 补丁 DLL 包含变更的类型定义、方法定义、字段定义及其 IR 代码，
 * 同时包含变更记录和基线版本信息
 * @param CurrentTypes 当前所有类型定义
 * @param CurrentMethodDefs 当前所有方法定义
 * @param CurrentFieldDefs 当前所有字段定义
 * @param CurrentMethods 当前所有 IR 方法
 * @param ChangedTypes 变更类型列表
 * @param ChangedMethodIndices 变更方法索引列表
 * @param ChangedFields 变更字段列表
 * @param OutputPath 输出补丁 DLL 路径
 * @return true 表示生成成功
 */
bool FIrIncrCompiler::GenerateFullPatchDll(
    const TArray<FIrpTypeDefinition>& CurrentTypes,
    const TArray<FIrpMethodDefinition>& CurrentMethodDefs,
    const TArray<FIrpFieldDefinition>& CurrentFieldDefs,
    const TArray<FIrpMethod>& CurrentMethods,
    const TArray<FIrpTypeChangeEntry>& ChangedTypes,
    const TArray<int32_t>& ChangedMethodIndices,
    const TArray<FIrpFieldChangeEntry>& ChangedFields,
    const FString& OutputPath)
{
    Errors.Reset();

    /* 收集变更的类型定义 */
    TArray<FIrpTypeDefinition> PatchTypeDefs;
    TSet<int32_t> ChangedTypeIndexSet;
    for (int32_t i = 0; i < ChangedTypes.Num(); ++i)
    {
        ChangedTypeIndexSet.Add(ChangedTypes[i].TypeIndex);
        if (ChangedTypes[i].ChangeType == EIrTypeChangeType::Added
            || ChangedTypes[i].ChangeType == EIrTypeChangeType::Modified)
        {
            if (ChangedTypes[i].TypeIndex >= 0 && ChangedTypes[i].TypeIndex < CurrentTypes.Num())
            {
                PatchTypeDefs.Add(CurrentTypes[ChangedTypes[i].TypeIndex]);
            }
        }
    }

    /* 收集变更的方法定义和 IR 方法体 */
    TArray<FIrpMethodDefinition> PatchMethodDefs;
    TArray<FIrpMethod> PatchMethods;
    TSet<int32_t> ChangedMethodIndexSet;
    for (int32_t i = 0; i < ChangedMethodIndices.Num(); ++i)
    {
        int32_t MethodIdx = ChangedMethodIndices[i];
        ChangedMethodIndexSet.Add(MethodIdx);
        if (MethodIdx >= 0 && MethodIdx < CurrentMethodDefs.Num())
        {
            PatchMethodDefs.Add(CurrentMethodDefs[MethodIdx]);
            /* 查找对应的 IR 方法体 */
            if (MethodIdx < CurrentMethods.Num())
            {
                PatchMethods.Add(CurrentMethods[MethodIdx]);
            }
        }
    }

    /* 收集变更的字段定义 */
    TArray<FIrpFieldDefinition> PatchFieldDefs;
    TSet<int32_t> ChangedFieldIndexSet;
    for (int32_t i = 0; i < ChangedFields.Num(); ++i)
    {
        ChangedFieldIndexSet.Add(ChangedFields[i].FieldIndex);
        if (ChangedFields[i].ChangeType == EIrFieldChangeType::Added
            || ChangedFields[i].ChangeType == EIrFieldChangeType::Modified)
        {
            if (ChangedFields[i].FieldIndex >= 0 && ChangedFields[i].FieldIndex < CurrentFieldDefs.Num())
            {
                PatchFieldDefs.Add(CurrentFieldDefs[ChangedFields[i].FieldIndex]);
            }
        }
    }

    /* 收集字符串表 */
    TArray<FString> StringTable;
    TMap<int32_t, int32_t> StringRefMapping;
    CollectStringTable(PatchTypeDefs, PatchMethodDefs, PatchFieldDefs, PatchMethods, StringTable, StringRefMapping);

    /* 使用基线 AOT 签名哈希作为补丁 DLL 的基线版本标识 */
    FIrDllPackager Packager;

    if (!Packager.Package(
        PatchTypeDefs,
        PatchMethodDefs,
        PatchFieldDefs,
        PatchMethods,
        StringTable,
        BaselineAotSignatureHash,
        OutputPath))
    {
        Errors.Append(Packager.GetErrors());
        Errors.Add(TEXT("生成差分补丁 DLL 失败"));
        return false;
    }

    /* 回写补丁 DLL 文件头中的补丁类型和变更计数 */
    IFileManager& FileManager = IFileManager::Get();
    IFileHandle* FileHandle = FileManager.CreateFileReader(*OutputPath);
    if (!FileHandle)
    {
        Errors.Add(TEXT("无法读取已生成的补丁 DLL 文件"));
        return false;
    }

    FIrpDllHeader PatchHeader;
    FMemory::Memzero(&PatchHeader, sizeof(PatchHeader));
    if (!FileHandle->Read(reinterpret_cast<uint8_t*>(&PatchHeader), sizeof(FIrpDllHeader)))
    {
        Errors.Add(TEXT("读取补丁 DLL 文件头失败"));
        delete FileHandle;
        return false;
    }
    delete FileHandle;

    /* 设置补丁 DLL 特有字段 */
    PatchHeader.PatchType = EIrDllPatchType::PatchDll;
    PatchHeader.BaselineVersionHash = BaselineAotSignatureHash;
    PatchHeader.ChangedMethodCount = static_cast<uint32_t>(ChangedMethodIndices.Num());
    PatchHeader.ChangedTypeCount = static_cast<uint32_t>(ChangedTypes.Num());
    PatchHeader.ChangedFieldCount = static_cast<uint32_t>(ChangedFields.Num());

    /* 回写修改后的文件头 */
    IFileHandle* WriteHandle = FileManager.CreateFileWriter(*OutputPath);
    if (!WriteHandle)
    {
        Errors.Add(TEXT("无法写入补丁 DLL 文件头"));
        return false;
    }
    WriteHandle->Write(reinterpret_cast<const uint8_t*>(&PatchHeader), sizeof(FIrpDllHeader));
    delete WriteHandle;

    return true;
}

/**
 * 从变更的方法和类型中收集字符串引用，构建字符串表
 * 遍历类型定义、方法定义、字段定义中的字符串引用索引，
 * 将所有引用的字符串收集到字符串表中，并建立旧索引到新索引的映射
 * @param TypeDefs 类型定义数组
 * @param MethodDefs 方法定义数组
 * @param FieldDefs 字段定义数组
 * @param Methods IR 方法数组
 * @param OutStringTable 输出字符串表
 * @param OutStringRefMapping 输出字符串引用映射（旧索引→新索引）
 */
void FIrIncrCompiler::CollectStringTable(
    const TArray<FIrpTypeDefinition>& TypeDefs,
    const TArray<FIrpMethodDefinition>& MethodDefs,
    const TArray<FIrpFieldDefinition>& FieldDefs,
    const TArray<FIrpMethod>& Methods,
    TArray<FString>& OutStringTable,
    TMap<int32_t, int32_t>& OutStringRefMapping)
{
    OutStringTable.Reset();
    OutStringRefMapping.Reset();

    /* 收集所有字符串引用索引 */
    TSet<int32_t> ReferencedStringIndices;

    /* 从类型定义中收集字符串引用 */
    for (int32_t i = 0; i < TypeDefs.Num(); ++i)
    {
        const FIrpTypeDefinition& TypeDef = TypeDefs[i];
        if (TypeDef.NameStringRef >= 0)
        {
            ReferencedStringIndices.Add(TypeDef.NameStringRef);
        }
        if (TypeDef.NamespaceStringRef >= 0)
        {
            ReferencedStringIndices.Add(TypeDef.NamespaceStringRef);
        }
    }

    /* 从方法定义中收集字符串引用 */
    for (int32_t i = 0; i < MethodDefs.Num(); ++i)
    {
        const FIrpMethodDefinition& MethodDef = MethodDefs[i];
        if (MethodDef.NameStringRef >= 0)
        {
            ReferencedStringIndices.Add(MethodDef.NameStringRef);
        }
    }

    /* 从字段定义中收集字符串引用 */
    for (int32_t i = 0; i < FieldDefs.Num(); ++i)
    {
        const FIrpFieldDefinition& FieldDef = FieldDefs[i];
        if (FieldDef.NameStringRef >= 0)
        {
            ReferencedStringIndices.Add(FieldDef.NameStringRef);
        }
    }

    /* 从 IR 方法体中收集字符串引用（IrpLdStr 指令的操作数指向字符串表索引） */
    for (int32_t i = 0; i < Methods.Num(); ++i)
    {
        const FIrpMethod& Method = Methods[i];
        for (int32_t j = 0; j < Method.Instructions.Num(); ++j)
        {
            const FIrpInstruction& Instr = Method.Instructions[j];
            if (Instr.Opcode == EIrpOpcode::IrpLdStr && Instr.OperandCount > 0)
            {
                int32_t StrIdx = Instr.Operands[0];
                if (StrIdx >= 0)
                {
                    ReferencedStringIndices.Add(StrIdx);
                }
            }
        }
    }

    /* 按索引排序后构建字符串表和映射 */
    TArray<int32_t> SortedIndices = ReferencedStringIndices.Array();
    SortedIndices.Sort();

    for (int32_t i = 0; i < SortedIndices.Num(); ++i)
    {
        int32_t OldIndex = SortedIndices[i];
        int32_t NewIndex = OutStringTable.Num();

        /* 生成占位字符串（实际场景中应从原始字符串表查找） */
        FString Placeholder = FString::Printf(TEXT("str_%d"), OldIndex);
        OutStringTable.Add(Placeholder);
        OutStringRefMapping.Add(OldIndex, NewIndex);
    }
}

/**
 * 计算类型签名哈希
 * 将类型定义的关键字段序列化后计算 FNV-1a 哈希，用于变更检测
 * 包含：类型名、命名空间、父类型、标志位、字段/方法/接口数量和索引等
 * @param TypeDef 类型定义
 * @return 类型哈希值
 */
uint64_t FIrIncrCompiler::ComputeTypeHash(const FIrpTypeDefinition& TypeDef) const
{
    /* 使用 FNV-1a 对类型定义进行哈希 */
    uint64_t Hash = 0xcbf29ce484222325ULL;
    constexpr uint64_t FnvPrime = 0x00000100000001B3ULL;

    /* 哈希类型名和命名空间字符串引用 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.NameStringRef);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.NamespaceStringRef);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希父类型索引 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.ParentTypeIndex);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希外层类型索引 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.OuterTypeIndex);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希实例大小和对齐 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.InstanceSize);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.Alignment);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希类型标志 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.Flags);
        for (int32_t i = 0; i < sizeof(uint32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希虚方法数量 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&TypeDef.VirtualMethodCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希布尔标志 */
    {
        uint8_t BoolFlags = 0;
        BoolFlags |= (TypeDef.bIsValueType ? 0x01 : 0);
        BoolFlags |= (TypeDef.bIsAbstract ? 0x02 : 0);
        BoolFlags |= (TypeDef.bIsInterface ? 0x04 : 0);
        BoolFlags |= (TypeDef.bIsSealed ? 0x08 : 0);
        BoolFlags |= (TypeDef.bIsEnum ? 0x10 : 0);
        BoolFlags |= (TypeDef.bIsDelegate ? 0x20 : 0);
        Hash ^= static_cast<uint64_t>(BoolFlags);
        Hash *= FnvPrime;
    }

    /* 哈希字段索引列表 */
    {
        int32_t FieldCount = TypeDef.FieldIndices.Num();
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
        for (int32_t i = 0; i < TypeDef.FieldIndices.Num(); ++i)
        {
            const uint8_t* FBytes = reinterpret_cast<const uint8_t*>(&TypeDef.FieldIndices[i]);
            for (int32_t k = 0; k < sizeof(int32_t); ++k)
            {
                Hash ^= static_cast<uint64_t>(FBytes[k]);
                Hash *= FnvPrime;
            }
        }
    }

    /* 哈希方法索引列表 */
    {
        int32_t MethodCount = TypeDef.MethodIndices.Num();
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&MethodCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
        for (int32_t i = 0; i < TypeDef.MethodIndices.Num(); ++i)
        {
            const uint8_t* MBytes = reinterpret_cast<const uint8_t*>(&TypeDef.MethodIndices[i]);
            for (int32_t k = 0; k < sizeof(int32_t); ++k)
            {
                Hash ^= static_cast<uint64_t>(MBytes[k]);
                Hash *= FnvPrime;
            }
        }
    }

    /* 哈希接口索引列表 */
    {
        int32_t InterfaceCount = TypeDef.InterfaceIndices.Num();
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&InterfaceCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
        for (int32_t i = 0; i < TypeDef.InterfaceIndices.Num(); ++i)
        {
            const uint8_t* IBytes = reinterpret_cast<const uint8_t*>(&TypeDef.InterfaceIndices[i]);
            for (int32_t k = 0; k < sizeof(int32_t); ++k)
            {
                Hash ^= static_cast<uint64_t>(IBytes[k]);
                Hash *= FnvPrime;
            }
        }
    }

    /* 哈希泛型参数索引列表 */
    {
        int32_t GenericArgCount = TypeDef.GenericArgIndices.Num();
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&GenericArgCount);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
        for (int32_t i = 0; i < TypeDef.GenericArgIndices.Num(); ++i)
        {
            const uint8_t* GBytes = reinterpret_cast<const uint8_t*>(&TypeDef.GenericArgIndices[i]);
            for (int32_t k = 0; k < sizeof(int32_t); ++k)
            {
                Hash ^= static_cast<uint64_t>(GBytes[k]);
                Hash *= FnvPrime;
            }
        }
    }

    return Hash;
}

/**
 * 计算字段签名哈希
 * 将字段定义的关键字段序列化后计算 FNV-1a 哈希，用于变更检测
 * 包含：字段名、声明类型、字段类型、偏移、标志位等
 * @param FieldDef 字段定义
 * @return 字段哈希值
 */
uint64_t FIrIncrCompiler::ComputeFieldHash(const FIrpFieldDefinition& FieldDef) const
{
    /* 使用 FNV-1a 对字段定义进行哈希 */
    uint64_t Hash = 0xcbf29ce484222325ULL;
    constexpr uint64_t FnvPrime = 0x00000100000001B3ULL;

    /* 哈希字段名字符串引用 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldDef.NameStringRef);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希声明类型索引 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldDef.DeclaringTypeIndex);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希字段类型索引 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldDef.FieldTypeIndex);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希字段偏移 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldDef.Offset);
        for (int32_t i = 0; i < sizeof(int32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    /* 哈希字段标志 */
    {
        const uint8_t* Bytes = reinterpret_cast<const uint8_t*>(&FieldDef.Flags);
        for (int32_t i = 0; i < sizeof(uint32_t); ++i)
        {
            Hash ^= static_cast<uint64_t>(Bytes[i]);
            Hash *= FnvPrime;
        }
    }

    return Hash;
}
