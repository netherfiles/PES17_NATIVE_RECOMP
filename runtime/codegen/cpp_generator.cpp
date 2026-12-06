#include "cpp_generator.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>

namespace pes17::codegen {

namespace {

std::string hexAddress(std::uint64_t address) {
    std::ostringstream out;
    out << std::hex << std::setw(8) << std::setfill('0') << address;
    return out.str();
}

std::string blockLabel(std::uint64_t address) {
    return "block_" + hexAddress(address);
}

std::string regExpr(ir::Register reg) {
    using R = ir::Register;
    switch (reg) {
        case R::EAX: return "state.reg(pes17::ir::Register::EAX)";
        case R::EBX: return "state.reg(pes17::ir::Register::EBX)";
        case R::ECX: return "state.reg(pes17::ir::Register::ECX)";
        case R::EDX: return "state.reg(pes17::ir::Register::EDX)";
        case R::ESI: return "state.reg(pes17::ir::Register::ESI)";
        case R::EDI: return "state.reg(pes17::ir::Register::EDI)";
        case R::EBP: return "state.reg(pes17::ir::Register::EBP)";
        case R::ESP: return "state.reg(pes17::ir::Register::ESP)";
        default: break;
    }
    return {};
}

std::string xmmExpr(ir::Register reg) {
    return "state.xmm(" + std::to_string(static_cast<unsigned>(ir::xmmIndex(reg))) + "u)";
}

std::string immediateExpr(std::int64_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << static_cast<std::uint32_t>(value) << "u";
    return out.str();
}

std::string addressExpr(const ir::MemoryOperand& memory) {
    std::string expression;
    if (memory.base != ir::Register::None)
        expression = regExpr(memory.base);

    if (memory.index != ir::Register::None) {
        if (!expression.empty()) expression += " + ";
        expression += "(" + regExpr(memory.index) + " * " +
            std::to_string(memory.scale) + "u)";
    }

    if (memory.displacement != 0) {
        if (!expression.empty()) expression += " + ";
        expression += immediateExpr(memory.displacement);
    }

    if (expression.empty()) expression = "0u";
    return "(" + expression + ")";
}

unsigned widthOf(const ir::Operand& operand) {
    unsigned width = operand.width;
    if (width == 0 && operand.kind == ir::OperandKind::Memory)
        width = operand.memory.width;
    return width == 0 ? 32u : width;
}

std::string maskLiteral(unsigned width) {
    switch (width) {
        case 8: return "0xffu";
        case 16: return "0xffffu";
        default: return "0xffffffffu";
    }
}

std::string signLiteral(unsigned width) {
    switch (width) {
        case 8: return "0x80u";
        case 16: return "0x8000u";
        default: return "0x80000000u";
    }
}

// Signed conversion of a 32-bit expression truncated to 'width' bits.
std::string signExtendExpr(unsigned width, const std::string& value) {
    switch (width) {
        case 8:
            return "static_cast<std::int32_t>(static_cast<std::int8_t>(" + value + "))";
        case 16:
            return "static_cast<std::int32_t>(static_cast<std::int16_t>(" + value + "))";
        default:
            return "static_cast<std::int32_t>(" + value + ")";
    }
}

bool validOperand(const ir::Operand& operand, std::string& error) {
    if (operand.width != 0 && operand.width != 8 && operand.width != 16 && operand.width != 32) {
        error = "Unsupported operand width";
        return false;
    }
    if (operand.kind == ir::OperandKind::Register && regExpr(operand.reg).empty()) {
        error = "Unsupported register operand (only 32-bit GPRs are handled here)";
        return false;
    }
    return true;
}

bool emitRead(
    std::ostringstream& out,
    const ir::Operand& operand,
    const std::string& variable,
    std::string& error) {

    if (!validOperand(operand, error)) return false;

    const unsigned width = widthOf(operand);

    switch (operand.kind) {
        case ir::OperandKind::Register: {
            std::string expression = regExpr(operand.reg);
            if (operand.regBitOffset != 0)
                expression = "(" + expression + " >> " +
                    std::to_string(static_cast<unsigned>(operand.regBitOffset)) + "u)";
            if (width == 8) expression = "(" + expression + " & 0xffu)";
            else if (width == 16) expression = "(" + expression + " & 0xffffu)";
            out << "        const std::uint32_t " << variable << " = " << expression << ";\n";
            return true;
        }
        case ir::OperandKind::Immediate:
            out << "        const std::uint32_t " << variable << " = " <<
                immediateExpr(static_cast<std::int64_t>(
                    static_cast<std::uint32_t>(operand.immediate) &
                    ((width >= 32) ? 0xffffffffu : ((1u << width) - 1u)))) << ";\n";
            return true;
        case ir::OperandKind::Memory: {
            const char* reader = width == 8 ? "read8" : width == 16 ? "read16" : "read32";
            out << "        const auto " << variable << "_read = state.memory." << reader
                << "(" << addressExpr(operand.memory) << ");\n"
                << "        if (!" << variable << "_read) return false;\n"
                << "        const std::uint32_t " << variable
                << " = static_cast<std::uint32_t>(*" << variable << "_read);\n";
            return true;
        }
        case ir::OperandKind::FpuRegister:
            error = "x87 register cannot be read as a general-purpose operand";
            return false;
        case ir::OperandKind::None:
            error = "Missing operand";
            return false;
    }
    error = "Unknown operand kind";
    return false;
}

bool emitWrite(
    std::ostringstream& out,
    const ir::Operand& operand,
    const std::string& value,
    std::string& error) {

    if (!validOperand(operand, error)) return false;

    const unsigned width = widthOf(operand);

    switch (operand.kind) {
        case ir::OperandKind::Register: {
            const std::string reg = regExpr(operand.reg);
            if (width == 32 && operand.regBitOffset == 0) {
                out << "        " << reg << " = " << value << ";\n";
                return true;
            }
            const std::string mask = maskLiteral(width);
            const unsigned shift = operand.regBitOffset;
            out << "        " << reg << " = (" << reg << " & ~(" << mask
                << " << " << shift << "u)) | ((" << value << " & " << mask
                << ") << " << shift << "u);\n";
            return true;
        }
        case ir::OperandKind::Memory: {
            const char* writer = width == 8 ? "write8" : width == 16 ? "write16" : "write32";
            out << "        if (!state.memory." << writer << "(" << addressExpr(operand.memory)
                << ", static_cast<std::uint" << width << "_t>(" << value << "))) return false;\n";
            return true;
        }
        case ir::OperandKind::Immediate:
            error = "Cannot write to an immediate operand";
            return false;
        case ir::OperandKind::FpuRegister:
            error = "x87 register cannot be written as a general-purpose operand";
            return false;
        case ir::OperandKind::None:
            error = "Missing destination operand";
            return false;
    }
    error = "Unknown destination operand";
    return false;
}

// Loads an FPU source (ST(i) or 32/64-bit memory) into a long double variable.
bool emitFpuRead(
    std::ostringstream& out,
    const ir::Operand& operand,
    const std::string& variable,
    std::string& error) {

    const unsigned width = widthOf(operand);
    if (operand.kind == ir::OperandKind::FpuRegister) {
        if (operand.fpuIndex > 7) {
            error = "Invalid x87 stack index";
            return false;
        }
        out << "        const long double " << variable << " = state.fpu("
            << static_cast<unsigned>(operand.fpuIndex) << "u);\n";
        return true;
    }
    if (operand.kind == ir::OperandKind::Memory && (width == 32 || width == 64)) {
        if (width == 32) {
            out << "        const auto " << variable << "_bits = state.memory.read32("
                << addressExpr(operand.memory) << ");\n"
                << "        if (!" << variable << "_bits) return false;\n"
                << "        const long double " << variable << " = static_cast<long double>(std::bit_cast<float>(*"
                << variable << "_bits));\n";
        } else {
            out << "        const auto " << variable << "_bits = state.memory.read64("
                << addressExpr(operand.memory) << ");\n"
                << "        if (!" << variable << "_bits) return false;\n"
                << "        const long double " << variable << " = static_cast<long double>(std::bit_cast<double>(*"
                << variable << "_bits));\n";
        }
        return true;
    }
    error = "Unsupported x87 memory operand";
    return false;
}

bool emitPushReturnAddress(
    std::ostringstream& out,
    const ir::Instruction& instruction,
    std::string& error) {
    if (instruction.nextAddress == 0) {
        error = "CALL without a known next instruction address at 0x" +
            hexAddress(instruction.sourceAddress);
        return false;
    }
    out << "        state.reg(pes17::ir::Register::ESP) -= 4u;\n"
        << "        if (!state.memory.write32(state.reg(pes17::ir::Register::ESP), 0x"
        << hexAddress(instruction.nextAddress) << "u)) return false;\n";
    return true;
}

const ir::Block* findBlock(const ir::Function& function, std::uint64_t address) {
    for (const auto& block : function.blocks)
        if (block.start == address) return &block;
    return nullptr;
}

std::set<std::uint64_t> reachableBlocks(
    const ir::Function& function,
    std::uint64_t start,
    std::string& error) {

    std::set<std::uint64_t> reachable;
    std::deque<std::uint64_t> pending{start};

    while (!pending.empty()) {
        const auto address = pending.front();
        pending.pop_front();
        if (!reachable.insert(address).second) continue;

        const auto* block = findBlock(function, address);
        if (!block) {
            error = "Reachable block not found: 0x" + hexAddress(address);
            return {};
        }
        for (const auto successor : block->successors)
            if (!reachable.contains(successor)) pending.push_back(successor);
        if (!block->instructions.empty() && block->instructions.back().opcode == ir::Opcode::BranchIndirect) {
            for (const auto& candidate : function.blocks)
                if (!reachable.contains(candidate.start)) pending.push_back(candidate.start);
        }
    }
    return reachable;
}

bool requireOperands(
    const ir::Instruction& instruction,
    std::size_t count,
    std::string& error) {
    if (instruction.operands.size() < count) {
        error = "Instruction at 0x" + hexAddress(instruction.sourceAddress) +
            " has too few operands";
        return false;
    }
    return true;
}

bool emitInstruction(
    std::ostringstream& out,
    const ir::Block& block,
    const ir::Instruction& instruction,
    const ir::Function& function,
    std::size_t index,
    std::string& error) {

    const auto suffix = hexAddress(instruction.sourceAddress) + "_" + std::to_string(index);
    out << "        // 0x" << hexAddress(instruction.sourceAddress) << " "
        << instruction.originalMnemonic;
    if (!instruction.originalOperands.empty())
        out << " " << instruction.originalOperands;
    out << "\n";

    switch (instruction.opcode) {
        case ir::Opcode::PushFpu: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& src = instruction.operands[0];
            if (src.kind == ir::OperandKind::FpuRegister && instruction.originalMnemonic == "fld") {
                out << "        state.pushFpu(state.fpu(" << static_cast<unsigned>(src.fpuIndex) << "u));\n";
                return true;
            }
            if (src.kind == ir::OperandKind::Memory && instruction.originalMnemonic == "fild" &&
                (src.width == 16 || src.width == 32 || src.width == 64)) {
                const unsigned width = widthOf(src);
                const char* reader = width == 16 ? "read16" : width == 32 ? "read32" : "read64";
                out << "        const auto fpu_int_" << suffix << " = state.memory." << reader
                    << "(" << addressExpr(src.memory) << ");\n"
                    << "        if (!fpu_int_" << suffix << ") return false;\n"
                    << "        state.pushFpu(static_cast<long double>(static_cast<std::int" << width
                    << "_t>(*fpu_int_" << suffix << ")));\n";
                return true;
            }
            if (src.kind == ir::OperandKind::Memory && (src.width == 32 || src.width == 64)) {
                if (src.width == 32) out << "        const auto fpu_load_" << suffix << " = state.memory.read32(" << addressExpr(src.memory) << ");\n"
                    << "        if (!fpu_load_" << suffix << ") return false;\n"
                    << "        state.pushFpu(static_cast<long double>(std::bit_cast<float>(*fpu_load_" << suffix << ")));\n";
                else out << "        const auto fpu_load_" << suffix << " = state.memory.read64(" << addressExpr(src.memory) << ");\n"
                    << "        if (!fpu_load_" << suffix << ") return false;\n"
                    << "        state.pushFpu(static_cast<long double>(std::bit_cast<double>(*fpu_load_" << suffix << ")));\n";
                return true;
            }
            error = "Unsupported FLD/FILD operand form at 0x" + hexAddress(instruction.sourceAddress);
            return false;
        }

        case ir::Opcode::FpuLoadConst: {
            const std::string& mnemonic = instruction.originalMnemonic;
            std::string literal;
            if (mnemonic == "fldz") literal = "0.0L";
            else if (mnemonic == "fld1") literal = "1.0L";
            else if (mnemonic == "fldpi") literal = "3.14159265358979323846264338327950288L";
            else if (mnemonic == "fldl2e") literal = "1.44269504088896340735992468100189214L";
            else if (mnemonic == "fldl2t") literal = "3.32192809488736234787031942948939018L";
            else if (mnemonic == "fldlg2") literal = "0.30102999566398119521373889472449303L";
            else if (mnemonic == "fldln2") literal = "0.69314718055994530941723212145817657L";
            if (literal.empty()) {
                error = "Unsupported x87 constant at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            out << "        state.pushFpu(" << literal << ");\n";
            return true;
        }

        case ir::Opcode::PopFpu: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            const bool shouldPop = instruction.originalMnemonic == "fstp" ||
                instruction.originalMnemonic == "fistp" ||
                instruction.originalMnemonic == "fisttp";
            const bool integerStore = instruction.originalMnemonic.rfind("fist", 0) == 0;
            if (dst.kind == ir::OperandKind::FpuRegister) {
                out << "        state.fpu(" << static_cast<unsigned>(dst.fpuIndex) << "u) = state.fpu(0);\n";
                if (shouldPop) out << "        state.popFpu();\n";
                return true;
            }
            if (dst.kind == ir::OperandKind::Memory && integerStore &&
                (dst.width == 16 || dst.width == 32 || dst.width == 64)) {
                const unsigned width = widthOf(dst);
                const char* writer = width == 16 ? "write16" : width == 32 ? "write32" : "write64";
                out << "        if (!state.memory." << writer << "(" << addressExpr(dst.memory)
                    << ", static_cast<std::uint" << width << "_t>(static_cast<std::int" << width
                    << "_t>(state.fpu(0))))) return false;\n";
                if (shouldPop) out << "        state.popFpu();\n";
                return true;
            }
            if (dst.kind == ir::OperandKind::Memory && (dst.width == 32 || dst.width == 64)) {
                if (dst.width == 32) out << "        const std::uint32_t fpu_store_" << suffix << " = std::bit_cast<std::uint32_t>(static_cast<float>(state.fpu(0)));\n"
                    << "        if (!state.memory.write32(" << addressExpr(dst.memory) << ", fpu_store_" << suffix << ")) return false;\n";
                else out << "        const std::uint64_t fpu_store_" << suffix << " = std::bit_cast<std::uint64_t>(static_cast<double>(state.fpu(0)));\n"
                    << "        if (!state.memory.write64(" << addressExpr(dst.memory) << ", fpu_store_" << suffix << ")) return false;\n";
                if (shouldPop) out << "        state.popFpu();\n";
                return true;
            }
            error = "Unsupported FST/FSTP/FIST destination form at 0x" + hexAddress(instruction.sourceAddress);
            return false;
        }

        case ir::Opcode::AddFpu:
        case ir::Opcode::MulFpu:
        case ir::Opcode::DivFpu:
        case ir::Opcode::SubFpu:
        case ir::Opcode::SubReverseFpu:
        case ir::Opcode::DivReverseFpu: {
            const bool reverse = instruction.opcode == ir::Opcode::SubReverseFpu ||
                instruction.opcode == ir::Opcode::DivReverseFpu;
            const char* operation =
                instruction.opcode == ir::Opcode::AddFpu ? "+" :
                instruction.opcode == ir::Opcode::MulFpu ? "*" :
                instruction.opcode == ir::Opcode::SubFpu ? "-" :
                instruction.opcode == ir::Opcode::SubReverseFpu ? "-" : "/";
            const std::string& mnemonic = instruction.originalMnemonic;
            const bool shouldPop = !mnemonic.empty() && mnemonic.back() == 'p';

            ir::Operand dst;
            ir::Operand src;
            if (instruction.operands.empty()) {
                // Implicit ST(1), ST(0) form of the "p" variants.
                if (!shouldPop) {
                    error = "x87 arithmetic without operands at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                dst.kind = ir::OperandKind::FpuRegister;
                dst.fpuIndex = 1;
                src.kind = ir::OperandKind::FpuRegister;
                src.fpuIndex = 0;
            } else if (instruction.operands.size() == 1) {
                dst.kind = ir::OperandKind::FpuRegister;
                dst.fpuIndex = 0;
                src = instruction.operands[0];
            } else {
                dst = instruction.operands[0];
                src = instruction.operands[1];
            }

            if (dst.kind != ir::OperandKind::FpuRegister || dst.fpuIndex > 7) {
                error = "x87 arithmetic requires an ST(i) destination at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitFpuRead(out, src, "fpu_rhs_" + suffix, error)) return false;

            if (reverse)
                out << "        state.fpu(" << static_cast<unsigned>(dst.fpuIndex) << "u) = fpu_rhs_"
                    << suffix << " " << operation << " state.fpu("
                    << static_cast<unsigned>(dst.fpuIndex) << "u);\n";
            else
                out << "        state.fpu(" << static_cast<unsigned>(dst.fpuIndex) << "u) "
                    << operation << "= fpu_rhs_" << suffix << ";\n";
            if (shouldPop) out << "        state.popFpu();\n";
            return true;
        }

        case ir::Opcode::FpuNegate:
            out << "        state.fpu(0) = -state.fpu(0);\n";
            return true;

        case ir::Opcode::FpuSqrt:
            out << "        state.fpu(0) = std::sqrt(state.fpu(0));\n";
            return true;

        case ir::Opcode::Fcmovu: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            if (dst.kind != ir::OperandKind::FpuRegister || src.kind != ir::OperandKind::FpuRegister || dst.fpuIndex != 0 || src.fpuIndex > 7) {
                error = "FCMOVU requires ST(0), ST(i) operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            out << "        if (state.flags.pf) state.fpu(0) = state.fpu(" << static_cast<unsigned>(src.fpuIndex) << "u);\n";
            return true;
        }

        case ir::Opcode::FpuCompareFlags: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& lhs = instruction.operands[0];
            const auto& rhs = instruction.operands[1];
            if (lhs.kind != ir::OperandKind::FpuRegister || rhs.kind != ir::OperandKind::FpuRegister || lhs.fpuIndex != 0 || rhs.fpuIndex > 7) {
                error = "FCOMI/FUCOMI requires ST(0), ST(i) operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            out << "        const long double fpu_lhs_" << suffix << " = state.fpu(0);\n"
                << "        const long double fpu_rhs_" << suffix << " = state.fpu(" << static_cast<unsigned>(rhs.fpuIndex) << "u);\n"
                << "        state.flags.of = false; state.flags.sf = false;\n"
                << "        if (std::isnan(fpu_lhs_" << suffix << ") || std::isnan(fpu_rhs_" << suffix << ")) { state.flags.zf = true; state.flags.pf = true; state.flags.cf = true; }\n"
                << "        else { state.flags.zf = fpu_lhs_" << suffix << " == fpu_rhs_" << suffix << "; state.flags.pf = false; state.flags.cf = fpu_lhs_" << suffix << " < fpu_rhs_" << suffix << "; }\n";
            return true;
        }

        case ir::Opcode::SetIfEqual: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            if (dst.width != 8) {
                error = "SETE destination must be 8-bit at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const std::string value = "sete_" + suffix;
            out << "        const std::uint8_t " << value << " = state.flags.zf ? 1u : 0u;\n";
            if (dst.kind == ir::OperandKind::Register) {
                if (dst.reg == ir::Register::None || dst.regBitOffset > 8) {
                    error = "Unsupported SETE destination register at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                const std::uint32_t mask = 0xffu << dst.regBitOffset;
                out << "        " << regExpr(dst.reg) << " = (" << regExpr(dst.reg)
                    << " & ~" << immediateExpr(mask) << ") | (static_cast<std::uint32_t>("
                    << value << ") << " << static_cast<unsigned>(dst.regBitOffset) << "u);\n";
                return true;
            }
            if (dst.kind == ir::OperandKind::Memory) {
                out << "        if (!state.memory.write8(" << addressExpr(dst.memory)
                    << ", " << value << ")) return false;\n";
                return true;
            }
            error = "Invalid SETE destination at 0x" + hexAddress(instruction.sourceAddress);
            return false;
        }

        case ir::Opcode::MoveZeroExtend: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            const unsigned sourceWidth = widthOf(src);
            if (dst.kind != ir::OperandKind::Register || dst.width != 32 ||
                (sourceWidth != 8 && sourceWidth != 16)) {
                error = "MOVZX requires a 32-bit register destination and an 8/16-bit source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const std::string value = "movzx_" + suffix;
            if (src.kind == ir::OperandKind::Register) {
                if (src.reg == ir::Register::None || src.regBitOffset > 8) {
                    error = "Unsupported MOVZX source register at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                const std::uint32_t mask = sourceWidth == 8 ? 0xffu : 0xffffu;
                out << "        const std::uint32_t " << value << " = ("
                    << regExpr(src.reg) << " >> " << static_cast<unsigned>(src.regBitOffset)
                    << "u) & " << immediateExpr(mask) << ";\n";
            } else if (src.kind == ir::OperandKind::Memory) {
                const char* reader = sourceWidth == 8 ? "read8" : "read16";
                out << "        const auto " << value << "_read = state.memory." << reader
                    << "(" << addressExpr(src.memory) << ");\n"
                    << "        if (!" << value << "_read) return false;\n"
                    << "        const std::uint32_t " << value << " = static_cast<std::uint32_t>(*"
                    << value << "_read);\n";
            } else {
                error = "Invalid MOVZX source operand at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            return emitWrite(out, dst, value, error);
        }

        case ir::Opcode::MoveSignExtend: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            const unsigned sourceWidth = widthOf(src);
            if (dst.kind != ir::OperandKind::Register || dst.width != 32 ||
                (sourceWidth != 8 && sourceWidth != 16)) {
                error = "MOVSX requires a 32-bit register destination and an 8/16-bit source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, src, "movsx_" + suffix, error)) return false;
            const std::string value = "movsx_wide_" + suffix;
            out << "        const std::uint32_t " << value << " = static_cast<std::uint32_t>("
                << signExtendExpr(sourceWidth, "movsx_" + suffix) << ");\n";
            return emitWrite(out, dst, value, error);
        }

        case ir::Opcode::Move:
        case ir::Opcode::Load:
        case ir::Opcode::Store: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[1], "source_" + suffix, error)) return false;
            return emitWrite(out, instruction.operands[0], "source_" + suffix, error);
        }

        case ir::Opcode::And:
        case ir::Opcode::Or:
        case ir::Opcode::Xor: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const char* operation =
                instruction.opcode == ir::Opcode::And ? "&" :
                instruction.opcode == ir::Opcode::Or ? "|" : "^";
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " " << operation << " rhs_" << suffix << ") & " << maskLiteral(width) << ";\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << signLiteral(width) << ") != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Not: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            out << "        const std::uint32_t value_" << suffix << " = (~lhs_" << suffix
                << ") & " << maskLiteral(width) << ";\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::ShiftRight:
        case ir::Opcode::ShiftLeft: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const bool left = instruction.opcode == ir::Opcode::ShiftLeft;
            const bool arithmetic = !left && instruction.originalMnemonic == "sar";
            const std::string mask = maskLiteral(width);
            out << "        const std::uint32_t count_" << suffix << " = rhs_" << suffix << " & 0x1fu;\n";
            if (left) {
                out << "        const std::uint32_t value_" << suffix << " = count_" << suffix
                    << " == 0 ? lhs_" << suffix << " : ((lhs_" << suffix << " << count_" << suffix
                    << ") & " << mask << ");\n";
            } else if (arithmetic) {
                out << "        const std::uint32_t value_" << suffix << " = count_" << suffix
                    << " == 0 ? lhs_" << suffix << " : (static_cast<std::uint32_t>("
                    << signExtendExpr(width, "lhs_" + suffix) << " >> count_" << suffix
                    << ") & " << mask << ");\n";
            } else {
                out << "        const std::uint32_t value_" << suffix << " = count_" << suffix
                    << " == 0 ? lhs_" << suffix << " : ((lhs_" << suffix << " >> count_"
                    << suffix << ") & " << mask << ");\n";
            }
            out << "        if (count_" << suffix << " != 0) {\n"
                << "            state.flags.cf = count_" << suffix << " < " << width
                << "u ? ((lhs_" << suffix << " >> (" << width << "u - count_" << suffix
                << ")) & 1u) != 0 : false;\n"
                << "            state.flags.zf = value_" << suffix << " == 0;\n"
                << "            state.flags.sf = (value_" << suffix << " & " << signLiteral(width) << ") != 0;\n"
                << "            if (count_" << suffix << " == 1u) state.flags.of = "
                << (left ? "(((value_" + suffix + " & " + signLiteral(width) + ") != 0) != state.flags.cf)"
                        : (arithmetic ? "false" : "(lhs_" + suffix + " & " + signLiteral(width) + ") != 0"))
                << ";\n"
                << "        }\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Address: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (instruction.operands[1].kind != ir::OperandKind::Memory) {
                error = "Address source is not memory at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            return emitWrite(
                out,
                instruction.operands[0],
                "static_cast<std::uint32_t>(" + addressExpr(instruction.operands[1].memory) + ")",
                error);
        }

        case ir::Opcode::Add:
        case ir::Opcode::Subtract:
        case ir::Opcode::Compare: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            const bool add = instruction.opcode == ir::Opcode::Add;
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << (add ? " + " : " - ") << "rhs_" << suffix << ") & " << mask << ";\n";
            if (add) {
                out << "        const std::uint64_t wide_" << suffix
                    << " = static_cast<std::uint64_t>(lhs_" << suffix << ") + rhs_"
                    << suffix << ";\n"
                    << "        state.flags.cf = wide_" << suffix << " > " << mask << ";\n"
                    << "        state.flags.of = ((~(lhs_" << suffix << " ^ rhs_" << suffix
                    << ") & (lhs_" << suffix << " ^ value_" << suffix
                    << ")) & " << sign << ") != 0;\n";
            } else {
                out << "        state.flags.cf = lhs_" << suffix << " < rhs_" << suffix << ";\n"
                    << "        state.flags.of = (((lhs_" << suffix << " ^ rhs_" << suffix
                    << ") & (lhs_" << suffix << " ^ value_" << suffix
                    << ")) & " << sign << ") != 0;\n";
            }
            out << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n";
            if (instruction.opcode != ir::Opcode::Compare)
                return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
            return true;
        }

        case ir::Opcode::Negate: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            out << "        const std::uint32_t value_" << suffix << " = (0u - lhs_" << suffix
                << ") & " << mask << ";\n"
                << "        state.flags.cf = lhs_" << suffix << " != 0;\n"
                << "        state.flags.of = lhs_" << suffix << " == " << sign << ";\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Multiply: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            const bool isSigned = instruction.originalMnemonic == "imul";
            if (instruction.operands.size() == 1) {
                // Full-width MUL/IMUL: EDX:EAX = EAX * r/m32.
                const unsigned width = widthOf(dst);
                if (width != 32) {
                    error = "One-operand MUL/IMUL only supports 32-bit operands at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                if (!emitRead(out, dst, "mul_rhs_" + suffix, error)) return false;
                out << "        const std::uint32_t mul_lhs_" << suffix
                    << " = state.reg(pes17::ir::Register::EAX);\n"
                    << "        const std::uint64_t mul_wide_" << suffix << " = "
                    << (isSigned
                        ? "static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(mul_lhs_" + suffix +
                          ")) * static_cast<std::int64_t>(static_cast<std::int32_t>(mul_rhs_" + suffix + ")))"
                        : "static_cast<std::uint64_t>(mul_lhs_" + suffix + ") * mul_rhs_" + suffix + "u")
                    << ";\n"
                    << "        state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(mul_wide_" << suffix << ");\n"
                    << "        state.reg(pes17::ir::Register::EDX) = static_cast<std::uint32_t>(mul_wide_" << suffix << " >> 32u);\n"
                    << "        state.flags.cf = state.flags.of = static_cast<std::uint32_t>(mul_wide_" << suffix
                    << " >> 32u) != 0;\n";
                return true;
            }
            const auto& srcA = instruction.operands[1];
            const unsigned width = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register || (width != 16 && width != 32)) {
                error = "Two/three-operand IMUL requires a 16/32-bit register destination at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, srcA, "imul_lhs_" + suffix, error)) return false;
            const auto& srcB = instruction.operands.size() >= 3 ? instruction.operands[2] : dst;
            if (!emitRead(out, srcB, "imul_rhs_" + suffix, error)) return false;
            const std::string mask = maskLiteral(width);
            out << "        const std::int64_t imul_wide_" << suffix << " = static_cast<std::int64_t>("
                << signExtendExpr(width, "imul_lhs_" + suffix) << ") * static_cast<std::int64_t>("
                << signExtendExpr(width, "imul_rhs_" + suffix) << ");\n"
                << "        const std::uint32_t value_" << suffix
                << " = static_cast<std::uint32_t>(imul_wide_" << suffix << ") & " << mask << ";\n"
                << "        state.flags.cf = state.flags.of = imul_wide_" << suffix
                << " != static_cast<std::int64_t>(" << signExtendExpr(width, "value_" + suffix) << ");\n";
            return emitWrite(out, dst, "value_" + suffix, error);
        }

        case ir::Opcode::BranchIfAbove:
        case ir::Opcode::BranchIfAboveEqual:
        case ir::Opcode::BranchIfBelow:
        case ir::Opcode::BranchIfBelowEqual:
        case ir::Opcode::BranchIfGreater:
        case ir::Opcode::BranchIfGreaterEqual:
        case ir::Opcode::BranchIfLess:
        case ir::Opcode::BranchIfLessEqual:
        case ir::Opcode::BranchIfOverflow:
        case ir::Opcode::BranchIfNotOverflow:
        case ir::Opcode::BranchIfSign: {
            if (!instruction.hasTarget) {
                error = "Conditional branch without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            std::uint64_t fallthrough = 0;
            for (const auto successor : block.successors)
                if (successor != instruction.target) { fallthrough = successor; break; }
            if (!fallthrough) {
                error = "Conditional branch has no fallthrough at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const char* condition = "false";
            switch (instruction.opcode) {
                case ir::Opcode::BranchIfAbove: condition = "!state.flags.cf && !state.flags.zf"; break;
                case ir::Opcode::BranchIfAboveEqual: condition = "!state.flags.cf"; break;
                case ir::Opcode::BranchIfBelow: condition = "state.flags.cf"; break;
                case ir::Opcode::BranchIfBelowEqual: condition = "state.flags.cf || state.flags.zf"; break;
                case ir::Opcode::BranchIfGreater: condition = "!state.flags.zf && (state.flags.sf == state.flags.of)"; break;
                case ir::Opcode::BranchIfGreaterEqual: condition = "state.flags.sf == state.flags.of"; break;
                case ir::Opcode::BranchIfLess: condition = "state.flags.sf != state.flags.of"; break;
                case ir::Opcode::BranchIfLessEqual: condition = "state.flags.zf || (state.flags.sf != state.flags.of)"; break;
                case ir::Opcode::BranchIfOverflow: condition = "state.flags.of"; break;
                case ir::Opcode::BranchIfNotOverflow: condition = "!state.flags.of"; break;
                case ir::Opcode::BranchIfSign: condition = "state.flags.sf"; break;
                default: break;
            }
            out << "        if (" << condition << ") goto " << blockLabel(instruction.target) << ";\n"
                << "        goto " << blockLabel(fallthrough) << ";\n";
            return true;
        }

        case ir::Opcode::Test: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " & rhs_" << suffix << ") & " << maskLiteral(width) << ";\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << signLiteral(width) << ") != 0;\n";
            return true;
        }

        case ir::Opcode::Increment: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string sign = signLiteral(width);
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " + 1u) & " << maskLiteral(width) << ";\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.of = value_" << suffix << " == " << sign << ";\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::AddWithCarry: {
            if (!requireOperands(instruction, 2, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (width != 32) { error = "ADC currently requires 32-bit operands at 0x" + hexAddress(instruction.sourceAddress); return false; }
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint64_t wide_" << suffix << " = static_cast<std::uint64_t>(lhs_" << suffix << ") + rhs_" << suffix << " + (state.flags.cf ? 1u : 0u);\n"
                << "        const std::uint32_t value_" << suffix << " = static_cast<std::uint32_t>(wide_" << suffix << ");\n"
                << "        const std::int64_t signed_wide_" << suffix << " = static_cast<std::int64_t>(static_cast<std::int32_t>(lhs_" << suffix << ")) + static_cast<std::int64_t>(static_cast<std::int32_t>(rhs_" << suffix << ")) + (state.flags.cf ? 1 : 0);\n"
                << "        state.flags.cf = (wide_" << suffix << " >> 32u) != 0;\n"
                << "        state.flags.of = signed_wide_" << suffix << " > 2147483647LL || signed_wide_" << suffix << " < (-2147483647LL - 1LL);\n"
                << "        state.flags.zf = value_" << suffix << " == 0; state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::BitScanForward: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            if (dst.kind != ir::OperandKind::Register || dst.width != 32 || instruction.operands[1].width != 32) { error = "BSF currently requires 32-bit register destination and source at 0x" + hexAddress(instruction.sourceAddress); return false; }
            if (!emitRead(out, instruction.operands[1], "bsf_src_" + suffix, error)) return false;
            out << "        if (bsf_src_" << suffix << " == 0u) state.flags.zf = true;\n"
                << "        else { state.flags.zf = false; " << regExpr(dst.reg) << " = static_cast<std::uint32_t>(__builtin_ctz(bsf_src_" << suffix << ")); }\n";
            return true;
        }

        case ir::Opcode::BitScanReverse: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            if (dst.kind != ir::OperandKind::Register || dst.width != 32 || src.width != 32) {
                error = "BSR currently requires a 32-bit register destination and source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, src, "bsr_src_" + suffix, error)) return false;
            out << "        if (bsr_src_" << suffix << " == 0u) state.flags.zf = true;\n"
                << "        else { state.flags.zf = false; " << regExpr(dst.reg)
                << " = 31u - static_cast<std::uint32_t>(__builtin_clz(bsr_src_" << suffix << ")); }\n";
            return true;
        }

        case ir::Opcode::ByteSwap: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            if (dst.kind != ir::OperandKind::Register || dst.width != 32) {
                error = "BSWAP currently requires a 32-bit register at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            out << "        " << regExpr(dst.reg) << " = __builtin_bswap32(" << regExpr(dst.reg) << ");\n";
            return true;
        }

        case ir::Opcode::BitTest:
        case ir::Opcode::BitTestComplement:
        case ir::Opcode::BitTestReset:
        case ir::Opcode::BitTestSet: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& base = instruction.operands[0];
            const auto& bit = instruction.operands[1];
            if (base.width != 32 || (base.kind != ir::OperandKind::Register && base.kind != ir::OperandKind::Memory) ||
                (bit.kind != ir::OperandKind::Register && bit.kind != ir::OperandKind::Immediate) ||
                (bit.kind == ir::OperandKind::Register && bit.width != 32)) {
                error = "BT-family currently requires r/m32 and r32/imm8 operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (bit.kind == ir::OperandKind::Immediate)
                out << "        const std::int32_t bt_index_" << suffix << " = static_cast<std::int8_t>(" << immediateExpr(bit.immediate) << ");\n";
            else if (!emitRead(out, bit, "bt_index_" + suffix, error)) return false;
            const bool modifies = instruction.opcode != ir::Opcode::BitTest;
            const char* transform = instruction.opcode == ir::Opcode::BitTestComplement ? "^" :
                instruction.opcode == ir::Opcode::BitTestReset ? "&~" : "|";
            if (base.kind == ir::OperandKind::Register) {
                out << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & 31u);\n"
                    << "        state.flags.cf = (" << regExpr(base.reg) << " & bt_mask_" << suffix << ") != 0;\n";
                if (modifies) out << "        " << regExpr(base.reg) << " = " << regExpr(base.reg) << " " << transform << " bt_mask_" << suffix << ";\n";
            } else {
                out << "        const std::int64_t bt_signed_index_" << suffix << " = static_cast<std::int32_t>(bt_index_" << suffix << ");\n"
                    << "        const std::int64_t bt_word_delta_" << suffix << " = bt_signed_index_" << suffix << " >= 0 ? bt_signed_index_" << suffix << " / 32 : -(((-bt_signed_index_" << suffix << ") + 31) / 32);\n"
                    << "        const std::uint32_t bt_address_" << suffix << " = static_cast<std::uint32_t>(static_cast<std::int64_t>(" << addressExpr(base.memory) << ") + bt_word_delta_" << suffix << " * 4);\n"
                    << "        const auto bt_value_" << suffix << " = state.memory.read32(bt_address_" << suffix << ");\n"
                    << "        if (!bt_value_" << suffix << ") return false;\n"
                    << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & 31u);\n"
                    << "        state.flags.cf = (*bt_value_" << suffix << " & bt_mask_" << suffix << ") != 0;\n";
                if (modifies) out << "        if (!state.memory.write32(bt_address_" << suffix << ", *bt_value_" << suffix << " " << transform << " bt_mask_" << suffix << ")) return false;\n";
            }
            return true;
        }

        case ir::Opcode::ConvertByteToWord:
            out << "        { const std::uint32_t eax_ = " << regExpr(ir::Register::EAX)
                << "; const std::uint32_t ax_ = static_cast<std::uint16_t>(static_cast<std::int16_t>(static_cast<std::int8_t>(eax_ & 0xffu))); "
                << regExpr(ir::Register::EAX) << " = (eax_ & 0xffff0000u) | ax_; }\n";
            return true;

        case ir::Opcode::ClearCarry:
            out << "        state.flags.cf = false;\n";
            return true;

        case ir::Opcode::ClearDirection:
            out << "        state.flags.df = false;\n";
            return true;

        case ir::Opcode::SubtractWithBorrow: {
            if (!requireOperands(instruction, 2, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (width != 32) { error = "SBB currently requires 32-bit operands at 0x" + hexAddress(instruction.sourceAddress); return false; }
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint64_t wide_" << suffix << " = static_cast<std::uint64_t>(lhs_" << suffix << ") - rhs_" << suffix << " - (state.flags.cf ? 1u : 0u);\n"
                << "        const std::uint32_t value_" << suffix << " = static_cast<std::uint32_t>(wide_" << suffix << ");\n"
                << "        state.flags.cf = (wide_" << suffix << " >> 32u) != 0;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n"
                << "        state.flags.of = (((lhs_" << suffix << " ^ rhs_" << suffix
                << ") & (lhs_" << suffix << " ^ value_" << suffix << ")) & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Exchange: {
            ir::Operand first;
            ir::Operand second;
            if (instruction.operands.empty()) {
                first.kind = ir::OperandKind::FpuRegister; first.fpuIndex = 0;
                second.kind = ir::OperandKind::FpuRegister; second.fpuIndex = 1;
            } else if (instruction.operands.size() == 1) {
                first.kind = ir::OperandKind::FpuRegister; first.fpuIndex = 0;
                second = instruction.operands[0];
            } else {
                first = instruction.operands[0];
                second = instruction.operands[1];
            }
            if (first.kind == ir::OperandKind::FpuRegister || second.kind == ir::OperandKind::FpuRegister) {
                if (first.kind != ir::OperandKind::FpuRegister || second.kind != ir::OperandKind::FpuRegister) {
                    error = "FXCH requires two x87 registers at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                out << "        std::swap(state.fpu(" << static_cast<unsigned>(first.fpuIndex)
                    << "u), state.fpu(" << static_cast<unsigned>(second.fpuIndex) << "u));\n";
                return true;
            }
            if (!emitRead(out, first, "val1_" + suffix, error)) return false;
            if (!emitRead(out, second, "val2_" + suffix, error)) return false;
            if (!emitWrite(out, first, "val2_" + suffix, error)) return false;
            return emitWrite(out, second, "val1_" + suffix, error);
        }

        case ir::Opcode::PushFlags: {
            out << "        state.reg(pes17::ir::Register::ESP) -= 4u;\n"
                << "        const std::uint32_t eflags_" << suffix << " = (state.flags.cf ? 1u : 0u) | (state.flags.pf ? 4u : 0u) | (state.flags.zf ? 64u : 0u) | (state.flags.sf ? 128u : 0u) | (state.flags.of ? 2048u : 0u) | (state.flags.df ? 1024u : 0u) | 2u;\n"
                << "        if (!state.memory.write32(state.reg(pes17::ir::Register::ESP), eflags_" << suffix << ")) return false;\n";
            return true;
        }

        case ir::Opcode::PopFlags: {
            out << "        const auto eflags_" << suffix << "_read = state.memory.read32(state.reg(pes17::ir::Register::ESP));\n"
                << "        if (!eflags_" << suffix << "_read) return false;\n"
                << "        const std::uint32_t eflags_" << suffix << " = *eflags_" << suffix << "_read;\n"
                << "        state.flags.cf = (eflags_" << suffix << " & 1u) != 0;\n"
                << "        state.flags.pf = (eflags_" << suffix << " & 4u) != 0;\n"
                << "        state.flags.zf = (eflags_" << suffix << " & 64u) != 0;\n"
                << "        state.flags.sf = (eflags_" << suffix << " & 128u) != 0;\n"
                << "        state.flags.df = (eflags_" << suffix << " & 1024u) != 0;\n"
                << "        state.flags.of = (eflags_" << suffix << " & 2048u) != 0;\n"
                << "        state.reg(pes17::ir::Register::ESP) += 4u;\n";
            return true;
        }

        case ir::Opcode::Leave: {
            out << "        state.reg(pes17::ir::Register::ESP) = state.reg(pes17::ir::Register::EBP);\n"
                << "        const auto leave_" << suffix << " = state.memory.read32(state.reg(pes17::ir::Register::ESP));\n"
                << "        if (!leave_" << suffix << ") return false;\n"
                << "        state.reg(pes17::ir::Register::EBP) = *leave_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::ESP) += 4u;\n";
            return true;
        }

        case ir::Opcode::MoveAligned: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            const unsigned width = dst.width ? static_cast<unsigned>(dst.width) : static_cast<unsigned>(src.width);
            if (width != 32 && width != 128) {
                error = "MOVAPS/MOVSS requires 32 or 128-bit operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const unsigned lanes = width / 32;
            const bool dstXmm = dst.kind == ir::OperandKind::Register && ir::isXmmRegister(dst.reg);
            const bool srcXmm = src.kind == ir::OperandKind::Register && ir::isXmmRegister(src.reg);

            if (dst.kind == ir::OperandKind::Register && !dstXmm) {
                error = "Vector move destination is not an XMM register at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (src.kind == ir::OperandKind::Register && !srcXmm) {
                error = "Vector move source is not an XMM register at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }

            if (dstXmm && srcXmm) {
                for (unsigned lane = 0; lane < lanes; ++lane)
                    out << "        " << xmmExpr(dst.reg) << "[" << lane << "] = "
                        << xmmExpr(src.reg) << "[" << lane << "];\n";
                return true;
            }
            if (dstXmm && src.kind == ir::OperandKind::Memory) {
                for (unsigned lane = 0; lane < lanes; ++lane) {
                    out << "        const auto xmm_load_" << suffix << "_" << lane
                        << " = state.memory.read32(" << addressExpr(src.memory) << " + "
                        << (lane * 4) << "u);\n"
                        << "        if (!xmm_load_" << suffix << "_" << lane << ") return false;\n";
                }
                for (unsigned lane = 0; lane < lanes; ++lane)
                    out << "        " << xmmExpr(dst.reg) << "[" << lane << "] = *xmm_load_"
                        << suffix << "_" << lane << ";\n";
                return true;
            }
            if (dst.kind == ir::OperandKind::Memory && srcXmm) {
                for (unsigned lane = 0; lane < lanes; ++lane)
                    out << "        if (!state.memory.write32(" << addressExpr(dst.memory) << " + "
                        << (lane * 4) << "u, " << xmmExpr(src.reg) << "[" << lane
                        << "])) return false;\n";
                return true;
            }
            error = "Unsupported vector move operands at 0x" + hexAddress(instruction.sourceAddress);
            return false;
        }

        case ir::Opcode::BranchIndirect: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "jmp_target_" + suffix, error)) return false;
            out << "        switch (jmp_target_" << suffix << ") {\n";
            std::set<std::uint64_t> targets;
            for (const auto& candidate : function.blocks) targets.insert(candidate.start);
            for (const auto target : targets)
                out << "            case " << immediateExpr(static_cast<std::int64_t>(target))
                    << ": goto " << blockLabel(target) << ";\n";
            out << "            default: return false;\n"
                << "        }\n";
            return true;
        }

        case ir::Opcode::Branch:
            if (!instruction.hasTarget) {
                error = "Direct branch without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            out << "        goto " << blockLabel(instruction.target) << ";\n";
            return true;

        case ir::Opcode::BranchIfEqual:
        case ir::Opcode::BranchIfNotEqual: {
            if (!instruction.hasTarget) {
                error = "Conditional branch without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            std::uint64_t fallthrough = 0;
            for (const auto successor : block.successors)
                if (successor != instruction.target) { fallthrough = successor; break; }
            if (!fallthrough) {
                error = "Conditional branch has no fallthrough at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const char* condition = instruction.opcode == ir::Opcode::BranchIfEqual
                ? "state.flags.zf" : "!state.flags.zf";
            out << "        if (" << condition << ") goto " << blockLabel(instruction.target) << ";\n"
                << "        goto " << blockLabel(fallthrough) << ";\n";
            return true;
        }

        case ir::Opcode::Push: {
            if (!requireOperands(instruction, 1, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (!emitRead(out, instruction.operands[0], "push_" + suffix, error)) return false;
            if (width == 16) {
                out << "        state.reg(pes17::ir::Register::ESP) -= 2u;\n"
                    << "        if (!state.memory.write16(state.reg(pes17::ir::Register::ESP), static_cast<std::uint16_t>(push_"
                    << suffix << "))) return false;\n";
            } else {
                out << "        state.reg(pes17::ir::Register::ESP) -= 4u;\n"
                    << "        if (!state.memory.write32(state.reg(pes17::ir::Register::ESP), push_"
                    << suffix << ")) return false;\n";
            }
            return true;
        }

        case ir::Opcode::Pop: {
            if (!requireOperands(instruction, 1, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (width == 16) {
                out << "        const auto pop_" << suffix
                    << " = state.memory.read16(state.reg(pes17::ir::Register::ESP));\n"
                    << "        if (!pop_" << suffix << ") return false;\n";
                if (!emitWrite(out, instruction.operands[0], "*pop_" + suffix, error)) return false;
                out << "        state.reg(pes17::ir::Register::ESP) += 2u;\n";
            } else {
                out << "        const auto pop_" << suffix
                    << " = state.memory.read32(state.reg(pes17::ir::Register::ESP));\n"
                    << "        if (!pop_" << suffix << ") return false;\n";
                if (!emitWrite(out, instruction.operands[0], "*pop_" + suffix, error)) return false;
                out << "        state.reg(pes17::ir::Register::ESP) += 4u;\n";
            }
            return true;
        }

        case ir::Opcode::Return: {
            out << "        const auto retaddr_" << suffix
                << " = state.memory.read32(state.reg(pes17::ir::Register::ESP));\n"
                << "        if (!retaddr_" << suffix << ") return false;\n"
                << "        state.reg(pes17::ir::Register::ESP) += 4u;\n";
            if (!instruction.operands.empty() &&
                instruction.operands[0].kind == ir::OperandKind::Immediate) {
                out << "        state.reg(pes17::ir::Register::ESP) += "
                    << immediateExpr(instruction.operands[0].immediate & 0xffff) << ";\n";
            }
            out << "        return true;\n";
            return true;
        }

        case ir::Opcode::CallDirect: {
            if (!instruction.hasTarget) {
                error = "CALL without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitPushReturnAddress(out, instruction, error)) return false;
            out << "        if (!pes17::execution::DispatchCall(state, "
                << immediateExpr(static_cast<std::int64_t>(instruction.target))
                << ")) return false;\n";
            return true;
        }

        case ir::Opcode::CallIndirect: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "call_target_" + suffix, error)) return false;
            if (!emitPushReturnAddress(out, instruction, error)) return false;
            out << "        if (!pes17::execution::DispatchCall(state, call_target_"
                << suffix << ")) return false;\n";
            return true;
        }

        case ir::Opcode::Unsupported:
        default:
            error = "Unsupported opcode " + std::string(ir::opcodeName(instruction.opcode)) +
                " at 0x" + hexAddress(instruction.sourceAddress);
            return false;
    }
}

}  // namespace

GeneratedCode CppGenerator::generate(
    const ir::Function& function,
    const std::string& functionName,
    std::uint64_t startAddress) const {

    GeneratedCode result;
    if (function.blocks.empty()) {
        result.error = "Function has no IR blocks";
        return result;
    }

    const auto entry = startAddress ? startAddress : function.entry;
    auto reachable = reachableBlocks(function, entry, result.error);
    if (reachable.empty()) return result;

    std::ostringstream out;
    out << "#include <cstdint>\n"
        << "#include <cmath>\n"
        << "#include <bit>\n"
        << "#include <utility>\n"
        << "#include \"runtime/execution/machine_state.h\"\n"
        << "#include \"runtime/execution/function_registry.h\"\n"
        << "#include \"runtime/win32/win32_bridge.h\"\n\n"
        << "bool " << functionName
        << "(pes17::execution::MachineState& state) {\n"
        << "    goto " << blockLabel(entry) << ";\n\n";

    for (const auto& block : function.blocks) {
        if (!reachable.contains(block.start)) continue;
        out << blockLabel(block.start) << ": {\n";
        for (std::size_t i = 0; i < block.instructions.size(); ++i) {
            if (!emitInstruction(out, block, block.instructions[i], function, i, result.error))
                return result;
        }
        const auto& last = block.instructions.back();
        const bool terminates = last.opcode == ir::Opcode::Branch ||
            last.opcode == ir::Opcode::BranchIndirect ||
            last.opcode == ir::Opcode::BranchIfEqual ||
            last.opcode == ir::Opcode::BranchIfNotEqual ||
            last.opcode == ir::Opcode::BranchIfAbove ||
            last.opcode == ir::Opcode::BranchIfAboveEqual ||
            last.opcode == ir::Opcode::BranchIfBelow ||
            last.opcode == ir::Opcode::BranchIfBelowEqual ||
            last.opcode == ir::Opcode::BranchIfGreater ||
            last.opcode == ir::Opcode::BranchIfGreaterEqual ||
            last.opcode == ir::Opcode::BranchIfLess ||
            last.opcode == ir::Opcode::BranchIfLessEqual ||
            last.opcode == ir::Opcode::BranchIfOverflow ||
            last.opcode == ir::Opcode::BranchIfNotOverflow ||
            last.opcode == ir::Opcode::BranchIfSign ||
            last.opcode == ir::Opcode::Return ||
            last.opcode == ir::Opcode::CallDirect ||
            last.opcode == ir::Opcode::CallIndirect;

        if (!terminates) {
            if (block.successors.size() != 1) {
                result.error = "Block 0x" + hexAddress(block.start) +
                    " has no explicit terminator and not exactly one successor";
                return result;
            }
            out << "        goto " << blockLabel(block.successors.front()) << ";\n";
        }
        out << "    }\n\n";
    }

    out << "    return false;\n}\n\n"
        << "namespace {\n"
        << "const bool pes17_registered_" << functionName << " =\n"
        << "    pes17::execution::RegisterRecompiledFunction(0x"
        << hexAddress(entry) << "u, &" << functionName << ");\n"
        << "} // namespace\n";

    result.success = true;
    result.source = out.str();
    return result;
}

}  // namespace pes17::codegen
