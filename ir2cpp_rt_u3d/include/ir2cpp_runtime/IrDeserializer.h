#pragma once

#include "IrPlatform.h"
#include "DllFormat.h"

namespace ir2cpp_runtime
{

    /**
     * 反序列化后的DLL运行时数据结构
     * 持有所有从二进制DLL文件解析出的元数据和代码数据
     * 版本 3 新增：
     *   - TypeFieldTypeIndices 字段类型索引数组（用于 HFA 识别和 ABI 分类）
     *   - TypeFieldOffsets 字段偏移数组（用于 struct 参数提取）
     * 版本 4 新增：
     *   - TypeFieldSizes 字段大小数组（运行时可直接使用编译期精确布局）
     *   - TypeFieldAlignments 字段对齐数组（运行时可直接使用编译期精确布局）
     */
    struct FIrRuntimeDllData
    {
        TArray<FIrpDllHeader> Header;                    /**< DLL文件头 */
        TArray<FIrpSerializedTypeDef> TypeDefs;           /**< 类型定义数组 */
        TArray<FIrpSerializedMethodDef> MethodDefs;       /**< 方法定义数组 */
        TArray<FIrpSerializedFieldDef> FieldDefs;         /**< 字段定义数组 */
        TArray<FIrpSerializedExHandler> ExHandlers;       /**< 异常处理表数组 */
        TArray<FIrpSerializedGenericInfo> GenericInfos;   /**< 泛型信息数组 */
        TArray<FIrpSerializedAotMethodRef> AotMethodRefs; /**< AOT方法桥接信息数组 */
        TArray<FString> StringTable;                      /**< 字符串表 */
        TArray<uint8_t> IrCodeData;                       /**< IR代码原始字节数据 */

        /** 类型字段索引数组（变长记录，TypeDef通过FieldStartIndex/FieldCount引用） */
        TArray<int32_t> TypeFieldIndices;
        /** 类型方法索引数组（变长记录，TypeDef通过MethodStartIndex/MethodCount引用） */
        TArray<int32_t> TypeMethodIndices;
        /** 类型接口索引数组（变长记录，TypeDef通过InterfaceStartIndex/InterfaceCount引用） */
        TArray<int32_t> TypeInterfaceIndices;
        /** 类型泛型参数索引数组（变长记录，TypeDef通过GenericArgStartIndex/GenericArgCount引用） */
        TArray<int32_t> TypeGenericArgIndices;
        /** 方法参数类型索引数组（变长记录，MethodDef通过ParamTypeStartIndex/ParamCount引用） */
        TArray<int32_t> MethodParameterTypeIndices;
        /** 版本 3 新增：类型字段类型索引数组（变长记录，TypeDef通过FieldTypeStartIndex/FieldCount引用） */
        TArray<int32_t> TypeFieldTypeIndices;
        /** 版本 3 新增：类型字段偏移数组（变长记录，TypeDef通过FieldOffsetStartIndex/FieldCount引用） */
        TArray<int32_t> TypeFieldOffsets;
        /** 版本 4 新增：类型字段大小数组（变长记录，TypeDef通过FieldSizeStartIndex/FieldCount引用） */
        TArray<int32_t> TypeFieldSizes;
        /** 版本 4 新增：类型字段对齐数组（变长记录，TypeDef通过FieldAlignmentStartIndex/FieldCount引用） */
        TArray<int32_t> TypeFieldAlignments;
    };

    /**
     * DLL二进制数据反序列化器
     * 从.ir.dll文件的二进制数据中解析出结构化的元数据和IR代码
     * 采用顺序游标读取方式，支持变长记录格式
     */
    class FIrDeserializer
    {
    public:
        /**
         * 主入口：反序列化DLL二进制数据
         * @param DllData DLL文件的原始字节数据
         * @param OutData 输出的反序列化结果
         * @return true表示反序列化成功，false表示失败
         */
        static bool Deserialize(const TArray<uint8_t>& DllData, FIrRuntimeDllData& OutData);

    private:
        /**
         * 解析DLL文件头
         * @param Data 数据指针
         * @param DataSize 数据总大小
         * @param OutData 输出数据
         * @return true表示解析成功
         */
        static bool ParseHeader(const uint8_t* Data, size_t DataSize, FIrRuntimeDllData& OutData);

        /**
         * 解析元数据段（包含TypeDef、MethodDef、FieldDef等子段）
         * @param Data 数据指针
         * @param DataSize 数据总大小
         * @param Header DLL文件头（含各段偏移信息）
         * @param OutData 输出数据
         * @return true表示解析成功
         */
        static bool ParseMetadataSection(const uint8_t* Data, size_t DataSize,
            const FIrpDllHeader& Header, FIrRuntimeDllData& OutData);

        /**
         * 解析IR代码段
         * @param Data 数据指针
         * @param DataSize 数据总大小
         * @param Header DLL文件头（含各段偏移信息）
         * @param OutData 输出数据
         * @return true表示解析成功
         */
        static bool ParseIrCodeSection(const uint8_t* Data, size_t DataSize,
            const FIrpDllHeader& Header, FIrRuntimeDllData& OutData);

        /**
         * 解析字符串表段
         * @param Data 数据指针
         * @param DataSize 数据总大小
         * @param Header DLL文件头（含各段偏移信息）
         * @param OutData 输出数据
         * @return true表示解析成功
         */
        static bool ParseStringTableSection(const uint8_t* Data, size_t DataSize,
            const FIrpDllHeader& Header, FIrRuntimeDllData& OutData);
    };

} // namespace ir2cpp_runtime
