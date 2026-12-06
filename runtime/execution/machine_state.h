#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "../ir/operand.h"

namespace pes17::execution {

struct Flags {
    bool zf = false;
    bool cf = false;
    bool sf = false;
    bool of = false;
    bool pf = false;
    bool df = false;
    bool af = false;
};

class GuestMemory {
public:
    GuestMemory(std::uint32_t baseAddress, std::size_t size);

    std::uint32_t baseAddress() const { return baseAddress_; }

    // Métodos para a ponte Win32
    std::uint32_t base() const { return baseAddress_; }
    std::uint8_t* data() { return data_.data(); }
    const std::uint8_t* data() const { return data_.data(); }

    std::size_t size() const { return data_.size(); }
    bool contains(std::uint32_t address, std::size_t size) const;
    std::optional<std::uint8_t> read8(std::uint32_t address) const;
    std::optional<std::uint16_t> read16(std::uint32_t address) const;
    std::optional<std::uint32_t> read32(std::uint32_t address) const;
    std::optional<std::uint64_t> read64(std::uint32_t address) const;
    bool write8(std::uint32_t address, std::uint8_t value);
    bool write16(std::uint32_t address, std::uint16_t value);
    bool write32(std::uint32_t address, std::uint32_t value);
    bool write64(std::uint32_t address, std::uint64_t value);

private:
    std::optional<std::size_t> offsetFor(std::uint32_t address, std::size_t size) const;
    std::uint32_t baseAddress_ = 0;
    std::vector<std::uint8_t> data_;
};

class MachineState {
public:
    MachineState(std::uint32_t memoryBase, std::size_t memorySize);

    std::uint32_t& reg(ir::Register reg);
    std::uint32_t reg(ir::Register reg) const;
    long double& fpu(std::size_t logicalIndex);
    long double fpu(std::size_t logicalIndex) const;
    void pushFpu(long double value);
    void popFpu();

    // SSE register lanes (4 x 32 bits per XMM register).
    std::array<std::uint32_t, 4>& xmm(std::size_t index);
    const std::array<std::uint32_t, 4>& xmm(std::size_t index) const;

    Flags flags;
    GuestMemory memory;

    // x87 status word (C0..C3 live in bits 8, 9, 10 and 14).
    std::uint16_t fpuStatus = 0;
    // x87 control word (default: all exceptions masked, 64-bit precision).
    std::uint16_t fpuControl = 0x037fu;
    // Monotonic counter backing RDTSC.
    std::uint64_t timestampCounter = 0;

private:
    static std::size_t registerIndex(ir::Register reg);
    std::array<std::uint32_t, 9> registers_{};
    std::array<long double, 8> fpuRegisters_{};
    std::array<std::array<std::uint32_t, 4>, 8> xmmRegisters_{};
    std::uint8_t fpuTop_ = 0;
};

} // namespace pes17::execution
