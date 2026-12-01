#include "machine_state.h"

#include <cstring>
#include <stdexcept>

namespace pes17::execution {

GuestMemory::GuestMemory(
    std::uint32_t baseAddress,
    std::size_t size)
    : baseAddress_(baseAddress),
      data_(size, 0) {
}

std::optional<std::size_t>
GuestMemory::offsetFor(
    std::uint32_t address,
    std::size_t size) const {

    if (address < baseAddress_)
        return std::nullopt;

    const std::uint64_t offset =
        static_cast<std::uint64_t>(address) -
        baseAddress_;

    if (offset > data_.size() || size > data_.size() - static_cast<std::size_t>(offset))
        return std::nullopt;

    return static_cast<std::size_t>(offset);
}

bool GuestMemory::contains(
    std::uint32_t address,
    std::size_t size) const {

    return offsetFor(address, size).has_value();
}

std::optional<std::uint8_t> GuestMemory::read8(std::uint32_t address) const {
    const auto offset = offsetFor(address, 1);
    if (!offset) return std::nullopt;
    return data_[*offset];
}

std::optional<std::uint16_t> GuestMemory::read16(std::uint32_t address) const {
    const auto offset = offsetFor(address, 2);
    if (!offset) return std::nullopt;
    return static_cast<std::uint16_t>(data_[*offset]) |
           (static_cast<std::uint16_t>(data_[*offset + 1]) << 8);
}

std::optional<std::uint32_t> GuestMemory::read32(std::uint32_t address) const {
    const auto offset = offsetFor(address, 4);
    if (!offset) return std::nullopt;
    return static_cast<std::uint32_t>(data_[*offset]) |
           (static_cast<std::uint32_t>(data_[*offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data_[*offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data_[*offset + 3]) << 24);
}

bool GuestMemory::write8(std::uint32_t address, std::uint8_t value) {
    const auto offset = offsetFor(address, 1);
    if (!offset) return false;
    data_[*offset] = value;
    return true;
}

bool GuestMemory::write16(std::uint32_t address, std::uint16_t value) {
    const auto offset = offsetFor(address, 2);
    if (!offset) return false;
    data_[*offset] = static_cast<std::uint8_t>(value);
    data_[*offset + 1] = static_cast<std::uint8_t>(value >> 8);
    return true;
}

bool GuestMemory::write32(std::uint32_t address, std::uint32_t value) {
    const auto offset = offsetFor(address, 4);
    if (!offset) return false;
    for (unsigned i = 0; i < 4; ++i)
        data_[*offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
    return true;
}

MachineState::MachineState(
    std::uint32_t memoryBase,
    std::size_t memorySize)
    : memory(memoryBase, memorySize) {
}

std::size_t MachineState::registerIndex(
    ir::Register reg) {

    switch (reg) {
        case ir::Register::EAX: return 0;
        case ir::Register::EBX: return 1;
        case ir::Register::ECX: return 2;
        case ir::Register::EDX: return 3;
        case ir::Register::ESI: return 4;
        case ir::Register::EDI: return 5;
        case ir::Register::EBP: return 6;
        case ir::Register::ESP: return 7;
        case ir::Register::AX: case ir::Register::AL: case ir::Register::AH: break;
        case ir::Register::BX: case ir::Register::BL: case ir::Register::BH: break;
        case ir::Register::CX: case ir::Register::CL: case ir::Register::CH: break;
        case ir::Register::DX: case ir::Register::DL: case ir::Register::DH: break;
        case ir::Register::SI: case ir::Register::DI: case ir::Register::BP: case ir::Register::SP: break;
        case ir::Register::None: break;
    }

    throw std::invalid_argument(
        "Invalid x86 register");
}

std::uint32_t& MachineState::reg(
    ir::Register reg) {

    return registers_[registerIndex(reg)];
}

std::uint32_t MachineState::reg(
    ir::Register reg) const {
    return registers_[registerIndex(reg)];
}

namespace {
struct RegisterSlice { std::size_t index; unsigned shift; unsigned width; };
RegisterSlice registerSlice(ir::Register reg) {
    using ir::Register;
    switch (reg) {
        case Register::EAX: return {0,0,32}; case Register::EBX: return {1,0,32};
        case Register::ECX: return {2,0,32}; case Register::EDX: return {3,0,32};
        case Register::ESI: return {4,0,32}; case Register::EDI: return {5,0,32};
        case Register::EBP: return {6,0,32}; case Register::ESP: return {7,0,32};
        case Register::AX: return {0,0,16}; case Register::BX: return {1,0,16};
        case Register::CX: return {2,0,16}; case Register::DX: return {3,0,16};
        case Register::SI: return {4,0,16}; case Register::DI: return {5,0,16};
        case Register::BP: return {6,0,16}; case Register::SP: return {7,0,16};
        case Register::AL: return {0,0,8}; case Register::AH: return {0,8,8};
        case Register::BL: return {1,0,8}; case Register::BH: return {1,8,8};
        case Register::CL: return {2,0,8}; case Register::CH: return {2,8,8};
        case Register::DL: return {3,0,8}; case Register::DH: return {3,8,8};
        case Register::None: break;
    }
    throw std::invalid_argument("Invalid x86 register slice");
}
}

std::optional<std::uint32_t> MachineState::readRegister(ir::Register reg, std::uint8_t width) const {
    const auto slice = registerSlice(reg);
    const unsigned bits = width ? width : slice.width;
    if (bits != 8 && bits != 16 && bits != 32) return std::nullopt;
    if (bits > slice.width) return std::nullopt;
    const std::uint32_t mask = bits == 32 ? 0xffffffffu : ((1u << bits) - 1u);
    return (registers_[slice.index] >> slice.shift) & mask;
}

bool MachineState::writeRegister(ir::Register reg, std::uint8_t width, std::uint32_t value) {
    const auto slice = registerSlice(reg);
    const unsigned bits = width ? width : slice.width;
    if ((bits != 8 && bits != 16 && bits != 32) || bits > slice.width) return false;
    const std::uint32_t valueMask = bits == 32 ? 0xffffffffu : ((1u << bits) - 1u);
    const std::uint32_t mask = valueMask << slice.shift;
    registers_[slice.index] = (registers_[slice.index] & ~mask) | ((value & valueMask) << slice.shift);
    return true;
}

}
