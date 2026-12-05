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
        case R::None: break;
    }
    return {};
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

bool validOperand(const ir::Operand& operand, std::string& error) {
    if (operand.width != 0 && operand.width != 8 && operand.width != 16 && operand.width != 32) {
        error = "Unsupported operand width";
        return false;
    }
    if (operand.kind == ir::OperandKind::Register && regExpr(operand.reg).empty()) {
        error = "Unsupported register operand";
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

    switch (operand.kind) {
        case ir::OperandKind::Register:
            out << "        const std::uint32_t " << variable << " = "
                << regExpr(operand.reg) << ";\n";
            return true;
        case ir::OperandKind::Immediate:
            out << "        const std::uint32_t " << variable << " = "
                << immediateExpr(operand.immediate) << ";\n";
            return true;
        case ir::OperandKind::Memory:
            out << "        const auto " << variable << "_read = state.memory.read32("
                << addressExpr(operand.memory) << ");\n"
                << "        if (!" << variable << "_read) return false;\n"
                << "        const std::uint32_t " << variable << " = *"
                << variable << "_read;\n";
            return true;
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

    switch (operand.kind) {
        case ir::OperandKind::Register:
            out << "        " << regExpr(operand.reg) << " = " << value << ";\n";
            return true;
        case ir::OperandKind::Memory:
            out << "        if (!state.memory.write32(" << addressExpr(operand.memory)
                << ", " << value << ")) return false;\n";
            return true;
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
            if (src.kind == ir::OperandKind::Memory && instruction.originalMnemonic == "fild" && (src.width == 16 || src.width == 32 || src.width == 64)) {
                if (src.width == 16) out << "        const auto fpu_int_" << suffix << " = state.memory.read16(" << addressExpr(src.memory) << ");\n";
                else if (src.width == 32) out << "        const auto fpu_int_" << suffix << " = state.memory.read32(" << addressExpr(src.memory) << ");\n";
                else out << "        const auto fpu_int_" << suffix << " = state.memory.read64(" << addressExpr(src.memory) << ");\n";
                out << "        if (!fpu_int_" << suffix << ") return false;\n"
                    << "        state.pushFpu(static_cast<long double>(static_cast<std::int" << static_cast<unsigned>(src.width) << "_t>(*fpu_int_" << suffix << ")));\n";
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

        case ir::Opcode::PopFpu: {
            if (!requireOperands(instruction, 1, error)) return false;
            const auto& dst = instruction.operands[0];
            const bool shouldPop = instruction.originalMnemonic == "fstp";
            if (dst.kind == ir::OperandKind::FpuRegister) {
                out << "        state.fpu(" << static_cast<unsigned>(dst.fpuIndex) << "u) = state.fpu(0);\n";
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
            error = "Unsupported FST/FSTP destination form at 0x" + hexAddress(instruction.sourceAddress);
            return false;
        }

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
            if (dst.kind != ir::OperandKind::Register || dst.width != 32 ||
                (src.width != 8 && src.width != 16)) {
                error = "MOVZX requires a 32-bit register destination and an 8/16-bit source at 0x" + hexAddress(instruction.sourceAddress);
                return false;
            }
            const std::string value = "movzx_" + suffix;
            if (src.kind == ir::OperandKind::Register) {
                if (src.reg == ir::Register::None || src.regBitOffset > 8) {
                    error = "Unsupported MOVZX source register at 0x" + hexAddress(instruction.sourceAddress);
                    return false;
                }
                const std::uint32_t mask = src.width == 8 ? 0xffu : 0xffffu;
                out << "        const std::uint32_t " << value << " = ("
                    << regExpr(src.reg) << " >> " << static_cast<unsigned>(src.regBitOffset)
                    << "u) & " << immediateExpr(mask) << ";\n";
            } else if (src.kind == ir::OperandKind::Memory) {
                const char* reader = src.width == 8 ? "read8" : "read16";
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

        case ir::Opcode::Move:
        case ir::Opcode::Load:
        case ir::Opcode::Store: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[1], "source_" + suffix, error)) return false;
            return emitWrite(out, instruction.operands[0], "source_" + suffix, error);
        }

        case ir::Opcode::And:
        case ir::Opcode::Or: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const char* operation = instruction.opcode == ir::Opcode::And ? "&" : "|";
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix
                << " " << operation << " rhs_" << suffix << ";\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::ShiftRight: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            const bool arithmetic = instruction.originalMnemonic == "sar";
            out << "        const std::uint32_t count_" << suffix << " = rhs_" << suffix << " & 0x1fu;\n"
                << "        const std::uint32_t value_" << suffix << " = count_" << suffix << " == 0 ? lhs_" << suffix
                << " : ";
            if (arithmetic)
                out << "static_cast<std::uint32_t>(static_cast<std::int32_t>(lhs_" << suffix << ") >> count_" << suffix << ");\n";
            else
                out << "(lhs_" << suffix << " >> count_" << suffix << ");\n";
            out << "        if (count_" << suffix << " != 0) {\n"
                << "            state.flags.cf = ((lhs_" << suffix << " >> (count_" << suffix << " - 1u)) & 1u) != 0;\n"
                << "            state.flags.zf = value_" << suffix << " == 0;\n"
                << "            state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n"
                << "            if (count_" << suffix << " == 1u) state.flags.of = "
                << (arithmetic ? "false" : "(lhs_" + suffix + " & 0x80000000u) != 0") << ";\n"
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
            const bool add = instruction.opcode == ir::Opcode::Add;
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix
                << (add ? " + " : " - ") << "rhs_" << suffix << ";\n";
            if (add) {
                out << "        const std::uint64_t wide_" << suffix
                    << " = static_cast<std::uint64_t>(lhs_" << suffix << ") + rhs_"
                    << suffix << ";\n"
                    << "        state.flags.cf = wide_" << suffix << " > 0xffffffffULL;\n"
                    << "        state.flags.of = ((~(lhs_" << suffix << " ^ rhs_" << suffix
                    << ") & (lhs_" << suffix << " ^ value_" << suffix
                    << ")) & 0x80000000u) != 0;\n";
            } else {
                out << "        state.flags.cf = lhs_" << suffix << " < rhs_" << suffix << ";\n"
                    << "        state.flags.of = (((lhs_" << suffix << " ^ rhs_" << suffix
                    << ") & (lhs_" << suffix << " ^ value_" << suffix
                    << ")) & 0x80000000u) != 0;\n";
            }
            out << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            if (instruction.opcode != ir::Opcode::Compare)
                return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
            return true;
        }

        // ADICIONADO SHIFT LEFT (SHL)
        case ir::Opcode::ShiftLeft: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix << " << (rhs_" << suffix << " & 0x1F);\n";
            out << "        state.flags.cf = ((lhs_" << suffix << " >> (32 - (rhs_" << suffix << " & 0x1F))) & 1) != 0;\n";
            out << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        // ADICIONADO BRANCH IF ABOVE (JA)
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
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix << " & rhs_" << suffix << ";\n";
            out << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return true;
        }

        case ir::Opcode::Increment: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix << " + 1u;\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::AddWithCarry: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (instruction.operands[0].width != 32 || instruction.operands[1].width != 32) { error = "ADC currently requires 32-bit operands at 0x" + hexAddress(instruction.sourceAddress); return false; }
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
                out << "        const std::int32_t bt_index_" << suffix << " = static_cast<std::int8_t>(" << immediateExpr(bit.immediate) << ");\\n";
            else if (!emitRead(out, bit, "bt_index_" + suffix, error)) return false;
            const bool modifies = instruction.opcode != ir::Opcode::BitTest;
            const char* transform = instruction.opcode == ir::Opcode::BitTestComplement ? "^" :
                instruction.opcode == ir::Opcode::BitTestReset ? "&~" : "|";
            if (base.kind == ir::OperandKind::Register) {
                out << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & 31u);\\n"
                    << "        state.flags.cf = (" << regExpr(base.reg) << " & bt_mask_" << suffix << ") != 0;\\n";
                if (modifies) out << "        " << regExpr(base.reg) << " = " << regExpr(base.reg) << " " << transform << " bt_mask_" << suffix << ";\\n";
            } else {
                out << "        const std::int64_t bt_signed_index_" << suffix << " = static_cast<std::int32_t>(bt_index_" << suffix << ");\\n"
                    << "        const std::int64_t bt_word_delta_" << suffix << " = bt_signed_index_" << suffix << " >= 0 ? bt_signed_index_" << suffix << " / 32 : -(((-bt_signed_index_" << suffix << ") + 31) / 32);\\n"
                    << "        const std::uint32_t bt_address_" << suffix << " = static_cast<std::uint32_t>(static_cast<std::int64_t>(" << addressExpr(base.memory) << ") + bt_word_delta_" << suffix << " * 4);\\n"
                    << "        const auto bt_value_" << suffix << " = state.memory.read32(bt_address_" << suffix << ");\\n"
                    << "        if (!bt_value_" << suffix << ") return false;\\n"
                    << "        const std::uint32_t bt_mask_" << suffix << " = 1u << (static_cast<std::uint32_t>(bt_index_" << suffix << ") & 31u);\\n"
                    << "        state.flags.cf = (*bt_value_" << suffix << " & bt_mask_" << suffix << ") != 0;\\n";
                if (modifies) out << "        if (!state.memory.write32(bt_address_" << suffix << ", *bt_value_" << suffix << " " << transform << " bt_mask_" << suffix << ")) return false;\\n";
            }
            return true;
        }

        case ir::Opcode::ConvertByteToWord:
            out << "        { const std::uint32_t eax_ = " << regExpr(ir::Register::EAX)
                << "; const std::uint32_t ax_ = static_cast<std::uint16_t>(static_cast<std::int16_t>(static_cast<std::int8_t>(eax_ & 0xffu))); "
                << regExpr(ir::Register::EAX) << " = (eax_ & 0xffff0000u) | ax_; }\\n";
            return true;

        case ir::Opcode::ClearCarry:
            out << "        state.flags.cf = false;\\n";
            return true;

        case ir::Opcode::ClearDirection:
            out << "        state.flags.df = false;\\n";
            return true;

        case ir::Opcode::SubtractWithBorrow: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix << " - rhs_" << suffix << " - (state.flags.cf ? 1u : 0u);\n"
                << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Xor: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "lhs_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "rhs_" + suffix, error)) return false;
            out << "        const std::uint32_t value_" << suffix << " = lhs_" << suffix << " ^ rhs_" << suffix << ";\n";
            out << "        state.flags.zf = value_" << suffix << " == 0;\n"
                << "        state.flags.cf = false;\n"
                << "        state.flags.of = false;\n"
                << "        state.flags.sf = (value_" << suffix << " & 0x80000000u) != 0;\n";
            return emitWrite(out, instruction.operands[0], "value_" + suffix, error);
        }

        case ir::Opcode::Exchange: {
            if (!requireOperands(instruction, 2, error)) return false;
            if (!emitRead(out, instruction.operands[0], "val1_" + suffix, error)) return false;
            if (!emitRead(out, instruction.operands[1], "val2_" + suffix, error)) return false;
            if (!emitWrite(out, instruction.operands[0], "val2_" + suffix, error)) return false;
            return emitWrite(out, instruction.operands[1], "val1_" + suffix, error);
        }

        case ir::Opcode::PushFlags: {
            out << "        state.reg(pes17::ir::Register::ESP) -= 4u;\n"
                << "        const std::uint32_t eflags_" << suffix << " = (state.flags.cf ? 1u : 0u) | (state.flags.pf ? 4u : 0u) | (state.flags.zf ? 64u : 0u) | (state.flags.sf ? 128u : 0u) | (state.flags.of ? 2048u : 0u) | (state.flags.df ? 1024u : 0u) | 2u;\n"
                << "        if (!state.memory.write32(state.reg(pes17::ir::Register::ESP), eflags_" << suffix << ")) return false;\n";
            return true;
        }

        case ir::Opcode::BranchIndirect: {
            if (!requireOperands(instruction, 1, error)) return false;
            if (!emitRead(out, instruction.operands[0], "jmp_target_" + suffix, error)) return false;
            out << "        switch (jmp_target_" << suffix << ") {\\n";
            std::set<std::uint64_t> targets;
            for (const auto& candidate : function.blocks) targets.insert(candidate.start);
            for (const auto target : targets)
                out << "            case " << immediateExpr(static_cast<std::int64_t>(target)) << ": goto " << blockLabel(target) << ";\\n";
            out << "            default: return false;\\n"
                << "        }\\n";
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
            if (!emitRead(out, instruction.operands[0], "push_" + suffix, error)) return false;
            out << "        state.reg(pes17::ir::Register::ESP) -= 4u;\n"
                << "        if (!state.memory.write32(state.reg(pes17::ir::Register::ESP), push_"
                << suffix << ")) return false;\n";
            return true;
        }

        case ir::Opcode::Pop: {
            if (!requireOperands(instruction, 1, error)) return false;
            out << "        const auto pop_" << suffix
                << " = state.memory.read32(state.reg(pes17::ir::Register::ESP));\n"
                << "        if (!pop_" << suffix << ") return false;\n";
            if (!emitWrite(out, instruction.operands[0], "*pop_" + suffix, error)) return false;
            out << "        state.reg(pes17::ir::Register::ESP) += 4u;\n";
            return true;
        }

        case ir::Opcode::Return:
            out << "        return true;\n";
            return true;

        case ir::Opcode::CallDirect:
        case ir::Opcode::CallIndirect: {
            if (!instruction.hasTarget) {
                out << "        // TODO: Call without target at 0x" << hexAddress(instruction.sourceAddress) << "\n";
                return true;
            }
            out << "        if (!pes17::execution::DispatchWin32Thunk(state, " << immediateExpr(instruction.target) << ")) {\n"
                << "            /* TODO: call direct recompiled function at " << hexAddress(instruction.target) << " */\n"
                << "        }\n";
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
        << "#include \"runtime/execution/machine_state.h\"\n"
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

    out << "    return false;\n}\n";
    result.success = true;
    result.source = out.str();
    return result;
}

}  // namespace pes17::codegen
