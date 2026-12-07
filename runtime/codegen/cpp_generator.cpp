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
        case R::XMM0: return "state.xmm(0u)[0]";
        case R::XMM1: return "state.xmm(1u)[0]";
        case R::XMM2: return "state.xmm(2u)[0]";
        case R::XMM3: return "state.xmm(3u)[0]";
        case R::XMM4: return "state.xmm(4u)[0]";
        case R::XMM5: return "state.xmm(5u)[0]";
        case R::XMM6: return "state.xmm(6u)[0]";
        case R::XMM7: return "state.xmm(7u)[0]";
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
                << "        const long double " << variable << " = static_cast<long double>(pes17::bit_cast<float>(*"
                << variable << "_bits));\n";
        } else {
            out << "        const auto " << variable << "_bits = state.memory.read64("
                << addressExpr(operand.memory) << ");\n"
                << "        if (!" << variable << "_bits) return false;\n"
                << "        const long double " << variable << " = static_cast<long double>(pes17::bit_cast<double>(*"
                << variable << "_bits));\n";
        }
        return true;
    }
    error = "Unsupported x87 memory operand";
    return false;
}

bool emitFpuReadInteger(
    std::ostringstream& out,
    const ir::Operand& operand,
    const std::string& variable,
    std::string& error) {

    const unsigned width = widthOf(operand);
    if (operand.kind != ir::OperandKind::Memory ||
        (width != 16 && width != 32 && width != 64)) {
        error = "Unsupported integer x87 memory operand";
        return false;
    }
    const char* reader = width == 16 ? "read16" : width == 32 ? "read32" : "read64";
    out << "        const auto " << variable << "_bits = state.memory." << reader
        << "(" << addressExpr(operand.memory) << ");\n"
        << "        if (!" << variable << "_bits) return false;\n"
        << "        const long double " << variable << " = static_cast<long double>(static_cast<std::int"
        << width << "_t>(*" << variable << "_bits));\n";
    return true;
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

bool emitSetByte(
    std::ostringstream& out,
    const ir::Instruction& instruction,
    const std::string& condition,
    const std::string& suffix,
    std::string& error) {

    if (!requireOperands(instruction, 1, error)) return false;
    const auto& dst = instruction.operands[0];
    if (dst.width != 8) {
        error = "SETcc destination must be 8-bit at 0x" + hexAddress(instruction.sourceAddress);
        return false;
    }
    const std::string value = "setcc_" + suffix;
    out << "        const std::uint8_t " << value << " = (" << condition << ") ? 1u : 0u;\n";
    if (dst.kind == ir::OperandKind::Register) {
        if (dst.reg == ir::Register::None || dst.regBitOffset > 8) {
            error = "Unsupported SETcc destination register at 0x" + hexAddress(instruction.sourceAddress);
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
    error = "Invalid SETcc destination at 0x" + hexAddress(instruction.sourceAddress);
    return false;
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
                    << "        state.pushFpu(static_cast<long double>(pes17::bit_cast<float>(*fpu_load_" << suffix << ")));\n";
                else out << "        const auto fpu_load_" << suffix << " = state.memory.read64(" << addressExpr(src.memory) << ");\n"
                    << "        if (!fpu_load_" << suffix << ") return false;\n"
                    << "        state.pushFpu(static_cast<long double>(pes17::bit_cast<double>(*fpu_load_" << suffix << ")));\n";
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
                if (dst.width == 32) out << "        const std::uint32_t fpu_store_" << suffix << " = pes17::bit_cast<std::uint32_t>(static_cast<float>(state.fpu(0)));\n"
                    << "        if (!state.memory.write32(" << addressExpr(dst.memory) << ", fpu_store_" << suffix << ")) return false;\n";
                else out << "        const std::uint64_t fpu_store_" << suffix << " = pes17::bit_cast<std::uint64_t>(static_cast<double>(state.fpu(0)));\n"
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
            const bool integerSource = mnemonic.rfind("fi", 0) == 0 &&
                src.kind == ir::OperandKind::Memory;
            if (integerSource
                    ? !emitFpuReadInteger(out, src, "fpu_rhs_" + suffix, error)
                    : !emitFpuRead(out, src, "fpu_rhs_" + suffix, error)) return false;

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

        case ir::Opcode::FpuAbs:
            out << "        state.fpu(0) = std::fabs(state.fpu(0));\n";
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

        case ir::Opcode::SetIfEqual:
            return emitSetByte(out, instruction, "state.flags.zf", suffix, error);

        case ir::Opcode::SetCondition: {
            const std::string& m = instruction.originalMnemonic;
            std::string condition;
            if (m == "seto") condition = "state.flags.of";
            else if (m == "setno") condition = "!state.flags.of";
            else if (m == "setb" || m == "setc" || m == "setnae") condition = "state.flags.cf";
            else if (m == "setae" || m == "setnb" || m == "setnc") condition = "!state.flags.cf";
            else if (m == "sete" || m == "setz") condition = "state.flags.zf";
            else if (m == "setne" || m == "setnz") condition = "!state.flags.zf";
            else if (m == "setbe" || m == "setna") condition = "state.flags.cf || state.flags.zf";
            else if (m == "seta" || m == "setnbe") condition = "!state.flags.cf && !state.flags.zf";
            else if (m == "sets") condition = "state.flags.sf";
            else if (m == "setns") condition = "!state.flags.sf";
            else if (m == "setp" || m == "setpe") condition = "state.flags.pf";
            else if (m == "setnp" || m == "setpo") condition = "!state.flags.pf";
            else if (m == "setl" || m == "setnge") condition = "state.flags.sf != state.flags.of";
            else if (m == "setge" || m == "setnl") condition = "state.flags.sf == state.flags.of";
            else if (m == "setle" || m == "setng") condition = "state.flags.zf || (state.flags.sf != state.flags.of)";
            else if (m == "setg" || m == "setnle") condition = "!state.flags.zf && (state.flags.sf == state.flags.of)";
            if (condition.empty()) {
                error = "Unsupported SETcc condition '" + m + "' at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            return emitSetByte(out, instruction, condition, suffix, error);
        }

        case ir::Opcode::MoveZeroExtend: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            const unsigned sourceWidth = widthOf(src);
            const unsigned dstWidth = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register ||
                (dstWidth != 16 && dstWidth != 32) ||
                (sourceWidth != 8 && sourceWidth != 16) ||
                sourceWidth > dstWidth) {
                error = "MOVZX requires a 16/32-bit register destination and a narrower 8/16-bit source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (sourceWidth == dstWidth) {
                // Capstone accepts the redundant 66-prefixed form (movzx ax, r/m16).
                if (!emitRead(out, src, "movzx_" + suffix, error)) return false;
                return emitWrite(out, dst, "movzx_" + suffix, error);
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
            const unsigned dstWidth = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register ||
                (dstWidth != 16 && dstWidth != 32) ||
                (sourceWidth != 8 && sourceWidth != 16) ||
                sourceWidth > dstWidth) {
                error = "MOVSX requires a 16/32-bit register destination and a narrower 8/16-bit source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (sourceWidth == dstWidth) {
                if (!emitRead(out, src, "movsx_" + suffix, error)) return false;
                return emitWrite(out, dst, "movsx_" + suffix, error);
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
                << "        state.flags.sf = (value_" << suffix << " & " << signLiteral(width) << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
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
            out << "        state.flags.af = ((lhs_" << suffix << " ^ rhs_" << suffix
                << " ^ value_" << suffix << ") & 0x10u) != 0;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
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
                << "        state.flags.af = (lhs_" << suffix << " & 0x0fu) != 0u;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Multiply: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            const bool isSigned = instruction.originalMnemonic == "imul";
            if (instruction.operands.size() == 1) {
                const unsigned width = widthOf(dst);
                if (!emitRead(out, dst, "mul_rhs_" + suffix, error)) return false;

                if (width == 8) {
                    // MUL/IMUL r/m8: AX = AL * r/m8.
                    out << "        const std::uint8_t mul_lhs8_" << suffix
                        << " = static_cast<std::uint8_t>(state.reg(pes17::ir::Register::EAX));\n"
                        << "        const std::uint16_t mul_wide8_" << suffix << " = "
                        << (isSigned
                            ? "static_cast<std::uint16_t>(static_cast<std::int16_t>(static_cast<std::int8_t>(mul_lhs8_" + suffix +
                              ")) * static_cast<std::int16_t>(static_cast<std::int8_t>(mul_rhs_" + suffix + ")))"
                            : "static_cast<std::uint16_t>(mul_lhs8_" + suffix + ") * static_cast<std::uint16_t>(mul_rhs_" + suffix + ")")
                        << ";\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u) | mul_wide8_" << suffix << ";\n"
                        << "        state.flags.cf = state.flags.of = "
                        << (isSigned
                            ? "(static_cast<std::int8_t>(mul_wide8_" + suffix + " >> 8u) != static_cast<std::int8_t>(mul_wide8_" + suffix + " >> 7u))"
                            : "(mul_wide8_" + suffix + " >> 8u) != 0u")
                        << ";\n";
                    return true;
                }

                if (width == 16) {
                    // MUL/IMUL r/m16: DX:AX = AX * r/m16.
                    out << "        const std::uint16_t mul_lhs16_" << suffix
                        << " = static_cast<std::uint16_t>(state.reg(pes17::ir::Register::EAX));\n"
                        << "        const std::uint32_t mul_wide16_" << suffix << " = "
                        << (isSigned
                            ? "static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(mul_lhs16_" + suffix +
                              ")) * static_cast<std::int32_t>(static_cast<std::int16_t>(mul_rhs_" + suffix + ")))"
                            : "static_cast<std::uint32_t>(mul_lhs16_" + suffix + ") * static_cast<std::uint32_t>(mul_rhs_" + suffix + ")")
                        << ";\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u) | (mul_wide16_" << suffix << " & 0xffffu);\n"
                        << "        state.reg(pes17::ir::Register::EDX) = (state.reg(pes17::ir::Register::EDX) & 0xffff0000u) | ((mul_wide16_" << suffix << " >> 16u) & 0xffffu);\n"
                        << "        state.flags.cf = state.flags.of = "
                        << (isSigned
                            ? "(((mul_wide16_" + suffix + " >> 16u) & 0xffffu) != ((mul_wide16_" + suffix + " & 0x8000u) ? 0xffffu : 0u))"
                            : "(((mul_wide16_" + suffix + " >> 16u) & 0xffffu) != 0u)")
                        << ";\n";
                    return true;
                }

                if (width != 32) {
                    error = "One-operand MUL/IMUL only supports 8/16/32-bit operands at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                out << "        const std::uint32_t mul_lhs_" << suffix
                    << " = state.reg(pes17::ir::Register::EAX);\n"
                    << "        const std::uint64_t mul_wide_" << suffix << " = "
                    << (isSigned
                        ? "static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(mul_lhs_" + suffix +
                          ")) * static_cast<std::int64_t>(static_cast<std::int32_t>(mul_rhs_" + suffix + ")))"
                        : "static_cast<std::uint64_t>(mul_lhs_" + suffix + ") * mul_rhs_" + suffix)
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
        case ir::Opcode::BranchIfSign:
        case ir::Opcode::BranchIfNotSign:
        case ir::Opcode::BranchIfParity:
        case ir::Opcode::BranchIfNotParity: {
            if (!instruction.hasTarget) {
                error = "Conditional branch without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            std::uint64_t fallthrough = 0;
            for (const auto successor : block.successors)
                if (successor != instruction.target) { fallthrough = successor; break; }
            if (!fallthrough) {
                // Sem fallthrough explicito: assume o alvo como destino alternativo.
                fallthrough = instruction.target;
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
                case ir::Opcode::BranchIfNotSign: condition = "!state.flags.sf"; break;
                case ir::Opcode::BranchIfParity: condition = "state.flags.pf"; break;
                case ir::Opcode::BranchIfNotParity: condition = "!state.flags.pf"; break;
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
            out                 << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " & rhs_" << suffix << ") & " << maskLiteral(width) << ";\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << signLiteral(width) << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return true;
        }

        case ir::Opcode::Increment: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string sign = signLiteral(width);
            out                 << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " + 1u) & " << maskLiteral(width) << ";\n"
                << "        state.flags.af = (lhs_" << suffix << " & 0x0fu) == 0x0fu;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.of = value_" << suffix << " == " << sign << ";\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::AddWithCarry: {
            if (!requireOperands(instruction, 2, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint32_t carry_" << suffix << " = state.flags.cf ? 1u : 0u;\n"
                << "        const std::uint64_t wide_" << suffix << " = static_cast<std::uint64_t>(lhs_" << suffix << ") + rhs_" << suffix << " + carry_" << suffix << ";\n"
                << "        const std::uint32_t value_" << suffix << " = static_cast<std::uint32_t>(wide_" << suffix << ") & " << mask << ";\n"
                << "        state.flags.cf = wide_" << suffix << " > " << mask << ";\n"
                << "        state.flags.of = ((~(lhs_" << suffix << " ^ rhs_" << suffix
                << ") & (lhs_" << suffix << " ^ value_" << suffix << ")) & " << sign << ") != 0;\n"
                << "        state.flags.af = ((lhs_" << suffix << " & 0x0fu) + (rhs_" << suffix << " & 0x0fu) + carry_" << suffix << ") > 0x0fu;\n"
                << "        state.flags.zf = value_" << suffix << " == 0; state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::BitScanForward: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const unsigned width = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register ||
                (width != 16 && width != 32) ||
                widthOf(instruction.operands[1]) != width) {
                error = "BSF requires matching 16/32-bit register destination and source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, instruction.operands[1], "bsf_src_" + suffix, error)) return false;
            out << "        if (bsf_src_" << suffix << " == 0u) state.flags.zf = true;\n"
                << "        else {\n"
                << "            state.flags.zf = false;\n";
            if (!emitWrite(out, dst,
                    "static_cast<std::uint32_t>(__builtin_ctz(bsf_src_" + suffix + "))", error)) return false;
            out << "        }\n";
            return true;
        }

        case ir::Opcode::BitScanReverse: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            const unsigned width = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register ||
                (width != 16 && width != 32) || widthOf(src) != width) {
                error = "BSR requires matching 16/32-bit register destination and source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, src, "bsr_src_" + suffix, error)) return false;
            out << "        if (bsr_src_" << suffix << " == 0u) state.flags.zf = true;\n"
                << "        else {\n"
                << "            state.flags.zf = false;\n";
            if (!emitWrite(out, dst,
                    "31u - static_cast<std::uint32_t>(__builtin_clz(bsr_src_" + suffix + "))", error)) return false;
            out << "        }\n";
            return true;
        }

        case ir::Opcode::ByteSwap: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            const unsigned width = widthOf(dst);
            if (dst.kind != ir::OperandKind::Register || (width != 16 && width != 32)) {
                error = "BSWAP currently requires a 16/32-bit register at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, dst, "bswap_src_" + suffix, error)) return false;
            const std::string value = "bswap_value_" + suffix;
            if (width == 16)
                out << "        const std::uint32_t " << value << " = static_cast<std::uint32_t>(__builtin_bswap16(static_cast<std::uint16_t>(bswap_src_" << suffix << ")));\n";
            else
                out << "        const std::uint32_t " << value << " = __builtin_bswap32(bswap_src_" << suffix << ");\n";
            return emitWrite(out, dst, value, error);
        }

        case ir::Opcode::BitTest:
        case ir::Opcode::BitTestComplement:
        case ir::Opcode::BitTestReset:
        case ir::Opcode::BitTestSet: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& base = instruction.operands[0];
            const auto& bit = instruction.operands[1];
            const unsigned width = widthOf(base);
            if ((width != 16 && width != 32) || (base.kind != ir::OperandKind::Register && base.kind != ir::OperandKind::Memory) ||
                (bit.kind != ir::OperandKind::Register && bit.kind != ir::OperandKind::Immediate) ||
                (bit.kind == ir::OperandKind::Register && widthOf(bit) != width)) {
                error = "BT-family requires r/m16/r/m32 and r16/r32/imm8 operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (bit.kind == ir::OperandKind::Immediate)
                out << "        const std::int32_t bt_index_" << suffix << " = static_cast<std::int8_t>(" << immediateExpr(bit.immediate) << ");\n";
            else if (!emitRead(out, bit, "bt_index_" + suffix, error)) return false;
            const bool modifies = instruction.opcode != ir::Opcode::BitTest;
            const char* transform = instruction.opcode == ir::Opcode::BitTestComplement ? "^" :
                instruction.opcode == ir::Opcode::BitTestReset ? "&~" : "|";
            if (base.kind == ir::OperandKind::Register) {
                if (!emitRead(out, base, "bt_value_" + suffix, error)) return false;
                out << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & " << (width - 1) << "u);\n"
                    << "        state.flags.cf = (bt_value_" << suffix << " & bt_mask_" << suffix << ") != 0;\n";
                if (modifies)
                    return emitWrite(out, base,
                        "(bt_value_" + suffix + " " + std::string(transform) + " bt_mask_" + suffix + ")", error);
            } else {
                const unsigned wordBytes = width / 8;
                const char* reader = width == 16 ? "read16" : "read32";
                const char* writer = width == 16 ? "write16" : "write32";
                out << "        const std::int64_t bt_signed_index_" << suffix << " = static_cast<std::int32_t>(bt_index_" << suffix << ");\n"
                    << "        const std::int64_t bt_word_delta_" << suffix << " = bt_signed_index_" << suffix << " >= 0 ? bt_signed_index_" << suffix << " / " << width << " : -(((-bt_signed_index_" << suffix << ") + " << (width - 1) << ") / " << width << ");\n"
                    << "        const std::uint32_t bt_address_" << suffix << " = static_cast<std::uint32_t>(static_cast<std::int64_t>(" << addressExpr(base.memory) << ") + bt_word_delta_" << suffix << " * " << wordBytes << ");\n"
                    << "        const auto bt_value_" << suffix << " = state.memory." << reader << "(bt_address_" << suffix << ");\n"
                    << "        if (!bt_value_" << suffix << ") return false;\n"
                    << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & " << (width - 1) << "u);\n"
                    << "        state.flags.cf = (*bt_value_" << suffix << " & bt_mask_" << suffix << ") != 0;\n";
                if (modifies)
                    out << "        if (!state.memory." << writer << "(bt_address_" << suffix
                        << ", static_cast<std::uint" << width << "_t>(*bt_value_" << suffix
                        << " " << transform << " bt_mask_" << suffix << "))) return false;\n";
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
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint32_t borrow_" << suffix << " = state.flags.cf ? 1u : 0u;\n"
                << "        const std::int64_t wide_" << suffix << " = static_cast<std::int64_t>(lhs_" << suffix
                << ") - static_cast<std::int64_t>(rhs_" << suffix << ") - static_cast<std::int64_t>(borrow_" << suffix << ");\n"
                << "        const std::uint32_t value_" << suffix << " = static_cast<std::uint32_t>(wide_" << suffix << ") & " << mask << ";\n"
                << "        state.flags.cf = wide_" << suffix << " < 0;\n"
                << "        state.flags.af = (lhs_" << suffix << " & 0x0fu) < ((rhs_" << suffix << " & 0x0fu) + borrow_" << suffix << ");\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.of = (((lhs_" << suffix << " ^ rhs_" << suffix
                << ") & (lhs_" << suffix << " ^ value_" << suffix << ")) & " << sign << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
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
                << "        const std::uint32_t eflags_" << suffix << " = (state.flags.cf ? 1u : 0u) | (state.flags.af ? 16u : 0u) | (state.flags.pf ? 4u : 0u) | (state.flags.zf ? 64u : 0u) | (state.flags.sf ? 128u : 0u) | (state.flags.of ? 2048u : 0u) | (state.flags.df ? 1024u : 0u) | 2u;\n"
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
                << "        state.flags.af = (eflags_" << suffix << " & 16u) != 0;\n"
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
            if (width != 32 && width != 64 && width != 128) {
                error = "MOVAPS/MOVSS/MOVSD requires 32, 64 or 128-bit operands at 0x" + hexAddress(instruction.sourceAddress);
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
                // Sem fallthrough explicito: assume o alvo como destino alternativo.
                fallthrough = instruction.target;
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

        case ir::Opcode::Decrement: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " - 1u) & " << mask << ";\n"
                << "        state.flags.af = (lhs_" << suffix << " & 0x0fu) == 0u;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.of = value_" << suffix << " == " << sign << ";\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::SetCarry:
            out << "        state.flags.cf = true;\n";
            return true;

        case ir::Opcode::ComplementCarry:
            out << "        state.flags.cf = !state.flags.cf;\n";
            return true;

        case ir::Opcode::PushAll: {
            out << "        state.reg(pes17::ir::Register::ESP) -= 32u;\n"
                << "        const std::uint32_t pushal_base_" << suffix << " = state.reg(pes17::ir::Register::ESP);\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 0u, state.reg(pes17::ir::Register::EDI))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 4u, state.reg(pes17::ir::Register::ESI))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 8u, state.reg(pes17::ir::Register::EBP))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 12u, pushal_base_" << suffix << " + 32u)) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 16u, state.reg(pes17::ir::Register::EBX))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 20u, state.reg(pes17::ir::Register::EDX))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 24u, state.reg(pes17::ir::Register::ECX))) return false;\n"
                << "        if (!state.memory.write32(pushal_base_" << suffix << " + 28u, state.reg(pes17::ir::Register::EAX))) return false;\n";
            return true;
        }

        case ir::Opcode::PopAll: {
            out << "        const std::uint32_t popal_base_" << suffix << " = state.reg(pes17::ir::Register::ESP);\n"
                << "        const auto popal_di_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 0u);\n"
                << "        const auto popal_si_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 4u);\n"
                << "        const auto popal_bp_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 8u);\n"
                << "        const auto popal_bx_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 16u);\n"
                << "        const auto popal_dx_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 20u);\n"
                << "        const auto popal_cx_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 24u);\n"
                << "        const auto popal_ax_" << suffix << " = state.memory.read32(popal_base_" << suffix << " + 28u);\n"
                << "        if (!popal_di_" << suffix << " || !popal_si_" << suffix
                << " || !popal_bp_" << suffix << " || !popal_bx_" << suffix
                << " || !popal_dx_" << suffix << " || !popal_cx_" << suffix
                << " || !popal_ax_" << suffix << ") return false;\n"
                << "        state.reg(pes17::ir::Register::EDI) = *popal_di_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::ESI) = *popal_si_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::EBP) = *popal_bp_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::EBX) = *popal_bx_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::EDX) = *popal_dx_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::ECX) = *popal_cx_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::EAX) = *popal_ax_" << suffix << ";\n"
                << "        state.reg(pes17::ir::Register::ESP) = popal_base_" << suffix << " + 32u;\n";
            return true;
        }

        case ir::Opcode::RotateLeft:
        case ir::Opcode::RotateRight:
        case ir::Opcode::RotateLeftThroughCarry:
        case ir::Opcode::RotateRightThroughCarry: {
            if (!requireOperands(instruction, 2, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "count_" + suffix, error)) return false;
            const bool throughCarry =
                instruction.opcode == ir::Opcode::RotateLeftThroughCarry ||
                instruction.opcode == ir::Opcode::RotateRightThroughCarry;
            const char* fn =
                instruction.opcode == ir::Opcode::RotateLeft ? "rotateLeft" :
                instruction.opcode == ir::Opcode::RotateRight ? "rotateRight" :
                instruction.opcode == ir::Opcode::RotateLeftThroughCarry ? "rotateLeftThroughCarry" :
                "rotateRightThroughCarry";
            out << "        const std::uint32_t rotate_count_" << suffix << " = count_" << suffix << " & 0x1fu;\n"
                << "        const auto rotate_" << suffix << " = pes17::execution::" << fn
                << "(lhs_" << suffix << ", rotate_count_" << suffix;
            if (throughCarry) out << ", state.flags.cf";
            out << ", " << width << "u);\n"
                << "        if (rotate_count_" << suffix << " != 0u) {\n"
                << "            state.flags.cf = rotate_" << suffix << ".carry;\n"
                << "            if (rotate_count_" << suffix << " == 1u) state.flags.of = rotate_" << suffix << ".overflow;\n"
                << "        }\n";
            return emitWrite(out, instruction.operands[0], "rotate_" + suffix + ".value", error);
        }

        case ir::Opcode::ShiftLeftDouble:
        case ir::Opcode::ShiftRightDouble: {
            if (!requireOperands(instruction, 3, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[2], "count_" + suffix, error)) return false;
            const char* fn = instruction.opcode == ir::Opcode::ShiftLeftDouble
                ? "shiftLeftDouble" : "shiftRightDouble";
            const std::string sign = signLiteral(width);
            out << "        const std::uint32_t shift_count_" << suffix << " = count_" << suffix << " & 0x1fu;\n"
                << "        const auto shifted_" << suffix << " = pes17::execution::" << fn
                << "(lhs_" << suffix << ", rhs_" << suffix << ", shift_count_" << suffix
                << ", " << width << "u);\n"
                << "        if (shift_count_" << suffix << " != 0u) {\n"
                << "            state.flags.cf = shifted_" << suffix << ".carry;\n"
                << "            state.flags.zf = shifted_" << suffix << ".value == 0u;\n"
                << "            state.flags.sf = (shifted_" << suffix << ".value & " << sign << ") != 0;\n"
                << "            state.flags.pf = (__builtin_parity(shifted_" << suffix << ".value & 0xffu) == 0);\n"
                << "            if (shift_count_" << suffix << " == 1u) state.flags.of = ((shifted_" << suffix
                << ".value & " << sign << ") != 0) != state.flags.cf;\n"
                << "        }\n";
            return emitWrite(out, instruction.operands[0], "shifted_" + suffix + ".value", error);
        }

        case ir::Opcode::ExchangeAdd: {
            if (!requireOperands(instruction, 2, error)) return false;
            const unsigned width = widthOf(instruction.operands[0]);
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            out << "        const std::uint32_t value_" << suffix << " = (lhs_" << suffix
                << " + rhs_" << suffix << ") & " << mask << ";\n"
                << "        const std::uint64_t wide_" << suffix << " = static_cast<std::uint64_t>(lhs_"
                << suffix << ") + rhs_" << suffix << ";\n"
                << "        state.flags.cf = wide_" << suffix << " > " << mask << ";\n"
                << "        state.flags.af = ((lhs_" << suffix << " ^ rhs_" << suffix
                << " ^ value_" << suffix << ") & 0x10u) != 0;\n"
                << "        state.flags.of = ((~(lhs_" << suffix << " ^ rhs_" << suffix
                << ") & (lhs_" << suffix << " ^ value_" << suffix << ")) & " << sign << ") != 0;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & " << sign << ") != 0;\n"
                << "        state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n";
            if (!emitWrite(out, instruction.operands[0], "value_" + suffix, error)) return false;
            return emitWrite(out, instruction.operands[1], "lhs_" + suffix, error);
        }

        case ir::Opcode::StringMove:
        case ir::Opcode::StringStore: {
            const std::string& mnemonic = instruction.originalMnemonic;
            unsigned width = 4;
            if (mnemonic.find("movsb") != std::string::npos || mnemonic.find("stosb") != std::string::npos) width = 1;
            else if (mnemonic.find("movsw") != std::string::npos || mnemonic.find("stosw") != std::string::npos) width = 2;
            const bool repeated = mnemonic.rfind("rep ", 0) == 0;
            const char* reader = width == 1 ? "read8" : width == 2 ? "read16" : "read32";
            const char* writer = width == 1 ? "write8" : width == 2 ? "write16" : "write32";
            const char* valueType = width == 1 ? "uint8" : width == 2 ? "uint16" : "uint32";
            const std::string step = "static_cast<std::uint32_t>(state.flags.df ? -" +
                std::to_string(width) + " : " + std::to_string(width) + ")";
            out << "        const std::uint32_t step_" << suffix << " = " << step << ";\n";
            if (repeated)
                out << "        while (state.reg(pes17::ir::Register::ECX) != 0u) {\n";
            if (instruction.opcode == ir::Opcode::StringMove) {
                out << "            const auto value_" << suffix << " = state.memory." << reader
                    << "(state.reg(pes17::ir::Register::ESI));\n"
                    << "            if (!value_" << suffix << ") return false;\n"
                    << "            if (!state.memory." << writer << "(state.reg(pes17::ir::Register::EDI), static_cast<"
                    << valueType << "_t>(*value_" << suffix << "))) return false;\n"
                    << "            state.reg(pes17::ir::Register::ESI) += step_" << suffix << ";\n";
            } else {
                out << "            const std::uint32_t value_" << suffix
                    << " = state.reg(pes17::ir::Register::EAX);\n"
                    << "            if (!state.memory." << writer << "(state.reg(pes17::ir::Register::EDI), static_cast<"
                    << valueType << "_t>(value_" << suffix << "))) return false;\n";
            }
            out << "            state.reg(pes17::ir::Register::EDI) += step_" << suffix << ";\n";
            if (repeated) {
                out << "            state.reg(pes17::ir::Register::ECX) -= 1u;\n"
                    << "        }\n";
            }
            return true;
        }

        case ir::Opcode::ConvertWordToDword:
            out << "        { const std::uint32_t eax_ = state.reg(pes17::ir::Register::EAX); "
                << "state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(eax_ & 0xffffu))); }\n";
            return true;

        case ir::Opcode::ConvertDwordToQword:
            out << "        state.reg(pes17::ir::Register::EDX) = (state.reg(pes17::ir::Register::EAX) & 0x80000000u) != 0 ? 0xffffffffu : 0u;\n";
            return true;

        case ir::Opcode::NoOperation:
        case ir::Opcode::Breakpoint:
            return true;

        case ir::Opcode::TranslateByte:
            out << "        const auto xlat_" << suffix
                << " = state.memory.read8(state.reg(pes17::ir::Register::EBX) + (state.reg(pes17::ir::Register::EAX) & 0xffu));\n"
                << "        if (!xlat_" << suffix << ") return false;\n"
                << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffffff00u) | *xlat_" << suffix << ";\n";
            return true;

        case ir::Opcode::DecimalAdjustAfterAddition: {
            out << "        const auto daa_" << suffix << " = pes17::execution::decimalAdjustAfterAddition(state.reg(pes17::ir::Register::EAX) & 0xffu, state.flags.cf, state.flags.af);\n"
                << "        const std::uint32_t daa_value_" << suffix << " = (state.reg(pes17::ir::Register::EAX) & 0xffffff00u) | daa_" << suffix << ".value;\n"
                << "        state.reg(pes17::ir::Register::EAX) = daa_value_" << suffix << ";\n"
                << "        state.flags.cf = daa_" << suffix << ".carry;\n"
                << "        state.flags.af = daa_" << suffix << ".aux;\n"
                << "        state.flags.zf = (daa_value_" << suffix << " & 0xffu) == 0u;\n"
                << "        state.flags.sf = (daa_value_" << suffix << " & 0x80u) != 0;\n"
                << "        state.flags.pf = (__builtin_parity(daa_value_" << suffix << " & 0xffu) == 0);\n";
            return true;
        }

        case ir::Opcode::FpuStatusWordStore: {
            if (instruction.operands.empty()) return true;
            return emitWrite(out, instruction.operands[0],
                "static_cast<std::uint32_t>(state.fpuStatus)", error);
        }

        case ir::Opcode::FpuCompare: {
            ir::Operand src;
            if (instruction.operands.empty()) {
                src.kind = ir::OperandKind::FpuRegister;
                src.fpuIndex = 1;
                src.width = 0;
            } else {
                src = instruction.operands[0];
            }
            if (instruction.operands.size() >= 2) src = instruction.operands[1];
            if (!emitFpuRead(out, src, "fpu_cmp_" + suffix, error)) return false;
            const std::string& mnemonic = instruction.originalMnemonic;
            out << "        const long double fpu_cmp_lhs_" << suffix << " = state.fpu(0);\n"
                << "        state.fpuStatus = static_cast<std::uint16_t>(state.fpuStatus & ~0x4500u);\n"
                << "        if (std::isnan(fpu_cmp_lhs_" << suffix << ") || std::isnan(fpu_cmp_" << suffix << ")) state.fpuStatus = static_cast<std::uint16_t>(state.fpuStatus | 0x4500u);\n"
                << "        else if (fpu_cmp_lhs_" << suffix << " < fpu_cmp_" << suffix << ") state.fpuStatus = static_cast<std::uint16_t>(state.fpuStatus | 0x0100u);\n"
                << "        else if (fpu_cmp_lhs_" << suffix << " == fpu_cmp_" << suffix << ") state.fpuStatus = static_cast<std::uint16_t>(state.fpuStatus | 0x4000u);\n";
            if (mnemonic == "fucompp" || mnemonic == "fcompp")
                out << "        state.popFpu(); state.popFpu();\n";
            else if (!mnemonic.empty() && mnemonic.back() == 'p')
                out << "        state.popFpu();\n";
            return true;
        }

        case ir::Opcode::ReadTimestampCounter:
            out << "        state.timestampCounter += 1u;\n"
                << "        state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(state.timestampCounter);\n"
                << "        state.reg(pes17::ir::Register::EDX) = static_cast<std::uint32_t>(state.timestampCounter >> 32u);\n";
            return true;

        case ir::Opcode::LoadFlagsFromAh: {
            out << "        const std::uint32_t sahf_" << suffix << " = (state.reg(pes17::ir::Register::EAX) >> 8u) & 0xffu;\n"
                << "        state.flags.sf = (sahf_" << suffix << " & 0x80u) != 0;\n"
                << "        state.flags.zf = (sahf_" << suffix << " & 0x40u) != 0;\n"
                << "        state.flags.af = (sahf_" << suffix << " & 0x10u) != 0;\n"
                << "        state.flags.pf = (sahf_" << suffix << " & 0x04u) != 0;\n"
                << "        state.flags.cf = (sahf_" << suffix << " & 0x01u) != 0;\n";
            return true;
        }

        case ir::Opcode::StoreAhFromFlags: {
            out << "        const std::uint32_t lahf_" << suffix
                << " = (state.flags.sf ? 0x80u : 0u) | (state.flags.zf ? 0x40u : 0u) | (state.flags.af ? 0x10u : 0u) | (state.flags.pf ? 0x04u : 0u) | 0x02u | (state.flags.cf ? 0x01u : 0u);\n"
                << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff00ffu) | (lahf_" << suffix << " << 8u);\n";
            return true;
        }

        case ir::Opcode::SetDirection:
            out << "        state.flags.df = true;\n";
            return true;

        case ir::Opcode::DecimalAdjustAfterSubtraction: {
            out << "        const auto das_" << suffix << " = pes17::execution::decimalAdjustAfterSubtraction(state.reg(pes17::ir::Register::EAX) & 0xffu, state.flags.cf, state.flags.af);\n"
                << "        const std::uint32_t das_value_" << suffix << " = (state.reg(pes17::ir::Register::EAX) & 0xffffff00u) | das_" << suffix << ".value;\n"
                << "        state.reg(pes17::ir::Register::EAX) = das_value_" << suffix << ";\n"
                << "        state.flags.cf = das_" << suffix << ".carry;\n"
                << "        state.flags.af = das_" << suffix << ".aux;\n"
                << "        state.flags.zf = (das_value_" << suffix << " & 0xffu) == 0u;\n"
                << "        state.flags.sf = (das_value_" << suffix << " & 0x80u) != 0;\n"
                << "        state.flags.pf = (__builtin_parity(das_value_" << suffix << " & 0xffu) == 0);\n";
            return true;
        }

        case ir::Opcode::AsciiAdjustAfterAddition:
        case ir::Opcode::AsciiAdjustAfterSubtraction: {
            const bool subtract = instruction.opcode == ir::Opcode::AsciiAdjustAfterSubtraction;
            out << "        {\n"
                << "            const std::uint32_t eax_" << suffix << " = state.reg(pes17::ir::Register::EAX);\n"
                << "            std::uint32_t al_" << suffix << " = eax_" << suffix << " & 0xffu;\n"
                << "            std::uint32_t ah_" << suffix << " = (eax_" << suffix << " >> 8u) & 0xffu;\n"
                << "            if (state.flags.af || (al_" << suffix << " & 0x0fu) > 9u) {\n"
                << "                al_" << suffix << (subtract ? " -= 6u;" : " += 6u;")
                << " ah_" << suffix << (subtract ? " = (ah_" : " = (ah_") << suffix
                << (subtract ? " - 1u) & 0xffu;" : " + 1u) & 0xffu;")
                << " state.flags.af = true; state.flags.cf = true;\n"
                << "            } else { state.flags.af = false; state.flags.cf = false; }\n"
                << "            al_" << suffix << " &= 0x0fu;\n"
                << "            state.reg(pes17::ir::Register::EAX) = (eax_" << suffix << " & 0xffff0000u) | (ah_" << suffix << " << 8u) | al_" << suffix << ";\n"
                << "        }\n";
            return true;
        }

        case ir::Opcode::AsciiAdjustForMultiply:
        case ir::Opcode::AsciiAdjustForDivision: {
            unsigned base = 10;
            if (!instruction.operands.empty() &&
                instruction.operands[0].kind == ir::OperandKind::Immediate)
                base = static_cast<unsigned>(instruction.operands[0].immediate & 0xff);
            if (base == 0) {
                error = "ASCII adjust with zero base at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (instruction.opcode == ir::Opcode::AsciiAdjustForMultiply) {
                out << "        {\n"
                    << "            const std::uint32_t eax_" << suffix << " = state.reg(pes17::ir::Register::EAX);\n"
                    << "            const std::uint32_t al_" << suffix << " = eax_" << suffix << " & 0xffu;\n"
                    << "            const std::uint32_t ah_" << suffix << " = al_" << suffix << " / " << base << "u;\n"
                    << "            const std::uint32_t remainder_" << suffix << " = al_" << suffix << " % " << base << "u;\n"
                    << "            state.reg(pes17::ir::Register::EAX) = (eax_" << suffix << " & 0xffff0000u) | ((ah_" << suffix << " & 0xffu) << 8u) | remainder_" << suffix << ";\n"
                    << "            state.flags.zf = remainder_" << suffix << " == 0u;\n"
                    << "            state.flags.sf = (remainder_" << suffix << " & 0x80u) != 0;\n"
                    << "            state.flags.pf = (__builtin_parity(remainder_" << suffix << " & 0xffu) == 0);\n"
                    << "        }\n";
            } else {
                out << "        {\n"
                    << "            const std::uint32_t eax_" << suffix << " = state.reg(pes17::ir::Register::EAX);\n"
                    << "            const std::uint32_t al_" << suffix << " = (eax_" << suffix << " & 0xffu);\n"
                    << "            const std::uint32_t ah_" << suffix << " = (eax_" << suffix << " >> 8u) & 0xffu;\n"
                    << "            const std::uint32_t value_" << suffix << " = (al_" << suffix << " + ah_" << suffix << " * " << base << "u) & 0xffu;\n"
                    << "            state.reg(pes17::ir::Register::EAX) = (eax_" << suffix << " & 0xffff0000u) | value_" << suffix << ";\n"
                    << "            state.flags.zf = value_" << suffix << " == 0u;\n"
                    << "            state.flags.sf = (value_" << suffix << " & 0x80u) != 0;\n"
                    << "            state.flags.pf = (__builtin_parity(value_" << suffix << " & 0xffu) == 0);\n"
                    << "        }\n";
            }
            return true;
        }

        case ir::Opcode::Divide:
        case ir::Opcode::DivideSigned: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& src = instruction.operands[0];
            const unsigned width = widthOf(src);
            if (width != 8 && width != 16 && width != 32) {
                error = "DIV/IDIV requires an 8, 16 or 32-bit operand at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const bool isSignedDivision = instruction.opcode == ir::Opcode::DivideSigned;
            if (!emitRead(out, src, "divisor_" + suffix, error)) return false;
            out << "        if (divisor_" << suffix << " == 0u) return false;\n";
            if (width == 8) {
                out << "        const std::uint32_t byte_dividend_" << suffix
                    << " = state.reg(pes17::ir::Register::EAX) & 0xffffu;\n";
                if (isSignedDivision) {
                    out << "        const std::int32_t signed_byte_dividend_" << suffix
                        << " = static_cast<std::int16_t>(byte_dividend_" << suffix << ");\n"
                        << "        const std::int32_t signed_byte_divisor_" << suffix
                        << " = static_cast<std::int8_t>(divisor_" << suffix << ");\n"
                        << "        const std::int32_t byte_quotient_" << suffix << " = signed_byte_dividend_" << suffix
                        << " / signed_byte_divisor_" << suffix << ";\n"
                        << "        if (byte_quotient_" << suffix << " > 127 || byte_quotient_" << suffix << " < -128) return false;\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u)"
                        << " | (static_cast<std::uint32_t>(byte_quotient_" << suffix << ") & 0xffu)"
                        << " | ((static_cast<std::uint32_t>(signed_byte_dividend_" << suffix << " % signed_byte_divisor_"
                        << suffix << ") & 0xffu) << 8u);\n";
                } else {
                    out << "        const std::uint32_t byte_quotient_" << suffix << " = byte_dividend_" << suffix
                        << " / divisor_" << suffix << ";\n"
                        << "        if (byte_quotient_" << suffix << " > 0xffu) return false;\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u)"
                        << " | (byte_quotient_" << suffix << " & 0xffu)"
                        << " | ((byte_dividend_" << suffix << " % divisor_" << suffix << ") << 8u);\n";
                }
                return true;
            }
            if (width == 16) {
                out << "        const std::uint32_t word_dividend_" << suffix
                    << " = (state.reg(pes17::ir::Register::EDX) << 16u) | (state.reg(pes17::ir::Register::EAX) & 0xffffu);\n";
                if (isSignedDivision) {
                    out << "        const std::int32_t signed_word_dividend_" << suffix
                        << " = static_cast<std::int32_t>(word_dividend_" << suffix << ");\n"
                        << "        const std::int32_t signed_word_divisor_" << suffix
                        << " = static_cast<std::int16_t>(divisor_" << suffix << ");\n"
                        << "        const std::int32_t word_quotient_" << suffix << " = signed_word_dividend_" << suffix
                        << " / signed_word_divisor_" << suffix << ";\n"
                        << "        if (word_quotient_" << suffix << " > 32767 || word_quotient_" << suffix << " < -32768) return false;\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u)"
                        << " | (static_cast<std::uint32_t>(word_quotient_" << suffix << ") & 0xffffu);\n"
                        << "        state.reg(pes17::ir::Register::EDX) = (state.reg(pes17::ir::Register::EDX) & 0xffff0000u)"
                        << " | (static_cast<std::uint32_t>(signed_word_dividend_" << suffix << " % signed_word_divisor_"
                        << suffix << ") & 0xffffu);\n";
                } else {
                    out << "        const std::uint32_t word_quotient_" << suffix << " = word_dividend_" << suffix
                        << " / divisor_" << suffix << ";\n"
                        << "        if (word_quotient_" << suffix << " > 0xffffu) return false;\n"
                        << "        state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & 0xffff0000u)"
                        << " | (word_quotient_" << suffix << " & 0xffffu);\n"
                        << "        state.reg(pes17::ir::Register::EDX) = (state.reg(pes17::ir::Register::EDX) & 0xffff0000u)"
                        << " | ((word_dividend_" << suffix << " % divisor_" << suffix << ") & 0xffffu);\n";
                }
                return true;
            }
            out << "        const std::uint64_t dividend_" << suffix
                << " = (static_cast<std::uint64_t>(state.reg(pes17::ir::Register::EDX)) << 32u) | state.reg(pes17::ir::Register::EAX);\n";
            if (instruction.opcode == ir::Opcode::DivideSigned) {
                out << "        const std::int64_t signed_dividend_" << suffix << " = static_cast<std::int64_t>(dividend_" << suffix << ");\n"
                    << "        const std::int64_t signed_divisor_" << suffix << " = static_cast<std::int64_t>(static_cast<std::int32_t>(divisor_" << suffix << "));\n"
                    << "        const std::int64_t quotient_" << suffix << " = signed_dividend_" << suffix << " / signed_divisor_" << suffix << ";\n"
                    << "        if (quotient_" << suffix << " > 2147483647LL || quotient_" << suffix << " < (-2147483647LL - 1LL)) return false;\n"
                    << "        state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(quotient_" << suffix << ");\n"
                    << "        state.reg(pes17::ir::Register::EDX) = static_cast<std::uint32_t>(signed_dividend_" << suffix << " % signed_divisor_" << suffix << ");\n";
            } else {
                out << "        const std::uint64_t quotient_" << suffix << " = dividend_" << suffix << " / divisor_" << suffix << ";\n"
                    << "        if (quotient_" << suffix << " > 0xffffffffull) return false;\n"
                    << "        state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(quotient_" << suffix << ");\n"
                    << "        state.reg(pes17::ir::Register::EDX) = static_cast<std::uint32_t>(dividend_" << suffix << " % divisor_" << suffix << ");\n";
            }
            return true;
        }

        case ir::Opcode::AdjustRequestedPrivilegeLevel: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (instruction.operands[0].width != 16 || instruction.operands[1].width != 16) {
                error = "ARPL requires 16-bit operands at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (!emitRead(out, instruction.operands[0], "arpl_dst_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "arpl_src_" + suffix, error)) return false;
            out << "        if ((arpl_dst_" << suffix << " & 3u) < (arpl_src_" << suffix << " & 3u)) {\n"
                << "            state.flags.zf = true;\n";
            if (!emitWrite(out, instruction.operands[0],
                    "((arpl_dst_" + suffix + " & ~3u) | (arpl_src_" + suffix + " & 3u))", error))
                return false;
            out << "        } else state.flags.zf = false;\n";
            return true;
        }

        case ir::Opcode::Loop:
        case ir::Opcode::LoopIfEqual:
        case ir::Opcode::LoopIfNotEqual:
        case ir::Opcode::JumpIfEcxZero: {
            if (!instruction.hasTarget) {
                error = "LOOP/JECXZ without target at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            std::uint64_t fallthrough = 0;
            for (const auto successor : block.successors)
                if (successor != instruction.target) { fallthrough = successor; break; }
            if (!fallthrough) {
                error = "LOOP/JECXZ has no fallthrough at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            if (instruction.opcode == ir::Opcode::JumpIfEcxZero) {
                out << "        if (state.reg(pes17::ir::Register::ECX) == 0u) goto "
                    << blockLabel(instruction.target) << ";\n";
            } else {
                out << "        state.reg(pes17::ir::Register::ECX) -= 1u;\n"
                    << "        if (state.reg(pes17::ir::Register::ECX) != 0u";
                if (instruction.opcode == ir::Opcode::LoopIfEqual) out << " && state.flags.zf";
                else if (instruction.opcode == ir::Opcode::LoopIfNotEqual) out << " && !state.flags.zf";
                out << ") goto " << blockLabel(instruction.target) << ";\n";
            }
            out << "        goto " << blockLabel(fallthrough) << ";\n";
            return true;
        }

        case ir::Opcode::FpuControlWordStore: {
            if (instruction.operands.empty()) return true;
            return emitWrite(out, instruction.operands[0],
                "static_cast<std::uint32_t>(state.fpuControl)", error);
        }

        case ir::Opcode::FpuControlWordLoad: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "fldcw_" + suffix, error)) return false;
            out << "        state.fpuControl = static_cast<std::uint16_t>(fldcw_" << suffix << " & 0xffffu);\n";
            return true;
        }

        case ir::Opcode::StringLoad: {
            const std::string& mnemonic = instruction.originalMnemonic;
            unsigned width = 4;
            if (mnemonic.find("lodsb") != std::string::npos) width = 1;
            else if (mnemonic.find("lodsw") != std::string::npos) width = 2;
            const bool repeated = mnemonic.rfind("rep", 0) == 0;
            const char* reader = width == 1 ? "read8" : width == 2 ? "read16" : "read32";
            const std::string step = "static_cast<std::uint32_t>(state.flags.df ? -" +
                std::to_string(width) + " : " + std::to_string(width) + ")";
            const std::string mask = width == 1 ? "0xffu" : width == 2 ? "0xffffu" : "0xffffffffu";
            out << "        const std::uint32_t step_" << suffix << " = " << step << ";\n";
            if (repeated) out << "        while (state.reg(pes17::ir::Register::ECX) != 0u) {\n";
            out << "            const auto value_" << suffix << " = state.memory." << reader
                << "(state.reg(pes17::ir::Register::ESI));\n"
                << "            if (!value_" << suffix << ") return false;\n"
                << "            state.reg(pes17::ir::Register::EAX) = (state.reg(pes17::ir::Register::EAX) & ~"
                << mask << ") | (static_cast<std::uint32_t>(*value_" << suffix << ") & " << mask << ");\n"
                << "            state.reg(pes17::ir::Register::ESI) += step_" << suffix << ";\n";
            if (repeated) {
                out << "            state.reg(pes17::ir::Register::ECX) -= 1u;\n"
                    << "        }\n";
            }
            return true;
        }

        case ir::Opcode::StringCompare: {
            const std::string& mnemonic = instruction.originalMnemonic;
            unsigned width = 4;
            if (mnemonic.find("scasb") != std::string::npos || mnemonic.find("cmpsb") != std::string::npos) width = 1;
            else if (mnemonic.find("scasw") != std::string::npos || mnemonic.find("cmpsw") != std::string::npos) width = 2;
            const bool repeated = mnemonic.rfind("rep", 0) == 0;
            const bool repeatWhileNotEqual = mnemonic.rfind("repne", 0) == 0;
            const char* reader = width == 1 ? "read8" : width == 2 ? "read16" : "read32";
            const std::string step = "static_cast<std::uint32_t>(state.flags.df ? -" +
                std::to_string(width) + " : " + std::to_string(width) + ")";
            const std::string mask = maskLiteral(width);
            const std::string sign = signLiteral(width);
            const bool comparesMemory = mnemonic.find("cmps") != std::string::npos;
            const std::string lhsExpression = comparesMemory
                ? "static_cast<std::uint32_t>(*source_" + suffix + ") & " + mask
                : "state.reg(pes17::ir::Register::EAX) & " + mask;
            out << "        const std::uint32_t step_" << suffix << " = " << step << ";\n";
            if (repeated) out << "        while (state.reg(pes17::ir::Register::ECX) != 0u) {\n";
            if (comparesMemory)
                out << "            const auto source_" << suffix << " = state.memory." << reader
                    << "(state.reg(pes17::ir::Register::ESI));\n"
                    << "            if (!source_" << suffix << ") return false;\n";
            out << "            const auto value_" << suffix << " = state.memory." << reader
                << "(state.reg(pes17::ir::Register::EDI));\n"
                << "            if (!value_" << suffix << ") return false;\n"
                << "            const std::uint32_t lhs_" << suffix << " = " << lhsExpression << ";\n"
                << "            const std::uint32_t rhs_" << suffix << " = static_cast<std::uint32_t>(*value_" << suffix << ") & " << mask << ";\n"
                << "            const std::uint32_t diff_" << suffix << " = (lhs_" << suffix << " - rhs_" << suffix << ") & " << mask << ";\n"
                << "            state.flags.cf = lhs_" << suffix << " < rhs_" << suffix << ";\n"
                << "            state.flags.af = ((lhs_" << suffix << " ^ rhs_" << suffix << " ^ diff_" << suffix << ") & 0x10u) != 0;\n"
                << "            state.flags.of = (((lhs_" << suffix << " ^ rhs_" << suffix << ") & (lhs_" << suffix << " ^ diff_" << suffix << ")) & " << sign << ") != 0;\n"
                << "            state.flags.zf = diff_" << suffix << " == 0u;\n"
                << "            state.flags.sf = (diff_" << suffix << " & " << sign << ") != 0;\n"
                << "            state.flags.pf = (__builtin_parity(diff_" << suffix << " & 0xffu) == 0);\n"
                << "            state.reg(pes17::ir::Register::EDI) += step_" << suffix << ";\n";
            if (comparesMemory)
                out << "            state.reg(pes17::ir::Register::ESI) += step_" << suffix << ";\n";
            if (repeated) {
                out << "            state.reg(pes17::ir::Register::ECX) -= 1u;\n"
                    << "            if (state.reg(pes17::ir::Register::ECX) == 0u) break;\n"
                    << "            if (state.flags.zf == "
                    << (repeatWhileNotEqual ? "true" : "false") << ") break;\n"
                    << "        }\n";
            }
            return true;
        }

        case ir::Opcode::CompareExchange8Bytes: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& target = instruction.operands[0];
            if (target.kind != ir::OperandKind::Memory) {
                error = "CMPXCHG8B requires a 64-bit memory operand at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const std::string address = addressExpr(target.memory);
            out << "        const auto cmpxchg8b_" << suffix << " = state.memory.read64(" << address << ");\n"
                << "        if (!cmpxchg8b_" << suffix << ") return false;\n"
                << "        const std::uint64_t cmpxchg8b_expected_" << suffix
                << " = (static_cast<std::uint64_t>(state.reg(pes17::ir::Register::EDX)) << 32)"
                << " | static_cast<std::uint64_t>(state.reg(pes17::ir::Register::EAX));\n"
                << "        if (*cmpxchg8b_" << suffix << " == cmpxchg8b_expected_" << suffix << ") {\n"
                << "            state.flags.zf = true;\n"
                << "            const std::uint64_t cmpxchg8b_replacement_" << suffix
                << " = (static_cast<std::uint64_t>(state.reg(pes17::ir::Register::ECX)) << 32)"
                << " | static_cast<std::uint64_t>(state.reg(pes17::ir::Register::EBX));\n"
                << "            if (!state.memory.write64(" << address << ", cmpxchg8b_replacement_" << suffix << ")) return false;\n"
                << "        } else {\n"
                << "            state.flags.zf = false;\n"
                << "            state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>(*cmpxchg8b_" << suffix << ");\n"
                << "            state.reg(pes17::ir::Register::EDX) = static_cast<std::uint32_t>(*cmpxchg8b_" << suffix << " >> 32);\n"
                << "        }\n";
            return true;
        }

        case ir::Opcode::ConvertDoubleToIntTruncate: {
            if (!requireOperands(instruction, 2, error)) return false;
            const auto& dst = instruction.operands[0];
            const auto& src = instruction.operands[1];
            if (dst.kind != ir::OperandKind::Register || ir::isXmmRegister(dst.reg)) {
                error = "CVTTSD2SI requires a general-purpose destination at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            std::string bits;
            if (src.kind == ir::OperandKind::Register && ir::isXmmRegister(src.reg)) {
                const std::string lane = xmmExpr(src.reg);
                bits = "(static_cast<std::uint64_t>(" + lane + "[0]) | (static_cast<std::uint64_t>(" +
                    lane + "[1]) << 32)) ";
            } else if (src.kind == ir::OperandKind::Memory) {
                out << "        const auto cvttsd2si_bits_" << suffix << " = state.memory.read64("
                    << addressExpr(src.memory) << ");\n"
                    << "        if (!cvttsd2si_bits_" << suffix << ") return false;\n";
                bits = "(*cvttsd2si_bits_" + suffix + ")";
            } else {
                error = "CVTTSD2SI source must be an XMM register or memory at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            // Out-of-range and NaN inputs produce the x86 "integer indefinite"
            // value 0x80000000 instead of undefined behaviour.
            out << "        const double cvttsd2si_value_" << suffix << " = pes17::bit_cast<double>(" << bits << ");\n"
                << "        const bool cvttsd2si_out_of_range_" << suffix << " = !(cvttsd2si_value_" << suffix
                << " >= -2147483648.0 && cvttsd2si_value_" << suffix << " <= 2147483647.0);\n"
                << "        const std::uint32_t cvttsd2si_result_" << suffix << " = cvttsd2si_out_of_range_" << suffix
                << " ? 0x80000000u : static_cast<std::uint32_t>(static_cast<std::int32_t>(cvttsd2si_value_" << suffix << "));\n";
            return emitWrite(out, dst, "cvttsd2si_result_" + suffix, error);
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
        << "#include <utility>\n"
        << "#include \"runtime/execution/bit_cast_compat.h\"\n"
        << "#include \"runtime/execution/machine_state.h\"\n"
        << "#include \"runtime/execution/alu_helpers.h\"\n"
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
            last.opcode == ir::Opcode::BranchIfNotSign ||
            last.opcode == ir::Opcode::BranchIfParity ||
            last.opcode == ir::Opcode::BranchIfNotParity ||
            last.opcode == ir::Opcode::Loop ||
            last.opcode == ir::Opcode::LoopIfEqual ||
            last.opcode == ir::Opcode::LoopIfNotEqual ||
            last.opcode == ir::Opcode::JumpIfEcxZero ||
            last.opcode == ir::Opcode::Return ||
            last.opcode == ir::Opcode::CallDirect ||
            last.opcode == ir::Opcode::CallIndirect;

        if (!terminates) {
            if (block.successors.empty()) {
                // Bloco sem terminador explicito e sem sucessor: assume RET implicito.
                out << "        return true;\n";
            } else if (block.successors.size() == 1) {
                out << "        goto " << blockLabel(block.successors.front()) << ";\n";
            } else {
                result.error = "Block 0x" + hexAddress(block.start) +
                    " has no explicit terminator and not exactly one successor";
                return result;
            }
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
