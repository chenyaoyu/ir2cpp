#include "ir2cpp/IlParser.h"

namespace ir2cpp
{

    /** 构造函数 */
    FIlParser::FIlParser()
    {
    }

    /** 析构函数 */
    FIlParser::~FIlParser()
    {
    }

    /**
     * 解析方法体字节码
     * 支持C# MethodBody的Tiny和Fat两种格式
     * Tiny格式：1字节头，代码大小<64，无局部变量，无异常处理
     * Fat格式：12字节头（3个DWORD），包含标志/头大小/最大栈深度/局部变量签名token
     */
    bool FIlParser::ParseMethodBody(const TArray<uint8_t>& MethodBodyData, FIlMethodBody& OutMethodBody)
    {
        /* 初始化输出结构 */
        OutMethodBody.Instructions.clear();
        OutMethodBody.ExHandlers.clear();
        OutMethodBody.MaxStack = 0;
        OutMethodBody.LocalVarSigToken = 0;
        OutMethodBody.LocalCount = 0;
        OutMethodBody.Flags = 0;

        if (MethodBodyData.empty())
        {
            return false;
        }

        int32_t CodeOffset = 0;   /* 代码起始偏移 */
        int32_t CodeSize = 0;     /* 代码大小 */
        uint8_t FirstByte = MethodBodyData[0];

        /* 判断是Tiny格式还是Fat格式 */
        if ((FirstByte & 0x03) == 0x02)
        {
            /* Tiny格式：低2位=10，高6位=代码大小 */
            CodeSize = (FirstByte >> 2) & 0x3F;
            CodeOffset = 1;
            OutMethodBody.MaxStack = 8;  /* Tiny格式默认最大栈深度为8 */
            OutMethodBody.Flags = 0;
        }
        else if ((FirstByte & 0x03) == 0x03)
        {
            /* Fat格式：低2位=11 */
            /* 前2字节 = (Flags << 12) | (Size/4)，Size为头大小（DWORD数，始终为3） */
            uint16_t HeaderWord = static_cast<uint16_t>(MethodBodyData[0])
                | (static_cast<uint16_t>(MethodBodyData[1]) << 8);
            uint16_t Flags = (HeaderWord >> 12) & 0x0FFF;
            uint16_t HeaderDwordCount = HeaderWord & 0x0FFF;

            /* 读取最大栈深度（偏移2，2字节） */
            OutMethodBody.MaxStack = static_cast<int32_t>(
                static_cast<uint16_t>(MethodBodyData[2])
                | (static_cast<uint16_t>(MethodBodyData[3]) << 8));

            /* 读取代码大小（偏移4，4字节） */
            CodeSize = static_cast<int32_t>(
                static_cast<uint32_t>(MethodBodyData[4])
                | (static_cast<uint32_t>(MethodBodyData[5]) << 8)
                | (static_cast<uint32_t>(MethodBodyData[6]) << 16)
                | (static_cast<uint32_t>(MethodBodyData[7]) << 24));

            /* 读取局部变量签名token（偏移8，4字节） */
            OutMethodBody.LocalVarSigToken = static_cast<int32_t>(
                static_cast<uint32_t>(MethodBodyData[8])
                | (static_cast<uint32_t>(MethodBodyData[9]) << 8)
                | (static_cast<uint32_t>(MethodBodyData[10]) << 16)
                | (static_cast<uint32_t>(MethodBodyData[11]) << 24));

            OutMethodBody.Flags = Flags;
            CodeOffset = HeaderDwordCount * 4;  /* 头大小 = DWORD数 * 4 */
        }
        else
        {
            /* 无效的方法体格式 */
            return false;
        }

        /* 解析IL指令 */
        int32_t DataEnd = CodeOffset + CodeSize;
        int32_t Offset = CodeOffset;

        while (Offset < DataEnd)
        {
            FIlInstruction Instr;
            /* 初始化指令字段 */
            Instr.Opcode = EIlOpcode::Nop;
            Instr.Offset = Offset - CodeOffset;  /* IL偏移相对于代码起始 */
            Instr.Size = 0;
            Instr.IntOperand = 0;
            Instr.LongOperand = 0;
            Instr.FloatOperand = 0.0f;
            Instr.DoubleOperand = 0.0;
            Instr.TokenOperand = 0;
            Instr.BranchTarget = -1;
            Instr.SwitchTargets.clear();

            int32_t Consumed = DecodeInstruction(MethodBodyData, Offset, Instr);
            if (Consumed <= 0)
            {
                return false;
            }

            OutMethodBody.Instructions.push_back(Instr);
            Offset += Consumed;
        }

        /* 解析异常处理子句（仅Fat格式且MoreSects标志置位时） */
        if ((OutMethodBody.Flags & 0x03) != 0 && DataEnd < static_cast<int32_t>(MethodBodyData.size()))
        {
            /* 异常处理数据紧跟在代码之后，需对齐到4字节边界 */
            int32_t EhOffset = DataEnd;
            /* 对齐到4字节 */
            while (EhOffset < static_cast<int32_t>(MethodBodyData.size())
                && (EhOffset & 0x03) != 0)
            {
                EhOffset++;
            }

            while (EhOffset < static_cast<int32_t>(MethodBodyData.size()))
            {
                uint8_t SectionKind = MethodBodyData[EhOffset];
                bool bIsFat = (SectionKind & 0x40) != 0;  /* 0x41=Fat, 0x01=Small */

                EhOffset = ParseExceptionHandlers(MethodBodyData, EhOffset,
                    bIsFat, OutMethodBody.ExHandlers);

                /* 如果还有更多section，继续解析 */
                if ((SectionKind & 0x80) != 0)
                {
                    /* MoreSects标志置位，继续解析下一个section */
                    continue;
                }
                break;
            }
        }

        return true;
    }

    /**
     * 解析异常处理子句
     * Small格式：1字节kind|0x01, 1字节数据大小, 然后是12字节的子句
     * Fat格式：1字节kind|0x41, 3字节数据大小, 然后是24字节的子句
     */
    int32_t FIlParser::ParseExceptionHandlers(const TArray<uint8_t>& Data, int32_t Offset,
        bool IsFat, TArray<FIlExceptionHandler>& OutHandlers)
    {
        if (Offset >= static_cast<int32_t>(Data.size()))
        {
            return Offset;
        }

        uint8_t KindByte = Data[Offset];
        int32_t DataSize = 0;

        if (!IsFat)
        {
            /* Small格式：1字节kind, 1字节数据大小 */
            DataSize = Data[Offset + 1];
            int32_t ClauseCount = (DataSize - 4) / 12;  /* 减去4字节头（kind+size+padding），每子句12字节 */
            int32_t ClauseOffset = Offset + 4;  /* Small头占4字节 */

            for (int32_t i = 0; i < ClauseCount; ++i)
            {
                FIlExceptionHandler Handler;
                /* 读取子句字段（Small格式各字段为2字节） */
                Handler.HandlerKind = Data[ClauseOffset];            /* Flags: 2字节 */
                int32_t Pos = ClauseOffset + 2;
                Handler.TryOffset = static_cast<int16_t>(Data[Pos] | (Data[Pos + 1] << 8));
                Pos += 2;
                Handler.TryLength = Data[Pos];                       /* TryLength: 1字节 */
                Pos += 1;
                Handler.HandlerOffset = static_cast<int16_t>(Data[Pos] | (Data[Pos + 1] << 8));
                Pos += 2;
                Handler.HandlerLength = Data[Pos];                   /* HandlerLength: 1字节 */
                Pos += 1;
                Handler.CatchTypeToken = static_cast<uint32_t>(
                    Data[Pos] | (Data[Pos + 1] << 8)
                    | (Data[Pos + 2] << 16) | (Data[Pos + 3] << 24));
                Pos += 4;

                /* 根据HandlerKind设置FilterOffset */
                if (Handler.HandlerKind == 1)  /* Filter */
                {
                    Handler.FilterOffset = static_cast<int32_t>(Handler.CatchTypeToken);
                    Handler.CatchTypeToken = 0;
                }
                else
                {
                    Handler.FilterOffset = -1;
                }

                OutHandlers.push_back(Handler);
                ClauseOffset += 12;
            }

            return Offset + 2 + DataSize;  /* kind(1) + size(1) + DataSize */
        }
        else
        {
            /* Fat格式：1字节kind, 3字节数据大小 */
            DataSize = static_cast<int32_t>(Data[Offset + 1])
                | (static_cast<int32_t>(Data[Offset + 2]) << 8)
                | (static_cast<int32_t>(Data[Offset + 3]) << 16);
            int32_t ClauseCount = (DataSize - 4) / 24;  /* 减去4字节头，每子句24字节 */
            int32_t ClauseOffset = Offset + 4;

            for (int32_t i = 0; i < ClauseCount; ++i)
            {
                FIlExceptionHandler Handler;
                /* 读取子句字段（Fat格式各字段为4字节） */
                int32_t Pos = ClauseOffset;
                Handler.HandlerKind = static_cast<uint8_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;
                Handler.TryOffset = static_cast<int32_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;
                Handler.TryLength = static_cast<int32_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;
                Handler.HandlerOffset = static_cast<int32_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;
                Handler.HandlerLength = static_cast<int32_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;

                /* 最后一组4字节：对Catch是ClassToken，对Filter是FilterOffset */
                uint32_t ClassTokenOrFilter = static_cast<uint32_t>(
                    static_cast<uint32_t>(Data[Pos])
                    | (static_cast<uint32_t>(Data[Pos + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Pos + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Pos + 3]) << 24));
                Pos += 4;

                if (Handler.HandlerKind == 1)  /* Filter */
                {
                    Handler.FilterOffset = static_cast<int32_t>(ClassTokenOrFilter);
                    Handler.CatchTypeToken = 0;
                }
                else
                {
                    Handler.CatchTypeToken = ClassTokenOrFilter;
                    Handler.FilterOffset = -1;
                }

                OutHandlers.push_back(Handler);
                ClauseOffset += 24;
            }

            return Offset + 4 + DataSize;  /* kind(1) + size(3) + DataSize */
        }
    }

    /**
     * 解码单条IL指令
     * 读取操作码字节，判断是否双字节指令（0xFE前缀），然后读取操作数
     */
    int32_t FIlParser::DecodeInstruction(const TArray<uint8_t>& Data, int32_t Offset,
        FIlInstruction& OutInstruction)
    {
        int32_t StartOffset = Offset;
        uint8_t FirstByte = Data[Offset];
        Offset += 1;

        /* 判断是否双字节指令（0xFE前缀） */
        if (IsTwoByteIlOpcode(FirstByte))
        {
            uint8_t SecondByte = Data[Offset];
            Offset += 1;
            OutInstruction.Opcode = static_cast<EIlOpcode>(0xFE00 | SecondByte);
        }
        else
        {
            OutInstruction.Opcode = static_cast<EIlOpcode>(FirstByte);
        }

        /* 读取操作数 */
        int32_t OperandSize = ReadOperand(Data, Offset, OutInstruction.Opcode, OutInstruction);
        Offset += OperandSize;

        /* 计算指令总大小 */
        OutInstruction.Size = Offset - StartOffset;

        return OutInstruction.Size;
    }

    /**
     * 读取操作数，根据IL操作码类型读取不同大小和格式的操作数
     * 返回操作数占用的字节数
     */
    int32_t FIlParser::ReadOperand(const TArray<uint8_t>& Data, int32_t Offset,
        EIlOpcode Opcode, FIlInstruction& OutInstruction)
    {
        /* 辅助lambda：读取指定字节数的整数 */
        auto ReadUInt8 = [&]() -> uint8_t {
            return Data[Offset];
        };
        auto ReadInt8 = [&]() -> int8_t {
            return static_cast<int8_t>(Data[Offset]);
        };
        auto ReadUInt16 = [&]() -> uint16_t {
            return static_cast<uint16_t>(Data[Offset])
                | (static_cast<uint16_t>(Data[Offset + 1]) << 8);
        };
        auto ReadInt32 = [&]() -> int32_t {
            return static_cast<int32_t>(
                static_cast<uint32_t>(Data[Offset])
                | (static_cast<uint32_t>(Data[Offset + 1]) << 8)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 3]) << 24));
        };
        auto ReadUInt32 = [&]() -> uint32_t {
            return static_cast<uint32_t>(Data[Offset])
                | (static_cast<uint32_t>(Data[Offset + 1]) << 8)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 3]) << 24);
        };
        auto ReadInt64 = [&]() -> int64_t {
            int64_t Val = 0;
            for (int i = 0; i < 8; ++i)
            {
                Val |= static_cast<int64_t>(Data[Offset + i]) << (i * 8);
            }
            return Val;
        };
        auto ReadFloat = [&]() -> float {
            float Val;
            memcpy(&Val, &Data[Offset], sizeof(float));
            return Val;
        };
        auto ReadDouble = [&]() -> double {
            double Val;
            memcpy(&Val, &Data[Offset], sizeof(double));
            return Val;
        };

        uint16_t OpVal = static_cast<uint16_t>(Opcode);

        /* ===== InlineNone：无操作数 ===== */
        switch (Opcode)
        {
        case EIlOpcode::Nop:
        case EIlOpcode::Break:
        case EIlOpcode::LdArg_0: case EIlOpcode::LdArg_1:
        case EIlOpcode::LdArg_2: case EIlOpcode::LdArg_3:
        case EIlOpcode::LdLoc_0: case EIlOpcode::LdLoc_1:
        case EIlOpcode::LdLoc_2: case EIlOpcode::LdLoc_3:
        case EIlOpcode::StLoc_0: case EIlOpcode::StLoc_1:
        case EIlOpcode::StLoc_2: case EIlOpcode::StLoc_3:
        case EIlOpcode::LdNull:
        case EIlOpcode::Ldc_I4_M1: case EIlOpcode::Ldc_I4_0:
        case EIlOpcode::Ldc_I4_1: case EIlOpcode::Ldc_I4_2:
        case EIlOpcode::Ldc_I4_3: case EIlOpcode::Ldc_I4_4:
        case EIlOpcode::Ldc_I4_5: case EIlOpcode::Ldc_I4_6:
        case EIlOpcode::Ldc_I4_7: case EIlOpcode::Ldc_I4_8:
        case EIlOpcode::Dup:
        case EIlOpcode::Pop:
        case EIlOpcode::Ret:
        case EIlOpcode::Add: case EIlOpcode::Sub:
        case EIlOpcode::Mul: case EIlOpcode::Div:
        case EIlOpcode::Div_Un: case EIlOpcode::Rem:
        case EIlOpcode::Rem_Un:
        case EIlOpcode::And: case EIlOpcode::Or:
        case EIlOpcode::Xor: case EIlOpcode::Shl:
        case EIlOpcode::Shr: case EIlOpcode::Shr_Un:
        case EIlOpcode::Neg: case EIlOpcode::Not:
        case EIlOpcode::Conv_I1: case EIlOpcode::Conv_I2:
        case EIlOpcode::Conv_I4: case EIlOpcode::Conv_I8:
        case EIlOpcode::Conv_R4: case EIlOpcode::Conv_R8:
        case EIlOpcode::Conv_U4: case EIlOpcode::Conv_U8:
        case EIlOpcode::Conv_I:  case EIlOpcode::Conv_U:
        case EIlOpcode::Conv_Ovf_I1: case EIlOpcode::Conv_Ovf_U1:
        case EIlOpcode::Conv_Ovf_I2: case EIlOpcode::Conv_Ovf_U2:
        case EIlOpcode::Conv_Ovf_I4: case EIlOpcode::Conv_Ovf_U4:
        case EIlOpcode::Conv_Ovf_I8: case EIlOpcode::Conv_Ovf_U8:
        case EIlOpcode::Ceq: case EIlOpcode::Cgt:
        case EIlOpcode::Cgt_Un: case EIlOpcode::Clt:
        case EIlOpcode::Clt_Un:
        case EIlOpcode::Ldlen:
        case EIlOpcode::Throw:
        case EIlOpcode::Endfinally:
        case EIlOpcode::Rethrow:
        case EIlOpcode::Add_Ovf: case EIlOpcode::Add_Ovf_Un:
        case EIlOpcode::Mul_Ovf: case EIlOpcode::Mul_Ovf_Un:
        case EIlOpcode::Sub_Ovf: case EIlOpcode::Sub_Ovf_Un:
        case EIlOpcode::Ldelem_I4: case EIlOpcode::Ldelem_I8:
        case EIlOpcode::Ldelem_R4: case EIlOpcode::Ldelem_R8:
        case EIlOpcode::Ldelem_Ref:
        case EIlOpcode::Stelem_I4: case EIlOpcode::Stelem_I8:
        case EIlOpcode::Stelem_R4: case EIlOpcode::Stelem_R8:
        case EIlOpcode::Stelem_Ref:
        case EIlOpcode::Ldind_I1: case EIlOpcode::Ldind_I4:
        case EIlOpcode::Ldind_I8: case EIlOpcode::Ldind_R4:
        case EIlOpcode::Ldind_R8: case EIlOpcode::Ldind_Ref:
        case EIlOpcode::Stind_I4: case EIlOpcode::Stind_I8:
        case EIlOpcode::Stind_R4: case EIlOpcode::Stind_R8:
        case EIlOpcode::Stind_Ref:
        case EIlOpcode::Endfilter:
            return 0;

        default:
            break;
        }

        /* ===== ShortInlineVar：1字节uint8变量索引 ===== */
        if (Opcode == EIlOpcode::LdLoc_S || Opcode == EIlOpcode::LdLocA_S
            || Opcode == EIlOpcode::StLoc_S
            || Opcode == EIlOpcode::LdArg_S || Opcode == EIlOpcode::LdArgA_S
            || Opcode == EIlOpcode::StArg_S)
        {
            OutInstruction.IntOperand = static_cast<int32_t>(ReadUInt8());
            return 1;
        }

        /* ===== InlineVar：2字节uint16变量索引 ===== */
        if (Opcode == EIlOpcode::LdLoc || Opcode == EIlOpcode::StLoc
            || Opcode == EIlOpcode::LdArg || Opcode == EIlOpcode::StArg)
        {
            OutInstruction.IntOperand = static_cast<int32_t>(ReadUInt16());
            return 2;
        }

        /* ===== ShortInlineI4/ShortInlineI8：1字节int8常量（Ldc_I4_S） ===== */
        if (Opcode == EIlOpcode::Ldc_I4_S)
        {
            OutInstruction.IntOperand = static_cast<int32_t>(ReadInt8());
            return 1;
        }

        /* ===== InlineI4：4字节int32 ===== */
        if (Opcode == EIlOpcode::Ldc_I4)
        {
            OutInstruction.IntOperand = ReadInt32();
            return 4;
        }

        /* ===== InlineI8：8字节int64 ===== */
        if (Opcode == EIlOpcode::Ldc_I8)
        {
            OutInstruction.LongOperand = ReadInt64();
            return 8;
        }

        /* ===== ShortInlineR4：4字节float ===== */
        if (Opcode == EIlOpcode::Ldc_R4)
        {
            OutInstruction.FloatOperand = ReadFloat();
            return 4;
        }

        /* ===== InlineR8：8字节double ===== */
        if (Opcode == EIlOpcode::Ldc_R8)
        {
            OutInstruction.DoubleOperand = ReadDouble();
            return 8;
        }

        /* ===== InlineToken：4字节uint32元数据token ===== */
        if (Opcode == EIlOpcode::Call || Opcode == EIlOpcode::Callvirt
            || Opcode == EIlOpcode::Newobj || Opcode == EIlOpcode::Calli
            || Opcode == EIlOpcode::LdStr || Opcode == EIlOpcode::LdToken
            || Opcode == EIlOpcode::Ldfld || Opcode == EIlOpcode::Ldflda
            || Opcode == EIlOpcode::Stfld || Opcode == EIlOpcode::Ldsfld
            || Opcode == EIlOpcode::Ldsflda || Opcode == EIlOpcode::Stsfld
            || Opcode == EIlOpcode::Newarr || Opcode == EIlOpcode::Isinst
            || Opcode == EIlOpcode::Castclass || Opcode == EIlOpcode::Box
            || Opcode == EIlOpcode::Unbox || Opcode == EIlOpcode::Unbox_Any
            || Opcode == EIlOpcode::Ldobj || Opcode == EIlOpcode::Stobj
            || Opcode == EIlOpcode::Cpobj || Opcode == EIlOpcode::Initobj
            || Opcode == EIlOpcode::Ldftn || Opcode == EIlOpcode::Ldvirtftn
            || Opcode == EIlOpcode::Sizeof
            || Opcode == EIlOpcode::Constrained
            || Opcode == EIlOpcode::Ldelema
            || Opcode == EIlOpcode::Ldelem || Opcode == EIlOpcode::Stelem)
        {
            OutInstruction.TokenOperand = ReadUInt32();
            return 4;
        }

        /* ===== ShortInlineBrTarget：1字节int8分支偏移 ===== */
        if (Opcode == EIlOpcode::Br_S || Opcode == EIlOpcode::Brfalse_S
            || Opcode == EIlOpcode::Brtrue_S || Opcode == EIlOpcode::Beq_S
            || Opcode == EIlOpcode::Bge_S || Opcode == EIlOpcode::Bgt_S
            || Opcode == EIlOpcode::Ble_S || Opcode == EIlOpcode::Blt_S
            || Opcode == EIlOpcode::Bne_Un_S || Opcode == EIlOpcode::Leave_S)
        {
            OutInstruction.BranchTarget = ParseBranchTarget(Data, Offset, true, OutInstruction.Offset);
            return 1;
        }

        /* ===== InlineBrTarget：4字节int32分支偏移 ===== */
        if (Opcode == EIlOpcode::Br || Opcode == EIlOpcode::Brfalse
            || Opcode == EIlOpcode::Brtrue || Opcode == EIlOpcode::Beq
            || Opcode == EIlOpcode::Bge || Opcode == EIlOpcode::Bgt
            || Opcode == EIlOpcode::Ble || Opcode == EIlOpcode::Blt
            || Opcode == EIlOpcode::Bne_Un || Opcode == EIlOpcode::Leave)
        {
            OutInstruction.BranchTarget = ParseBranchTarget(Data, Offset, false, OutInstruction.Offset);
            return 4;
        }

        /* ===== InlineSwitch：4字节计数 + count*4字节目标 ===== */
        if (Opcode == EIlOpcode::Switch)
        {
            int32_t TargetCount = ReadInt32();
            int32_t Consumed = 4;
            /* Switch的分支目标偏移是相对于Switch指令自身的偏移 */
            int32_t SwitchInstrEnd = OutInstruction.Offset + 4 + 4 + TargetCount * 4;
            for (int32_t i = 0; i < TargetCount; ++i)
            {
                int32_t RelOffset = static_cast<int32_t>(
                    static_cast<uint32_t>(Data[Offset + Consumed])
                    | (static_cast<uint32_t>(Data[Offset + Consumed + 1]) << 8)
                    | (static_cast<uint32_t>(Data[Offset + Consumed + 2]) << 16)
                    | (static_cast<uint32_t>(Data[Offset + Consumed + 3]) << 24));
                /* 目标偏移 = 当前指令结束位置 + 相对偏移 */
                OutInstruction.SwitchTargets.push_back(SwitchInstrEnd + RelOffset);
                Consumed += 4;
            }
            return Consumed;
        }

        /* ===== 前缀指令（Volatile/Unaligned/Tail/Readonly/Constrained/Arglist/Localloc） ===== */
        /* 这些前缀指令无操作数或已在上面的Token分支中处理 */
        if (Opcode == EIlOpcode::Volatile || Opcode == EIlOpcode::Unaligned
            || Opcode == EIlOpcode::Tail || Opcode == EIlOpcode::Readonly
            || Opcode == EIlOpcode::Arglist || Opcode == EIlOpcode::Localloc)
        {
            if (Opcode == EIlOpcode::Unaligned)
            {
                /* Unaligned有一个1字节对齐参数 */
                OutInstruction.IntOperand = static_cast<int32_t>(ReadUInt8());
                return 1;
            }
            return 0;
        }

        /* 未知操作码，不读取操作数 */
        return 0;
    }

    /**
     * 解析分支目标偏移
     * 将相对偏移转换为绝对偏移
     * 短格式：1字节int8，长格式：4字节int32
     * 注意：分支偏移是相对于当前指令结束位置的有符号偏移
     *       但在DecodeInstruction中，Offset已经指向操作数起始位置，
     *       所以需要加上操作数自身的大小来得到指令结束位置
     */
    int32_t FIlParser::ParseBranchTarget(const TArray<uint8_t>& Data, int32_t Offset,
        bool IsShort, int32_t InstructionOffset)
    {
        if (IsShort)
        {
            /* 短格式：1字节有符号偏移 */
            int8_t RelOffset = static_cast<int8_t>(Data[Offset]);
            /* 分支目标 = 指令偏移 + 指令大小(2字节：1字节opcode + 1字节operand) + 相对偏移 */
            /* 对于双字节opcode的短分支指令（不存在于标准IL中，此处安全处理） */
            return InstructionOffset + 2 + RelOffset;
        }
        else
        {
            /* 长格式：4字节有符号偏移 */
            int32_t RelOffset = static_cast<int32_t>(
                static_cast<uint32_t>(Data[Offset])
                | (static_cast<uint32_t>(Data[Offset + 1]) << 8)
                | (static_cast<uint32_t>(Data[Offset + 2]) << 16)
                | (static_cast<uint32_t>(Data[Offset + 3]) << 24));
            /* 分支目标 = 指令偏移 + 指令大小(5字节：1字节opcode + 4字节operand) + 相对偏移 */
            return InstructionOffset + 5 + RelOffset;
        }
    }

} // namespace ir2cpp
