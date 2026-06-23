#include "ir2cpp/DllPackager.h"

namespace ir2cpp
{

    bool FDllPackager::Package(const FIrpCompileContext& Context, const FString& OutputPath)
    {
        // ===== 第一步：序列化IR代码段，记录方法代码信息 ===== 
        TArray<uint8_t> IrCodeBuffer;
        TMap<int32_t, FMethodCodeInfo> MethodCodeInfoMap;

        int32_t CurrentIrCodeOffset = 0;
        for (const auto& IrMethod : Context.IrMethods)
        {
            FMethodCodeInfo CodeInfo;
            CodeInfo.IrCodeOffset = CurrentIrCodeOffset;

            TArray<uint8_t> MethodBuffer;
            if (!FIrSerializer::SerializeIrMethod(IrMethod, MethodBuffer))
            {
                return false;
            }

            CodeInfo.IrCodeSize = static_cast<int32_t>(MethodBuffer.size());

            // 追加到IR代码缓冲区 
            IrCodeBuffer.insert(IrCodeBuffer.end(), MethodBuffer.begin(), MethodBuffer.end());

            // 记录方法代码信息 
            MethodCodeInfoMap[IrMethod.MethodDefIndex] = CodeInfo;

            CurrentIrCodeOffset += CodeInfo.IrCodeSize;
        }

        // ===== 第二步：序列化元数据段 ===== 
        TArray<uint8_t> MetadataBuffer;
        if (!FIrSerializer::SerializeMetadata(Context, MetadataBuffer, MethodCodeInfoMap))
        {
            return false;
        }

        // ===== 第三步：序列化字符串表段 ===== 
        TArray<uint8_t> StringTableBuffer;
        if (!FIrSerializer::SerializeStringTable(Context, StringTableBuffer))
        {
            return false;
        }

        // ===== 第四步：构建文件头 ===== 
        uint32_t IrCodeSize = static_cast<uint32_t>(IrCodeBuffer.size());
        uint32_t MetadataSize = static_cast<uint32_t>(MetadataBuffer.size());
        uint32_t StringTableSize = static_cast<uint32_t>(StringTableBuffer.size());

        FIrpDllHeader Header = BuildHeader(Context, IrCodeSize, MetadataSize, StringTableSize);

        // ===== 第五步：写入文件 ===== 
        std::ofstream File(OutputPath, std::ios::binary);
        if (!File.is_open())
        {
            return false;
        }

        // 写入文件头 
        if (!WriteHeader(File, Header))
        {
            return false;
        }

        // 写入IR代码段 
        if (!IrCodeBuffer.empty())
        {
            File.write(reinterpret_cast<const char*>(IrCodeBuffer.data()),
                IrCodeBuffer.size());
            if (!File.good())
            {
                return false;
            }
        }

        // 写入元数据段 
        if (!MetadataBuffer.empty())
        {
            File.write(reinterpret_cast<const char*>(MetadataBuffer.data()),
                MetadataBuffer.size());
            if (!File.good())
            {
                return false;
            }
        }

        // 写入字符串表段 
        if (!StringTableBuffer.empty())
        {
            File.write(reinterpret_cast<const char*>(StringTableBuffer.data()),
                StringTableBuffer.size());
            if (!File.good())
            {
                return false;
            }
        }

        File.close();
        return true;
    }

    bool FDllPackager::WriteHeader(std::ofstream& File, const FIrpDllHeader& Header)
    {
        // 逐字段写入以确保跨平台一致性（小端序） 
        auto WriteU32 = [&File](uint32_t Val) -> bool
        {
            uint8_t Buf[4];
            Buf[0] = static_cast<uint8_t>(Val & 0xFF);
            Buf[1] = static_cast<uint8_t>((Val >> 8) & 0xFF);
            Buf[2] = static_cast<uint8_t>((Val >> 16) & 0xFF);
            Buf[3] = static_cast<uint8_t>((Val >> 24) & 0xFF);
            File.write(reinterpret_cast<const char*>(Buf), 4);
            return File.good();
        };

        auto WriteU64 = [&File](uint64_t Val) -> bool
        {
            uint8_t Buf[8];
            for (int i = 0; i < 8; ++i)
            {
                Buf[i] = static_cast<uint8_t>((Val >> (i * 8)) & 0xFF);
            }
            File.write(reinterpret_cast<const char*>(Buf), 8);
            return File.good();
        };

        if (!WriteU32(Header.Magic)) return false;
        if (!WriteU32(Header.Version)) return false;
        if (!WriteU64(Header.AotSignatureHash)) return false;
        if (!WriteU32(Header.MetadataOffset)) return false;
        if (!WriteU32(Header.MetadataSize)) return false;
        if (!WriteU32(Header.IrCodeOffset)) return false;
        if (!WriteU32(Header.IrCodeSize)) return false;
        if (!WriteU32(Header.StringTableOffset)) return false;
        if (!WriteU32(Header.StringTableSize)) return false;
        if (!WriteU32(Header.TotalSize)) return false;
        if (!WriteU32(Header.TypeDefCount)) return false;
        if (!WriteU32(Header.MethodDefCount)) return false;
        if (!WriteU32(Header.FieldDefCount)) return false;
        if (!WriteU32(Header.ExTableCount)) return false;
        if (!WriteU32(Header.GenericInfoCount)) return false;
        if (!WriteU32(Header.AotMethodCount)) return false;
        if (!WriteU32(Header.DheFlag)) return false;

        return true;
    }

    bool FDllPackager::WriteMetadataSection(std::ofstream& File, const FIrpCompileContext& Context,
        const FIrpDllHeader& Header, const TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap)
    {
        TArray<uint8_t> MetadataBuffer;
        if (!FIrSerializer::SerializeMetadata(Context, MetadataBuffer, MethodCodeInfoMap))
        {
            return false;
        }

        if (!MetadataBuffer.empty())
        {
            File.write(reinterpret_cast<const char*>(MetadataBuffer.data()),
                MetadataBuffer.size());
            if (!File.good())
            {
                return false;
            }
        }

        return true;
    }

    bool FDllPackager::WriteIrCodeSection(std::ofstream& File, const FIrpCompileContext& Context,
        FIrpDllHeader& Header, TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap)
    {
        int32_t CurrentOffset = 0;
        for (const auto& IrMethod : Context.IrMethods)
        {
            FMethodCodeInfo CodeInfo;
            CodeInfo.IrCodeOffset = CurrentOffset;

            TArray<uint8_t> MethodBuffer;
            if (!FIrSerializer::SerializeIrMethod(IrMethod, MethodBuffer))
            {
                return false;
            }

            CodeInfo.IrCodeSize = static_cast<int32_t>(MethodBuffer.size());

            // 写入方法IR代码 
            if (!MethodBuffer.empty())
            {
                File.write(reinterpret_cast<const char*>(MethodBuffer.data()),
                    MethodBuffer.size());
                if (!File.good())
                {
                    return false;
                }
            }

            MethodCodeInfoMap[IrMethod.MethodDefIndex] = CodeInfo;
            CurrentOffset += CodeInfo.IrCodeSize;
        }

        Header.IrCodeSize = static_cast<uint32_t>(CurrentOffset);
        return true;
    }

    bool FDllPackager::WriteStringTableSection(std::ofstream& File, const FIrpCompileContext& Context,
        const FIrpDllHeader& Header)
    {
        TArray<uint8_t> StringTableBuffer;
        if (!FIrSerializer::SerializeStringTable(Context, StringTableBuffer))
        {
            return false;
        }

        if (!StringTableBuffer.empty())
        {
            File.write(reinterpret_cast<const char*>(StringTableBuffer.data()),
                StringTableBuffer.size());
            if (!File.good())
            {
                return false;
            }
        }

        return true;
    }

    FIrpDllHeader FDllPackager::BuildHeader(const FIrpCompileContext& Context,
        uint32_t IrCodeSize, uint32_t MetadataSize, uint32_t StringTableSize)
    {
        FIrpDllHeader Header;
        std::memset(&Header, 0, sizeof(Header));

        Header.Magic = IR2CPP_DLL_MAGIC;
        Header.Version = IR2CPP_DLL_VERSION;
        Header.AotSignatureHash = Context.AotSignatureHash;

        // 文件布局：文件头 → IR代码段 → 元数据段 → 字符串表段 
        uint32_t HeaderSize = static_cast<uint32_t>(
            // 逐字段写入的文件头大小： 
            // Magic(4)+Version(4)+AotSignatureHash(8)+MetadataOffset(4)+MetadataSize(4)+
            // IrCodeOffset(4)+IrCodeSize(4)+StringTableOffset(4)+StringTableSize(4)+
            // TotalSize(4)+TypeDefCount(4)+MethodDefCount(4)+FieldDefCount(4)+
            // ExTableCount(4)+GenericInfoCount(4)+AotMethodCount(4)+DheFlag(4)
            64);

        Header.IrCodeOffset = HeaderSize;
        Header.IrCodeSize = IrCodeSize;
        Header.MetadataOffset = HeaderSize + IrCodeSize;
        Header.MetadataSize = MetadataSize;
        Header.StringTableOffset = HeaderSize + IrCodeSize + MetadataSize;
        Header.StringTableSize = StringTableSize;
        Header.TotalSize = HeaderSize + IrCodeSize + MetadataSize + StringTableSize;

        Header.TypeDefCount = static_cast<uint32_t>(Context.TypeDefs.size());
        Header.MethodDefCount = static_cast<uint32_t>(Context.MethodDefs.size());
        Header.FieldDefCount = static_cast<uint32_t>(Context.FieldDefs.size());
        Header.ExTableCount = CountExHandlers(Context);
        Header.GenericInfoCount = CountGenericInfos(Context);
        Header.AotMethodCount = static_cast<uint32_t>(Context.AotMethodRefs.size());
        Header.DheFlag = Context.bDheMode ? 1 : 0;

        return Header;
    }

    uint32_t FDllPackager::CountExHandlers(const FIrpCompileContext& Context)
    {
        uint32_t Count = 0;
        for (const auto& MethodDef : Context.MethodDefs)
        {
            Count += static_cast<uint32_t>(MethodDef.ExHandlers.size());
        }
        return Count;
    }

    uint32_t FDllPackager::CountGenericInfos(const FIrpCompileContext& Context)
    {
        uint32_t Count = 0;
        for (const auto& TypeDef : Context.TypeDefs)
        {
            if (!TypeDef.GenericArgIndices.empty())
            {
                ++Count;
            }
        }
        return Count;
    }

} // namespace ir2cpp
