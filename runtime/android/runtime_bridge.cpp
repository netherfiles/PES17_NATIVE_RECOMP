#include "runtime_bridge.h"

#include <cstdio>
#include <memory>

#include "execution/function_registry.h"
#include "execution/machine_state.h"
#include "win32/win32_bridge.h"

namespace pes17::android {

namespace {

std::unique_ptr<pes17::execution::MachineState> g_state;

} // namespace

bool initRuntime(std::uint32_t memoryBase, std::size_t memorySize) {
    if (g_state) return true;
    g_state = std::make_unique<pes17::execution::MachineState>(memoryBase, memorySize);
    pes17::execution::BindWin32Memory(*g_state);
    return true;
}

pes17::execution::MachineState* machineState() {
    return g_state.get();
}

bool findRecompiledFunction(std::uint32_t address) {
    return pes17::execution::FindRecompiledFunction(address) != nullptr;
}

bool dispatchCall(std::uint32_t target) {
    if (!g_state) return false;
    return pes17::execution::DispatchCall(*g_state, target);
}

std::uint32_t currentEax() {
    if (!g_state) return 0;
    return g_state->reg(pes17::ir::Register::EAX);
}

std::uint32_t currentEsp() {
    if (!g_state) return 0;
    return g_state->reg(pes17::ir::Register::ESP);
}

std::string runRecompiledSmokeTest() {
    if (!g_state) {
        if (!initRuntime()) return "ERRO: runtime nao inicializado.";
    }
    auto* state = g_state.get();
    const std::uint32_t base = state->memory.base();
    const std::uint32_t ecxBefore = 0x00001000u;
    const std::uint32_t espBefore = base + 0x1000u;
    // Endereço de retorno fictício válido na arena guest.
    state->memory.write32(espBefore, 0x00000000u);

    state->reg(pes17::ir::Register::ECX) = ecxBefore;
    state->reg(pes17::ir::Register::EAX) = 0u;
    state->reg(pes17::ir::Register::ESP) = espBefore;

    const bool found = findRecompiledFunction(0x033743bcu);
    const bool dispatched = pes17::execution::DispatchCall(*state, 0x033743bcu);
    const std::uint32_t eaxAfter = state->reg(pes17::ir::Register::EAX);
    const std::uint32_t espAfter = state->reg(pes17::ir::Register::ESP);

    const bool unknownDispatched = pes17::execution::DispatchCall(*state, 0x0badf00du);

    std::string report;
    report += "SMOKE TEST FUNCAO RECOMPILADA 0x033743bc\n";
    report += std::string("Funcao localizada no registry: ") + (found ? "SIM" : "NAO") + "\n";
    report += std::string("DispatchCall(0x033743bc): ") + (dispatched ? "true" : "false") + "\n";
    report += "EAX resultado: 0x" + [&]() {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%08x", eaxAfter);
        return std::string(buf);
    }() + " (esperado 0x00001018)\n";
    report += "ESP antes: 0x" + [&]() {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%08x", espBefore);
        return std::string(buf);
    }() + "  ESP depois: 0x" + [&]() {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%08x", espAfter);
        return std::string(buf);
    }() + " (avanco de " + std::to_string(espAfter - espBefore) + " bytes)\n";
    report += std::string("DispatchCall(0x0badf00d): ") + (unknownDispatched ? "true" : "false") + " (esperado false)\n";
    report += std::string("STATUS: ") +
        (found && dispatched && eaxAfter == 0x00001018u && (espAfter - espBefore) == 4u && !unknownDispatched
             ? "PASSOU"
             : "FALHOU") + "\n";
    return report;
}

} // namespace pes17::android