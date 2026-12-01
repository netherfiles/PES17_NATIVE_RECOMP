#include "machine_state_test.h"

#include <cstdint>
#include <iostream>

#include "machine_state.h"

namespace pes17::execution {

bool runMachineStateSelfTest() {
    constexpr std::uint32_t base = 0x10000000;
    constexpr std::size_t size = 0x1000;
    constexpr std::uint32_t address = base + 0x20;
    constexpr std::uint32_t expected = 0x12345678;

    MachineState state(base, size);

    state.reg(ir::Register::EAX) = 0x11223344;
    state.reg(ir::Register::ECX) = address;

    if (state.reg(ir::Register::EAX) != 0x11223344) {
        std::cout << "MachineState test: EAX FAILED\n";
        return false;
    }

    if (!state.memory.write32(address, expected)) {
        std::cout << "MachineState test: write32 FAILED\n";
        return false;
    }

    const auto value = state.memory.read32(address);

    if (!value || *value != expected) {
        std::cout << "MachineState test: read32 FAILED\n";
        return false;
    }

    if (state.memory.read32(base + size)) {
        std::cout << "MachineState test: bounds FAILED\n";
        return false;
    }

    // x86 subregister writes must preserve unaffected bits.
    state.reg(ir::Register::EAX) = 0x11223344u;
    if (!state.writeRegister(ir::Register::AL, 8, 0xaau) ||
        state.reg(ir::Register::EAX) != 0x112233aau) {
        std::cout << "MachineState test: AL write FAILED\\n";
        return false;
    }
    if (!state.writeRegister(ir::Register::AH, 8, 0xbbu) ||
        state.reg(ir::Register::EAX) != 0x1122bbaau) {
        std::cout << "MachineState test: AH write FAILED\\n";
        return false;
    }
    if (!state.writeRegister(ir::Register::AX, 16, 0xccddu) ||
        state.reg(ir::Register::EAX) != 0x1122ccddu) {
        std::cout << "MachineState test: AX write FAILED\\n";
        return false;
    }
    const auto ah = state.readRegister(ir::Register::AH, 8);
    if (!ah || *ah != 0xccu) {
        std::cout << "MachineState test: AH read FAILED\\n";
        return false;
    }

    // Guest memory is little-endian and supports byte/word accesses.
    if (!state.memory.write8(address + 8, 0x5au) ||
        !state.memory.write16(address + 10, 0x1234u)) {
        std::cout << "MachineState test: narrow write FAILED\\n";
        return false;
    }
    const auto byteValue = state.memory.read8(address + 8);
    const auto wordValue = state.memory.read16(address + 10);
    if (!byteValue || *byteValue != 0x5au ||
        !wordValue || *wordValue != 0x1234u) {
        std::cout << "MachineState test: narrow read FAILED\\n";
        return false;
    }

    state.flags.zf = true;

    if (!state.flags.zf) {
        std::cout << "MachineState test: ZF FAILED\n";
        return false;
    }

    std::cout << "MachineState self-test: PASS\n";
    std::cout << "  EAX    = 0x"
              << std::hex
              << state.reg(ir::Register::EAX)
              << '\n';

    std::cout << "  memory = 0x"
              << *value
              << '\n';

    std::cout << std::dec;
    return true;
}

}
