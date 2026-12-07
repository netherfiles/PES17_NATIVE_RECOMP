#include "win32_bridge.h"

// CORREÇÃO AQUI: Apontando para a pasta execution
#include "../execution/function_registry.h"
#include "../execution/machine_state.h"
#include "win32_abi.h"
#include "win32_com.h"

namespace pes17::execution {

namespace {

MachineState* g_boundState = nullptr;

// Chama uma funcao guest a partir do host (callbacks de enumeracao COM).
// Monta os argumentos e um endereco de retorno na pilha guest, despacha e
// restaura ESP: o codigo recompilado consome o retorno, nao os argumentos.
bool CallGuestImpl(std::uint32_t target, const std::uint32_t* args, std::uint32_t nargs) {
    MachineState* state = g_boundState;
    if (!state || !target) return false;
    if (nargs && !args) return false;

    const std::uint32_t savedEsp = state->reg(ir::Register::ESP);
    std::uint32_t esp = savedEsp;
    for (std::uint32_t i = nargs; i > 0; --i) {
        esp -= 4u;
        state->memory.write32(esp, args[i - 1u]);
    }
    esp -= 4u;
    state->memory.write32(esp, 0u);   // retorno: nunca executado (a funcao le e avanca ESP)
    state->reg(ir::Register::ESP) = esp;

    const bool dispatched = DispatchCall(*state, target);
    state->reg(ir::Register::ESP) = savedEsp;
    return dispatched;
}

} // namespace

void BindWin32Memory(MachineState& state) {
    // host = hostBase + guest  =>  hostBase = (ponteiro do 1o byte) - (endereço guest do 1o byte).
    // Aritmética em uintptr_t: hostBase pode ser "negativo"; o wrap é intencional e correto.
    auto& mem = state.memory;
    const std::uintptr_t first = reinterpret_cast<std::uintptr_t>(mem.data());
    const std::uintptr_t hostBase = first - static_cast<std::uintptr_t>(mem.base());
    Win32_ConfigureGuestMemory(reinterpret_cast<void*>(hostBase), mem.base(),
                               static_cast<std::uint64_t>(mem.base()) + mem.size());

    // Heap guest dos objetos COM: 7 MiB no topo da memoria, com 1 MiB de guarda.
    // Precisa ficar dentro da memoria do MachineState porque o codigo recompilado
    // so enxerga essa memoria (o arena do VirtualAlloc fica fora do range guest).
    if (!Win32_GuestHeapConfigured()) {
        constexpr std::uint64_t kHeapSize = 0x00700000u;
        constexpr std::uint64_t kGuard = 0x00100000u;
        const std::uint64_t hi = static_cast<std::uint64_t>(mem.base()) + mem.size();
        if (hi >= mem.base() && hi - mem.base() > kHeapSize + kGuard) {
            Win32_GuestHeapConfigure(static_cast<std::uint32_t>(hi - kHeapSize - kGuard),
                                     static_cast<std::uint32_t>(kHeapSize));
        } else {
            Win32_Log("Win32: memoria guest pequena demais para o heap COM (%zu bytes)", mem.size());
        }
    }

    g_boundState = &state;
    Win32_SetGuestCallHook(&CallGuestImpl);
}

bool DispatchWin32Thunk(MachineState& state, std::uint32_t target) {
    // View de 3 referências aos registradores REAIS: nada é copiado e nada precisa ser devolvido.
    // GuestCPU tem os campos na ordem {eax, ecx, edx, ebx, esp, ebp, esi, edi}; inicializar
    // por agregado colocava ESP no campo edx e deixava esp = 0 (todo thunk lia argumentos
    // do endereço zero). Os campos sao atribuidos por nome.
    GuestCPU cpu;
    cpu.eax = state.reg(ir::Register::EAX);
    cpu.edx = state.reg(ir::Register::EDX);
    cpu.esp = state.reg(ir::Register::ESP);
    return Win32_DispatchThunk(cpu, target);
}

} // namespace pes17::execution
