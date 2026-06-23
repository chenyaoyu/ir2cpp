#pragma once

#include "IrPlatform.h"
#include "IrMetadata.h"
#include "DllFormat.h"
#include "IrSerializer.h"

namespace ir2cpp
{

    /**
     * DLL打包器，将编译后的数据打包为.ir.dll文件 
     * 负责将IR代码段、元数据段、字符串表段组装成最终的DLL文件 
     * 打包顺序：IR代码段优先（计算方法偏移），然后元数据段，最后字符串表段 
     */
    class FDllPackager
    {
    public:
        /**
         * 将所有编译数据打包为.ir.dll文件 
         * 流程：序列化IR代码→序列化元数据→序列化字符串表→组装文件头→写入文件 
         * @param Context 编译上下文 
         * @param OutputPath 输出文件路径 
         * @return true 表示打包成功 
         */
        static bool Package(const FIrpCompileContext& Context, const FString& OutputPath);

    private:
        /**
         * 写入DLL文件头 
         * 逐字段写入FIrpDllHeader，确保跨平台一致性 
         * @param File 输出文件流 
         * @param Header DLL文件头 
         * @return true 表示写入成功 
         */
        static bool WriteHeader(std::ofstream& File, const FIrpDllHeader& Header);

        /**
         * 写入元数据段 
         * 使用FIrSerializer::SerializeMetadata序列化后写入文件 
         * @param File 输出文件流 
         * @param Context 编译上下文 
         * @param Header DLL文件头 
         * @param MethodCodeInfoMap 方法代码信息映射 
         * @return true 表示写入成功 
         */
        static bool WriteMetadataSection(std::ofstream& File, const FIrpCompileContext& Context,
            const FIrpDllHeader& Header, const TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap);

        /**
         * 写入IR代码段 
         * 逐方法序列化IR代码，记录每个方法的偏移和大小到MethodCodeInfoMap 
         * 方法按MethodDefIndex排序，IrCodeOffset相对于IR代码段起始 
         * @param File 输出文件流 
         * @param Context 编译上下文 
         * @param Header DLL文件头（更新IrCodeSize） 
         * @param MethodCodeInfoMap 方法代码信息映射（输出） 
         * @return true 表示写入成功 
         */
        static bool WriteIrCodeSection(std::ofstream& File, const FIrpCompileContext& Context,
            FIrpDllHeader& Header, TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap);

        /**
         * 写入字符串表段 
         * 使用FIrSerializer::SerializeStringTable序列化后写入文件 
         * @param File 输出文件流 
         * @param Context 编译上下文 
         * @param Header DLL文件头 
         * @return true 表示写入成功 
         */
        static bool WriteStringTableSection(std::ofstream& File, const FIrpCompileContext& Context,
            const FIrpDllHeader& Header);

        /**
         * 构建DLL文件头 
         * 根据编译上下文和各段大小填充FIrpDllHeader 
         * @param Context 编译上下文 
         * @param IrCodeSize IR代码段大小 
         * @param MetadataSize 元数据段大小 
         * @param StringTableSize 字符串表段大小 
         * @return 填充好的DLL文件头 
         */
        static FIrpDllHeader BuildHeader(const FIrpCompileContext& Context,
            uint32_t IrCodeSize, uint32_t MetadataSize, uint32_t StringTableSize);

        /**
         * 统计异常表总数量 
         * 遍历所有MethodDef的ExHandlers，计算全局异常表的总条目数 
         * @param Context 编译上下文 
         * @return 异常表总条目数 
         */
        static uint32_t CountExHandlers(const FIrpCompileContext& Context);

        /**
         * 统计泛型信息总数量 
         * 遍历所有TypeDef，统计有泛型参数的类型数量 
         * @param Context 编译上下文 
         * @return 泛型信息总数量 
         */
        static uint32_t CountGenericInfos(const FIrpCompileContext& Context);
    };

} // namespace ir2cpp
