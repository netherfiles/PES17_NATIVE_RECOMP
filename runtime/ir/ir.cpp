#include "ir.h"

namespace pes17::ir {

const char* opcodeName(Opcode opcode) {
    switch (opcode) {
        case Opcode::Push: return "Push";
        case Opcode::Pop: return "Pop";
        case Opcode::Load: return "Load";
        case Opcode::Store: return "Store";
        case Opcode::Move: return "Move";
        case Opcode::Address: return "Address";
        case Opcode::Add: return "Add";
        case Opcode::Subtract: return "Subtract";
        case Opcode::Compare: return "Compare";
        case Opcode::CallDirect: return "CallDirect";
        case Opcode::CallIndirect: return "CallIndirect";
        case Opcode::Branch: return "Branch";
        case Opcode::BranchIfEqual: return "BranchIfEqual";
        case Opcode::BranchIfNotEqual: return "BranchIfNotEqual";
        case Opcode::Return: return "Return";
        case Opcode::Increment: return "Increment";
        case Opcode::Xor: return "Xor";
        case Opcode::ShiftLeft: return "ShiftLeft";
        case Opcode::Test: return "Test";
        case Opcode::MoveZeroExtend: return "MoveZeroExtend";
        case Opcode::BranchIfAbove: return "BranchIfAbove";
        case Opcode::SetIfEqual: return "SetIfEqual";
        case Opcode::AddWithCarry: return "AddWithCarry";
        case Opcode::BitScanForward: return "BitScanForward";
        case Opcode::BitScanReverse: return "BitScanReverse";
        case Opcode::ByteSwap: return "ByteSwap";
        case Opcode::BitTest: return "BitTest";
        case Opcode::BitTestComplement: return "BitTestComplement";
        case Opcode::BitTestReset: return "BitTestReset";
        case Opcode::BitTestSet: return "BitTestSet";
        case Opcode::ConvertByteToWord: return "ConvertByteToWord";
        case Opcode::ClearCarry: return "ClearCarry";
        case Opcode::ClearDirection: return "ClearDirection";
        case Opcode::BranchIndirect: return "BranchIndirect";
        case Opcode::SubtractWithBorrow: return "SubtractWithBorrow";
        case Opcode::Exchange: return "Exchange";
        case Opcode::PushFlags: return "PushFlags";
        case Opcode::Fcmovu: return "Fcmovu";
        case Opcode::BranchIfAboveEqual: return "BranchIfAboveEqual";
        case Opcode::BranchIfBelow: return "BranchIfBelow";
        case Opcode::BranchIfBelowEqual: return "BranchIfBelowEqual";
        case Opcode::BranchIfGreater: return "BranchIfGreater";
        case Opcode::BranchIfGreaterEqual: return "BranchIfGreaterEqual";
        case Opcode::BranchIfLess: return "BranchIfLess";
        case Opcode::BranchIfLessEqual: return "BranchIfLessEqual";
        case Opcode::BranchIfOverflow: return "BranchIfOverflow";
        case Opcode::BranchIfNotOverflow: return "BranchIfNotOverflow";
        case Opcode::BranchIfSign: return "BranchIfSign";
        case Opcode::And: return "And";
        case Opcode::Or: return "Or";
        case Opcode::ShiftRight: return "ShiftRight";
        case Opcode::PushFpu: return "PushFpu";
        case Opcode::PopFpu: return "PopFpu";
        case Opcode::AddFpu: return "AddFpu";
        case Opcode::MulFpu: return "MulFpu";
        case Opcode::DivFpu: return "DivFpu";
        case Opcode::FpuCompareFlags: return "FpuCompareFlags";
        case Opcode::SubFpu: return "SubFpu";
        case Opcode::SubReverseFpu: return "SubReverseFpu";
        case Opcode::DivReverseFpu: return "DivReverseFpu";
        case Opcode::FpuLoadConst: return "FpuLoadConst";
        case Opcode::FpuNegate: return "FpuNegate";
        case Opcode::FpuSqrt: return "FpuSqrt";
        case Opcode::MoveAligned: return "MoveAligned";
        case Opcode::Multiply: return "Multiply";
        case Opcode::Negate: return "Negate";
        case Opcode::Not: return "Not";
        case Opcode::MoveSignExtend: return "MoveSignExtend";
        case Opcode::Leave: return "Leave";
        case Opcode::PopFlags: return "PopFlags";
        case Opcode::Unsupported: return "Unsupported";
    }
    return "Unknown";
}

} // namespace pes17::ir
