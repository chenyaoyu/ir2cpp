#pragma once

#include "IrPlatform.h"
#include "IlOpcodes.h"
#include "IrMetadata.h"

namespace ir2cpp
{

    /**
     * IL方法体解析器
     * 从C# DLL的MethodBody中解析IL字节码为结构化指令列表
     * 支持标准MethodBody格式（Tiny和Fat格式）
     */
    class FIlParser
    {
    public:
        /** 构造函数 */
        FIlParser();

        /** 析构函数 */
        ~FIlParser();

        /**
         * 解析方法体字节码
         * @param MethodBodyData 方法体字节数据
         * @param OutMethodBody 输出解析后的方法体结构
         * @return true 表示解析成功
         */
        bool ParseMethodBody(const TArray<uint8_t>& MethodBodyData, FIlMethodBody& OutMethodBody);

        /**
         * 解析异常处理子句
         * @param Data 异常处理数据
         * @param Offset 数据偏移
         * @param IsFat 是否Fat格式
         * @param OutHandlers 输出异常处理子句列表
         * @return 解析后偏移位置
         */
        int32_t ParseExceptionHandlers(const TArray<uint8_t>& Data, int32_t Offset,
            bool IsFat, TArray<FIlExceptionHandler>& OutHandlers);

    private:
        /**
         * 解码单条IL指令
         * @param Data 字节码数据
         * @param Offset 当前偏移
         * @param OutInstruction 输出指令结构
         * @return 消耗的字节数
         */
        int32_t DecodeInstruction(const TArray<uint8_t>& Data, int32_t Offset,
            FIlInstruction& OutInstruction);

        /**
         * 读取操作数（根据指令类型读取不同大小的操作数）
         * @param Data 字节码数据
         * @param Offset 当前偏移
         * @param Opcode IL操作码
         * @param OutInstruction 输出指令（写入操作数）
         * @return 消耗的字节数
         */
        int32_t ReadOperand(const TArray<uint8_t>& Data, int32_t Offset,
            EIlOpcode Opcode, FIlInstruction& OutInstruction);

        /**
         * 解析分支目标偏移
         * @param Data 字节码数据
         * @param Offset 当前偏移
         * @param IsShort 是否短格式（int8 vs int32）
         * @param InstructionOffset 当前指令偏移
         * @return 分支目标绝对偏移
         */
        int32_t ParseBranchTarget(const TArray<uint8_t>& Data, int32_t Offset,
            bool IsShort, int32_t InstructionOffset);
    };

} // namespace ir2cpp
