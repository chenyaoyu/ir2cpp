#pragma once

#include "IrPlatform.h"
#include "IrMethod.h"
#include "IrMetadata.h"
#include "DllFormat.h"

namespace ir2cpp
{

    /**
     * 方法代码信息，记录序列化后的IR代码偏移和大小 
     * 用于在元数据段中填写MethodDef的IrCodeOffset和IrCodeSize 
     */
    struct FMethodCodeInfo
    {
        int32_t IrCodeOffset;   // IR代码在IR代码段内的偏移 
        int32_t IrCodeSize;     // IR代码大小 
    };

    /**
     * IR序列化器，将IR方法和元数据序列化为二进制格式 
     * 负责将内存中的IR结构转换为紧凑的二进制表示， 
     * 包括指令索引到字节偏移的转换、异常处理器偏移转换等 
     */
    class FIrSerializer
    {
    public:
        /**
         * 序列化单个IR方法体到二进制缓冲区 
         * 将方法内所有指令序列化为紧凑二进制格式， 
         * 跳转目标从指令索引转换为字节偏移 
         * @param Method IR方法体 
         * @param OutBuffer 输出二进制缓冲区 
         * @return true 表示序列化成功 
         */
        static bool SerializeIrMethod(const FIrpMethod& Method, TArray<uint8_t>& OutBuffer);

        /**
         * 序列化类型/方法/字段定义到二进制缓冲区 
         * 包含类型定义、方法定义、字段定义、异常表、泛型信息、AOT方法引用， 
         * 以及变长索引池（字段索引池、方法索引池、接口索引池、泛型参数池、参数类型池） 
         * @param Context 编译上下文 
         * @param OutBuffer 输出二进制缓冲区 
         * @param MethodCodeInfoMap 方法代码信息映射（方法索引→代码偏移和大小） 
         * @return true 表示序列化成功 
         */
        static bool SerializeMetadata(const FIrpCompileContext& Context,
            TArray<uint8_t>& OutBuffer,
            const TMap<int32_t, FMethodCodeInfo>& MethodCodeInfoMap);

        /**
         * 序列化字符串表到二进制缓冲区 
         * 格式：字符串数量(uint32_t) + 偏移数组(uint32_t[]) + 字符串数据(带\0终止) 
         * @param Context 编译上下文 
         * @param OutBuffer 输出二进制缓冲区 
         * @return true 表示序列化成功 
         */
        static bool SerializeStringTable(const FIrpCompileContext& Context,
            TArray<uint8_t>& OutBuffer);

        /**
         * 计算单条IR指令的字节大小 
         * 基础大小 = Opcode(2) + ResultType(1) + OperandCount(1) + Operands(4*N) 
         * 额外数据：LdcI4(+4), LdcI8(+8), LdcR4(+4), LdcR8(+8) 
         * @param Instr IR指令 
         * @return 指令的字节大小 
         */
        static int32_t CalculateInstrByteSize(const FIrpInstruction& Instr);

        /**
         * 构建方法内所有指令的字节偏移表
         * 偏移表索引为指令索引，值为该指令在方法体内的字节偏移
         * @param Method IR方法体
         * @param OutOffsetTable 输出偏移表（指令索引→字节偏移）
         * @param StartOffset 起始偏移量（方法体头部大小，默认0）
         * @return true 表示构建成功
         */
        static bool BuildInstrByteOffsetTable(const FIrpMethod& Method,
            TArray<int32_t>& OutOffsetTable, int32_t StartOffset = 0);

    private:
        /**
         * 序列化单条IR指令到缓冲区 
         * 处理跳转目标的指令索引→字节偏移转换 
         * @param Instr IR指令 
         * @param ByteOffsetTable 字节偏移表（用于跳转目标转换） 
         * @param OutBuffer 输出缓冲区 
         */
        static void SerializeInstruction(const FIrpInstruction& Instr,
            const TArray<int32_t>& ByteOffsetTable, TArray<uint8_t>& OutBuffer);

        /** 写入uint8_t到缓冲区 */
        static void WriteUint8(uint8_t Value, TArray<uint8_t>& OutBuffer);

        /** 写入uint16_t到缓冲区（小端序） */
        static void WriteUint16(uint16_t Value, TArray<uint8_t>& OutBuffer);

        /** 写入int32_t到缓冲区（小端序） */
        static void WriteInt32(int32_t Value, TArray<uint8_t>& OutBuffer);

        /** 写入uint32_t到缓冲区（小端序） */
        static void WriteUint32(uint32_t Value, TArray<uint8_t>& OutBuffer);

        /** 写入int64_t到缓冲区（小端序） */
        static void WriteInt64(int64_t Value, TArray<uint8_t>& OutBuffer);

        /** 写入float到缓冲区（小端序） */
        static void WriteFloat(float Value, TArray<uint8_t>& OutBuffer);

        /** 写入double到缓冲区（小端序） */
        static void WriteDouble(double Value, TArray<uint8_t>& OutBuffer);

        /** 写入原始字节到缓冲区 */
        static void WriteBytes(const void* Data, size_t Size, TArray<uint8_t>& OutBuffer);

        /**
         * 将FIrpTypeDefinition的标志位打包为uint8_t
         * 位布局：bIsValueType(0) | bIsAbstract(1) | bIsInterface(2) |
         *         bIsSealed(3) | bIsEnum(4) | bIsDelegate(5) | bIsDheHotUpdate(6) | bIsHfa(7)
         * @param bIsValueType 是否值类型
         * @param bIsAbstract 是否抽象类
         * @param bIsInterface 是否接口
         * @param bIsSealed 是否密封类
         * @param bIsEnum 是否枚举
         * @param bIsDelegate 是否委托
         * @param bIsDheHotUpdate 是否DHE热更新类型
         * @param bIsHfa 是否 HFA（版本 3 新增）
         * @return 打包后的标志字节
         */
        static uint8_t PackTypeDefFlags(bool bIsValueType, bool bIsAbstract,
            bool bIsInterface, bool bIsSealed, bool bIsEnum,
            bool bIsDelegate, bool bIsDheHotUpdate, bool bIsHfa);

        /**
         * 将 HFA 详细信息和 LayoutKind 打包为 uint8_t（版本 4 更新）
         * 位布局：HfaElementType(0-1) | HfaElementCount(2-4) | LayoutKind(5-7)
         * @param HfaElementType HFA 元素类型（0=None,1=Float,2=Double）
         * @param HfaElementCount HFA 元素数量（1-4，0 表示无 HFA）
         * @param LayoutKind 布局种类（0=Sequential,1=Explicit,2=Auto）
         * @return 打包后的信息字节
         */
        static uint8_t PackTypeDefHfaAndLayoutInfo(uint8_t HfaElementType, uint8_t HfaElementCount, uint8_t LayoutKind);

        /**
         * 将方法DHE标志位打包为uint8_t
         * 位布局：bIsDheReplaced(0) | bIsDheAdded(1) | bIsVarArg(2) | Padding(3-7)
         * @param bIsDheReplaced 是否DHE替换方法
         * @param bIsDheAdded 是否DHE新增方法
         * @param bIsVarArg 是否变参方法（版本 3 新增）
         * @return 打包后的标志字节
         */
        static uint8_t PackMethodDefDheFlags(bool bIsDheReplaced, bool bIsDheAdded, bool bIsVarArg);

        /**
         * 序列化FIrpSerializedTypeDef到缓冲区（逐字段写入） 
         * @param TypeDef 序列化类型定义 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedTypeDef(const FIrpSerializedTypeDef& TypeDef,
            TArray<uint8_t>& OutBuffer);

        /**
         * 序列化FIrpSerializedMethodDef到缓冲区（逐字段写入） 
         * @param MethodDef 序列化方法定义 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedMethodDef(const FIrpSerializedMethodDef& MethodDef,
            TArray<uint8_t>& OutBuffer);

        /**
         * 序列化FIrpSerializedFieldDef到缓冲区（逐字段写入） 
         * @param FieldDef 序列化字段定义 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedFieldDef(const FIrpSerializedFieldDef& FieldDef,
            TArray<uint8_t>& OutBuffer);

        /**
         * 序列化FIrpSerializedExHandler到缓冲区（逐字段写入） 
         * @param ExHandler 序列化异常处理器 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedExHandler(const FIrpSerializedExHandler& ExHandler,
            TArray<uint8_t>& OutBuffer);

        /**
         * 序列化FIrpSerializedGenericInfo到缓冲区（逐字段写入） 
         * @param GenericInfo 序列化泛型信息 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedGenericInfo(const FIrpSerializedGenericInfo& GenericInfo,
            TArray<uint8_t>& OutBuffer);

        /**
         * 序列化FIrpSerializedAotMethodRef到缓冲区（逐字段写入） 
         * @param AotMethodRef 序列化AOT方法引用 
         * @param OutBuffer 输出缓冲区 
         */
        static void WriteSerializedAotMethodRef(const FIrpSerializedAotMethodRef& AotMethodRef,
            TArray<uint8_t>& OutBuffer);
    };

} // namespace ir2cpp
