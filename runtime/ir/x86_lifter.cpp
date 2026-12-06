
#include "x86_lifter.h"
#include <capstone/x86.h>

namespace pes17::ir {

namespace {
Register mapRegister(std::uint32_t reg) {
    switch (reg) {
        case X86_REG_EAX: return Register::EAX;
        case X86_REG_EBX: return Register::EBX;
        case X86_REG_ECX: return Register::ECX;
        case X86_REG_EDX: return Register::EDX;
        case X86_REG_ESI: return Register::ESI;
        case X86_REG_EDI: return Register::EDI;
        case X86_REG_EBP: return Register::EBP;
        case X86_REG_ESP: return Register::ESP;
        
        // CORREÇÃO ADICIONADA AQUI (Mapeia 8 e 16 bits para 32 bits)
        case X86_REG_AL: case X86_REG_AH: case X86_REG_AX: return Register::EAX;
        case X86_REG_BL: case X86_REG_BH: case X86_REG_BX: return Register::EBX;
        case X86_REG_CL: case X86_REG_CH: case X86_REG_CX: return Register::ECX;
        case X86_REG_DL: case X86_REG_DH: case X86_REG_DX: return Register::EDX;
        case X86_REG_SI: return Register::ESI;
        case X86_REG_DI: return Register::EDI;
        case X86_REG_SP: return Register::ESP;
        case X86_REG_BP: return Register::EBP;

        case X86_REG_XMM0: return Register::XMM0;
        case X86_REG_XMM1: return Register::XMM1;
        case X86_REG_XMM2: return Register::XMM2;
        case X86_REG_XMM3: return Register::XMM3;
        case X86_REG_XMM4: return Register::XMM4;
        case X86_REG_XMM5: return Register::XMM5;
        case X86_REG_XMM6: return Register::XMM6;
        case X86_REG_XMM7: return Register::XMM7;

        default: return Register::None;
    }
}

Operand liftOperand(const x86::DecodedInstruction::Operand& source) {
    Operand result;
    result.width = static_cast<std::uint8_t>(source.size * 8);
    using SourceKind = x86::DecodedInstruction::Operand::Kind;

    switch (source.kind) {
        case SourceKind::Register:
            if (source.reg >= X86_REG_ST0 && source.reg <= X86_REG_ST7) {
                result.kind = OperandKind::FpuRegister;
                result.fpuIndex = static_cast<std::uint8_t>(source.reg - X86_REG_ST0);
                break;
            }
            result.kind = OperandKind::Register;
            result.reg = mapRegister(source.reg);
            switch (source.reg) {
                case X86_REG_AH: case X86_REG_BH:
                case X86_REG_CH: case X86_REG_DH:
                    result.regBitOffset = 8;
                    break;
                default:
                    result.regBitOffset = 0;
                    break;
            }
            break;
        case SourceKind::Immediate:
            result.kind = OperandKind::Immediate;
            result.immediate = source.immediate;
            break;
        case SourceKind::Memory:
            result.kind = OperandKind::Memory;
            result.memory.base = mapRegister(source.memoryBase);
            result.memory.index = mapRegister(source.memoryIndex);
            result.memory.scale = static_cast<std::uint8_t>(source.memoryScale);
            result.memory.displacement = source.memoryDisplacement;
            result.memory.width = result.width;
            break;
        case SourceKind::Invalid:
            result.kind = OperandKind::None;
            break;
    }
    return result;
}
}

Instruction X86Lifter::liftInstruction(const x86::DecodedInstruction& source) const {
    Instruction result;
    result.sourceAddress = source.address;
    result.nextAddress = source.address + source.size;
    result.originalMnemonic = source.mnemonic;
    result.originalOperands = source.operands;
    result.hasTarget = source.hasTarget;
    result.target = source.target;
    result.operands.reserve(source.decodedOperands.size());

    for (const auto& operand : source.decodedOperands) {
        result.operands.push_back(liftOperand(operand));
    }

    auto setMathFlags = [&]() {
        result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF) | static_cast<std::uint8_t>(Flag::PF);
    };
    auto setIncrementFlags = [&]() {
        result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF) | static_cast<std::uint8_t>(Flag::PF);
    };
    auto setRotateFlags = [&]() {
        result.flagsWritten = static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::OF);
    };

    // String instructions: the element width comes from the mnemonic, the
    // ESI/EDI operands are implicit, and a REP prefix is part of the mnemonic.
    {
        using OpKind = x86::DecodedInstruction::Operand::Kind;
        bool allMemory = !source.decodedOperands.empty();
        for (const auto& op : source.decodedOperands)
            if (op.kind != OpKind::Memory) allMemory = false;

        switch (source.instructionId) {
            case X86_INS_MOVSB:
            case X86_INS_MOVSW:
            case X86_INS_MOVSQ:
            case X86_INS_MOVSD:
                if (allMemory) { result.opcode = Opcode::StringMove; return result; }
                break;
            case X86_INS_STOSB:
            case X86_INS_STOSW:
            case X86_INS_STOSD:
                result.opcode = Opcode::StringStore; return result;
            case X86_INS_LODSB:
            case X86_INS_LODSW:
            case X86_INS_LODSD:
                result.opcode = Opcode::StringLoad; return result;
            case X86_INS_SCASB:
            case X86_INS_SCASW:
            case X86_INS_SCASD:
                result.opcode = Opcode::StringCompare;
                result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) |
                    static_cast<std::uint8_t>(Flag::CF) |
                    static_cast<std::uint8_t>(Flag::SF) |
                    static_cast<std::uint8_t>(Flag::OF);
                return result;
            case X86_INS_CMPSB:
            case X86_INS_CMPSW:
            case X86_INS_CMPSD:
                if (!allMemory) break;
                result.opcode = Opcode::StringCompare;
                result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) |
                    static_cast<std::uint8_t>(Flag::CF) |
                    static_cast<std::uint8_t>(Flag::SF) |
                    static_cast<std::uint8_t>(Flag::OF);
                return result;
            default: break;
        }
    }

    // Every SETcc form shares one IR opcode; the codegen resolves the condition
    // from the mnemonic.
    if (source.mnemonic.rfind("set", 0) == 0) {
        result.opcode = Opcode::SetCondition;
        result.flagsRead = static_cast<std::uint8_t>(Flag::ZF) |
            static_cast<std::uint8_t>(Flag::CF) |
            static_cast<std::uint8_t>(Flag::SF) |
            static_cast<std::uint8_t>(Flag::OF) |
            static_cast<std::uint8_t>(Flag::PF);
        return result;
    }

    switch (source.instructionId) {
        case X86_INS_PUSH: result.opcode = Opcode::Push; break;
        case X86_INS_POP: result.opcode = Opcode::Pop; break;
        case X86_INS_MOV: {
            // Segment-register moves only matter in segmented 16-bit code; the
            // Win32 flat model treats them as no-ops.
            bool segmentOperand = false;
            for (const auto& op : source.decodedOperands)
                if (op.kind == x86::DecodedInstruction::Operand::Kind::Register &&
                    (op.reg == X86_REG_CS || op.reg == X86_REG_DS || op.reg == X86_REG_ES ||
                     op.reg == X86_REG_SS || op.reg == X86_REG_FS || op.reg == X86_REG_GS))
                    segmentOperand = true;
            if (segmentOperand) { result.opcode = Opcode::NoOperation; break; }
            if (result.operands.size() >= 2) {
                const auto dstKind = result.operands[0].kind;
                const auto srcKind = result.operands[1].kind;
                if (dstKind == OperandKind::Register && srcKind == OperandKind::Memory) result.opcode = Opcode::Load;
                else if (dstKind == OperandKind::Memory && (srcKind == OperandKind::Register || srcKind == OperandKind::Immediate)) result.opcode = Opcode::Store;
                else result.opcode = Opcode::Move;
            } else result.opcode = Opcode::Move;
            break;
        }
        case X86_INS_LEA: result.opcode = Opcode::Address; break;
        case X86_INS_ADD: result.opcode = Opcode::Add; setMathFlags(); break;
        case X86_INS_SUB: result.opcode = Opcode::Subtract; setMathFlags(); break;
        case X86_INS_CMP: result.opcode = Opcode::Compare; setMathFlags(); break;
        case X86_INS_CALL: result.opcode = source.hasTarget ? Opcode::CallDirect : Opcode::CallIndirect; break;
        case X86_INS_JMP: result.opcode = source.hasTarget ? Opcode::Branch : Opcode::BranchIndirect; break;
        case X86_INS_JE: result.opcode = Opcode::BranchIfEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_JNE: result.opcode = Opcode::BranchIfNotEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_RET:
        case X86_INS_RETF: result.opcode = Opcode::Return; break;
        
        case X86_INS_INC: result.opcode = Opcode::Increment; setIncrementFlags(); break;
        case X86_INS_DEC: result.opcode = Opcode::Decrement; setIncrementFlags(); break;
        case X86_INS_XOR: result.opcode = Opcode::Xor; setMathFlags(); break;
        case X86_INS_SHL:
        case X86_INS_SAL: result.opcode = Opcode::ShiftLeft; setMathFlags(); break;
        case X86_INS_TEST: result.opcode = Opcode::Test; setMathFlags(); break;
        case X86_INS_MOVZX: result.opcode = Opcode::MoveZeroExtend; break;
        case X86_INS_JA: result.opcode = Opcode::BranchIfAbove; break;
        case X86_INS_JAE: result.opcode = Opcode::BranchIfAboveEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_JB: result.opcode = Opcode::BranchIfBelow; result.flagsRead = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_JBE: result.opcode = Opcode::BranchIfBelowEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_JG: result.opcode = Opcode::BranchIfGreater; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JGE: result.opcode = Opcode::BranchIfGreaterEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JL: result.opcode = Opcode::BranchIfLess; result.flagsRead = static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JLE: result.opcode = Opcode::BranchIfLessEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JO: result.opcode = Opcode::BranchIfOverflow; result.flagsRead = static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JNO: result.opcode = Opcode::BranchIfNotOverflow; result.flagsRead = static_cast<std::uint8_t>(Flag::OF); break;
        case X86_INS_JS: result.opcode = Opcode::BranchIfSign; result.flagsRead = static_cast<std::uint8_t>(Flag::SF); break;
        case X86_INS_JNS: result.opcode = Opcode::BranchIfNotSign; result.flagsRead = static_cast<std::uint8_t>(Flag::SF); break;
        case X86_INS_JP: result.opcode = Opcode::BranchIfParity; result.flagsRead = static_cast<std::uint8_t>(Flag::PF); break;
        case X86_INS_JNP: result.opcode = Opcode::BranchIfNotParity; result.flagsRead = static_cast<std::uint8_t>(Flag::PF); break;
        case X86_INS_SETE: result.opcode = Opcode::SetIfEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_SBB: result.opcode = Opcode::SubtractWithBorrow; setMathFlags(); break;
        case X86_INS_ADC: result.opcode = Opcode::AddWithCarry; setMathFlags(); break;
        case X86_INS_BSF: result.opcode = Opcode::BitScanForward; result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_BSR: result.opcode = Opcode::BitScanReverse; result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_BSWAP: result.opcode = Opcode::ByteSwap; break;
        case X86_INS_BT: result.opcode = Opcode::BitTest; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_BTC: result.opcode = Opcode::BitTestComplement; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_BTR: result.opcode = Opcode::BitTestReset; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_BTS: result.opcode = Opcode::BitTestSet; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_CBW: result.opcode = Opcode::ConvertByteToWord; break;
        case X86_INS_CLC: result.opcode = Opcode::ClearCarry; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_CLD: result.opcode = Opcode::ClearDirection; result.flagsWritten = static_cast<std::uint8_t>(Flag::DF); break;
        case X86_INS_STD: result.opcode = Opcode::SetDirection; result.flagsWritten = static_cast<std::uint8_t>(Flag::DF); break;
        case X86_INS_DAS: result.opcode = Opcode::DecimalAdjustAfterSubtraction;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::PF);
            break;
        case X86_INS_AAA: result.opcode = Opcode::AsciiAdjustAfterAddition;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::AF) | static_cast<std::uint8_t>(Flag::CF);
            break;
        case X86_INS_AAS: result.opcode = Opcode::AsciiAdjustAfterSubtraction;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::AF) | static_cast<std::uint8_t>(Flag::CF);
            break;
        case X86_INS_AAM: result.opcode = Opcode::AsciiAdjustForMultiply;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::PF);
            break;
        case X86_INS_AAD: result.opcode = Opcode::AsciiAdjustForDivision;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::PF);
            break;
        case X86_INS_DIV: result.opcode = Opcode::Divide; break;
        case X86_INS_IDIV: result.opcode = Opcode::DivideSigned; break;
        case X86_INS_ARPL: result.opcode = Opcode::AdjustRequestedPrivilegeLevel; result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_IN:
        case X86_INS_OUT: result.opcode = Opcode::NoOperation; break;
        case X86_INS_LOOP: result.opcode = Opcode::Loop; break;
        case X86_INS_LOOPE: result.opcode = Opcode::LoopIfEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_LOOPNE: result.opcode = Opcode::LoopIfNotEqual; result.flagsRead = static_cast<std::uint8_t>(Flag::ZF); break;
        case X86_INS_JECXZ: result.opcode = Opcode::JumpIfEcxZero; break;
        case X86_INS_FABS: result.opcode = Opcode::FpuAbs; break;
        case X86_INS_FNSTCW: result.opcode = Opcode::FpuControlWordStore; break;
        case X86_INS_FLDCW: result.opcode = Opcode::FpuControlWordLoad; break;
        case X86_INS_FIADD: result.opcode = Opcode::AddFpu; break;
        case X86_INS_FIMUL: result.opcode = Opcode::MulFpu; break;
        case X86_INS_FIDIV: result.opcode = Opcode::DivFpu; break;
        case X86_INS_FIDIVR: result.opcode = Opcode::DivReverseFpu; break;
        case X86_INS_FISUB: result.opcode = Opcode::SubFpu; break;
        case X86_INS_FISUBR: result.opcode = Opcode::SubReverseFpu; break;
        case X86_INS_STC: result.opcode = Opcode::SetCarry; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_CMC: result.opcode = Opcode::ComplementCarry; result.flagsWritten = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_PUSHAL: result.opcode = Opcode::PushAll; break;
        case X86_INS_POPAL: result.opcode = Opcode::PopAll; break;
        case X86_INS_NOP: result.opcode = Opcode::NoOperation; break;
        case X86_INS_INT3: result.opcode = Opcode::Breakpoint; break;
        case X86_INS_DAA: result.opcode = Opcode::DecimalAdjustAfterAddition;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::SF) | static_cast<std::uint8_t>(Flag::PF);
            break;
        case X86_INS_SAHF:
            result.opcode = Opcode::LoadFlagsFromAh;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) |
                static_cast<std::uint8_t>(Flag::CF) |
                static_cast<std::uint8_t>(Flag::SF) |
                static_cast<std::uint8_t>(Flag::OF) |
                static_cast<std::uint8_t>(Flag::PF) |
                static_cast<std::uint8_t>(Flag::AF);
            break;
        case X86_INS_LAHF: result.opcode = Opcode::StoreAhFromFlags; break;
        case X86_INS_CWDE: result.opcode = Opcode::ConvertWordToDword; break;
        case X86_INS_CDQ: result.opcode = Opcode::ConvertDwordToQword; break;
        case X86_INS_RDTSC: result.opcode = Opcode::ReadTimestampCounter; break;
        case X86_INS_ROL: result.opcode = Opcode::RotateLeft; setRotateFlags(); break;
        case X86_INS_ROR: result.opcode = Opcode::RotateRight; setRotateFlags(); break;
        case X86_INS_RCL: result.opcode = Opcode::RotateLeftThroughCarry; setRotateFlags(); result.flagsRead = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_RCR: result.opcode = Opcode::RotateRightThroughCarry; setRotateFlags(); result.flagsRead = static_cast<std::uint8_t>(Flag::CF); break;
        case X86_INS_SHLD: result.opcode = Opcode::ShiftLeftDouble; setMathFlags(); break;
        case X86_INS_SHRD: result.opcode = Opcode::ShiftRightDouble; setMathFlags(); break;
        case X86_INS_XADD: result.opcode = Opcode::ExchangeAdd; setMathFlags(); break;
        case X86_INS_FNSTSW: result.opcode = Opcode::FpuStatusWordStore; break;
        case X86_INS_FCOM:
        case X86_INS_FCOMP:
        case X86_INS_FUCOM:
        case X86_INS_FUCOMP:
        case X86_INS_FCOMPP:
        case X86_INS_FUCOMPP: result.opcode = Opcode::FpuCompare; break;
        case X86_INS_STI:
        case X86_INS_CLI:
        case X86_INS_HLT: result.opcode = Opcode::NoOperation; break;
        case X86_INS_INT:
        case X86_INS_INT1: result.opcode = Opcode::Breakpoint; break;
        case X86_INS_XLATB: result.opcode = Opcode::TranslateByte; break;
        case X86_INS_XCHG: result.opcode = Opcode::Exchange; break;
        case X86_INS_PUSHFD: result.opcode = Opcode::PushFlags; break;
        case X86_INS_FCMOVU: result.opcode = Opcode::Fcmovu; result.flagsRead = static_cast<std::uint8_t>(Flag::PF); break;
        case X86_INS_FCOMI:
        case X86_INS_FUCOMI: result.opcode = Opcode::FpuCompareFlags; result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) | static_cast<std::uint8_t>(Flag::PF) | static_cast<std::uint8_t>(Flag::CF) | static_cast<std::uint8_t>(Flag::OF) | static_cast<std::uint8_t>(Flag::SF); break;

        // Instruções do Claude (Matemática e Ponto Flutuante)
        case X86_INS_AND: result.opcode = Opcode::And; setMathFlags(); break;
        case X86_INS_OR: result.opcode = Opcode::Or; setMathFlags(); break;
        case X86_INS_SHR: result.opcode = Opcode::ShiftRight; setMathFlags(); break;
        case X86_INS_SAR: result.opcode = Opcode::ShiftRight; setMathFlags(); break;
        
        case X86_INS_FLD: result.opcode = Opcode::PushFpu; break;
        case X86_INS_FILD: result.opcode = Opcode::PushFpu; break;
        case X86_INS_FST: result.opcode = Opcode::PopFpu; break;
        case X86_INS_FSTP: result.opcode = Opcode::PopFpu; break;
        case X86_INS_FIST: result.opcode = Opcode::PopFpu; break;
        case X86_INS_FISTP:
        case X86_INS_FISTTP: result.opcode = Opcode::PopFpu; break;
        // Capstone 5.x reports "faddp" with the FADD id; the generator decides
        // the pop from the mnemonic.
        case X86_INS_FADD: result.opcode = Opcode::AddFpu; break;
        case X86_INS_FMUL:
        case X86_INS_FMULP: result.opcode = Opcode::MulFpu; break;
        case X86_INS_FDIV:
        case X86_INS_FDIVP: result.opcode = Opcode::DivFpu; break;
        case X86_INS_FDIVR:
        case X86_INS_FDIVRP: result.opcode = Opcode::DivReverseFpu; break;
        case X86_INS_FSUB:
        case X86_INS_FSUBP: result.opcode = Opcode::SubFpu; break;
        case X86_INS_FSUBR:
        case X86_INS_FSUBRP: result.opcode = Opcode::SubReverseFpu; break;
        case X86_INS_FLDZ:
        case X86_INS_FLD1:
        case X86_INS_FLDPI:
        case X86_INS_FLDL2E:
        case X86_INS_FLDL2T:
        case X86_INS_FLDLG2:
        case X86_INS_FLDLN2: result.opcode = Opcode::FpuLoadConst; break;
        case X86_INS_FCHS: result.opcode = Opcode::FpuNegate; break;
        case X86_INS_FSQRT: result.opcode = Opcode::FpuSqrt; break;
        case X86_INS_FXCH: result.opcode = Opcode::Exchange; break;

        case X86_INS_MOVAPS:
        case X86_INS_MOVUPS:
        case X86_INS_MOVDQA:
        case X86_INS_MOVDQU:
        case X86_INS_MOVSS:
        case X86_INS_MOVSD: result.opcode = Opcode::MoveAligned; break;

        case X86_INS_IMUL:
        case X86_INS_MUL: result.opcode = Opcode::Multiply; setMathFlags(); break;
        case X86_INS_NEG: result.opcode = Opcode::Negate; setMathFlags(); break;
        case X86_INS_NOT: result.opcode = Opcode::Not; break;
        case X86_INS_MOVSX: result.opcode = Opcode::MoveSignExtend; break;
        case X86_INS_LEAVE: result.opcode = Opcode::Leave; break;
        // Far call/return and far-pointer loads differ from the near forms
        // only by the segment selector, which the Win32 flat model ignores.
        case X86_INS_LCALL:
        case X86_INS_LJMP:
            result.opcode = source.hasTarget ?
                (source.instructionId == X86_INS_LCALL ? Opcode::CallDirect : Opcode::Branch) :
                Opcode::Unsupported;
            break;
        case X86_INS_IRET:
        case X86_INS_IRETD: {
            result.opcode = Opcode::Return;
            // A far return pops EIP, CS (and EFLAGS for IRETD): skip the two
            // extra dwords so the stack pointer stays consistent.
            Operand extra;
            extra.kind = OperandKind::Immediate;
            extra.width = 32;
            extra.immediate = 8;
            result.operands.push_back(extra);
            break;
        }
        case X86_INS_CMPXCHG8B:
            result.opcode = Opcode::CompareExchange8Bytes;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF);
            break;
        case X86_INS_CVTTSD2SI:
            result.opcode = Opcode::ConvertDoubleToIntTruncate;
            break;
        case X86_INS_LDS:
        case X86_INS_LES:
        case X86_INS_LFS:
        case X86_INS_LGS:
        case X86_INS_LSS:
            result.opcode = Opcode::Load;
            break;
        // Port I/O has no meaning inside the sandboxed recompiled runtime.
        case X86_INS_INSB:
        case X86_INS_INSW:
        case X86_INS_INSD:
        case X86_INS_OUTSB:
        case X86_INS_OUTSW:
        case X86_INS_OUTSD:
            result.opcode = Opcode::NoOperation;
            break;

        case X86_INS_POPFD:
        case X86_INS_POPF:
            result.opcode = Opcode::PopFlags;
            result.flagsWritten = static_cast<std::uint8_t>(Flag::ZF) |
                static_cast<std::uint8_t>(Flag::CF) |
                static_cast<std::uint8_t>(Flag::SF) |
                static_cast<std::uint8_t>(Flag::OF) |
                static_cast<std::uint8_t>(Flag::PF) |
                static_cast<std::uint8_t>(Flag::AF) |
                static_cast<std::uint8_t>(Flag::DF);
            break;

        default: result.opcode = Opcode::Unsupported; break;
    }
    return result;
}

Function X86Lifter::lift(const analysis::Function& source) const {
    Function result;
    result.entry = source.entry;
    for (const auto& [address, sourceBlock] : source.blocks) {
        Block block;
        block.start = address;
        block.successors = sourceBlock.successors;
        for (const auto& sourceInstruction : sourceBlock.instructions) {
            auto instruction = liftInstruction(sourceInstruction);
            if (instruction.opcode == Opcode::Unsupported) ++result.unsupportedCount;
            block.instructions.push_back(std::move(instruction));
        }
        result.blocks.push_back(std::move(block));
    }
    return result;
}

} // namespace pes17::ir
