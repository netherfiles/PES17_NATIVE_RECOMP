#pragma once

#include <cstdint>
#include <string>

namespace pes17::ir {

enum class OperandKind {
    None,
    Register,
    Immediate,
    Memory,
    FpuRegister
};

enum class Register {
    None,
    EAX,
    EBX,
    ECX,
    EDX,
    ESI,
    EDI,
    EBP,
    ESP,
    // SSE registers (128 bits each). Only used by the vector move opcodes for now.
    XMM0,
    XMM1,
    XMM2,
    XMM3,
    XMM4,
    XMM5,
    XMM6,
    XMM7
};

inline bool isXmmRegister(Register reg) {
    return reg >= Register::XMM0 && reg <= Register::XMM7;
}

inline std::uint8_t xmmIndex(Register reg) {
    return static_cast<std::uint8_t>(
        static_cast<unsigned>(reg) - static_cast<unsigned>(Register::XMM0));
}

struct MemoryOperand {
    Register base = Register::None;
    Register index = Register::None;
    std::uint8_t scale = 1;
    std::int64_t displacement = 0;
    std::uint8_t width = 0;
};

struct Operand {
    OperandKind kind = OperandKind::None;

    Register reg = Register::None;
    std::uint8_t regBitOffset = 0;
    std::uint8_t fpuIndex = 0;
    std::int64_t immediate = 0;
    MemoryOperand memory;

    std::uint8_t width = 0;
};

const char* registerName(Register reg);
std::string operandToString(const Operand& operand);

}
