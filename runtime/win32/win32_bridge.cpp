#include "win32_bridge.h"

// CORREÇÃO AQUI: Apontando para a pasta execution
#include "../execution/function_registry.h"
#include "../execution/machine_state.h"
#include "win32_abi.h"
#include "win32_com.h"

namespace pes17::execution {

namespace {

MachineState* g_boundState = nullptr;

std::uint32_t GuestEaxImpl() {
    return g_boundState ? g_boundState->reg(ir::Register::EAX) : 0u;
}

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
    // (GuestEaxImpl usa g_boundState; declarado antes de ser usado.)
    // Win32_ConfigureGuestMemory espera o ponteiro HOST do primeiro byte da
    // janela guest (guest_lo) e calcula host = hostBase + (guest - guest_lo).
    // Passar (data() - base) aqui deslocava toda a memoria guest pelo ImageBase.
    auto& mem = state.memory;
    const std::uintptr_t first = reinterpret_cast<std::uintptr_t>(mem.data());
    Win32_ConfigureGuestMemory(reinterpret_cast<void*>(first), mem.base(),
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
    Win32_SetGuestResultHook(&GuestEaxImpl);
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
    // ST(0) e o registrador de retorno de double no x86: expomos o topo da pilha
    // x87 ao thunk e, se ele escreveu, devolvemos o valor ao MachineState.
    cpu.st0 = state.fpu(0);
    const bool dispatched = Win32_DispatchThunk(cpu, target);
    if (dispatched) {
        // O thunk roda sobre copias: sem devolver EAX/EDX/ESP o resultado da
        // funcao Win32 (e a pilha limpa pelo stdcall) era descartado.
        state.reg(ir::Register::EAX) = cpu.eax;
        state.reg(ir::Register::EDX) = cpu.edx;
        state.reg(ir::Register::ESP) = cpu.esp;
        if (cpu.st0Set) state.fpu(0) = cpu.st0;
    }
    return dispatched;
}

} // namespace pes17::execution
