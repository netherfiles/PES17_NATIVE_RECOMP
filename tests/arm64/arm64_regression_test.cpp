// Teste de regressao ARM64 das funcoes recompiladas do PES 2017.
//
// O arnes monta um MachineState sobre memoria convidada sintetica, chama
// funcoes registradas estaticamente pelos objetos gerados e confere o estado.
// A lista kGeneratedAddresses e gerada por tools/arm64_validation a partir do
// corpus (generated/functions-corpus.tar.gz), de modo que o teste tambem
// verifica que todas as funcoes compiladas se registram no binario linkado.
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "addresses.h"

#include "runtime/execution/function_registry.h"
#include "runtime/execution/machine_state.h"
#include "runtime/win32/win32_bridge.h"

using pes17::execution::BindWin32Memory;
using pes17::execution::DispatchCall;
using pes17::execution::FindRecompiledFunction;
using pes17::execution::MachineState;
using pes17::ir::Register;

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    std::printf("[%s] %s\n", condition ? " OK " : "FAIL", what);
    if (!condition) ++failures;
}

} // namespace

int main() {
    // 80 MiB cobrindo 0x00400000..0x05400000 (imagem PE + pilha sintetica).
    MachineState state(0x00400000u, 0x05000000u);
    BindWin32Memory(state);
    std::printf("memoria convidada: base=0x%08x tamanho=%zu bytes\n\n",
                state.memory.base(), state.memory.size());

    // ---- Teste 1: 0x033743bc  "lea eax, [ecx + 0x18]; ret" ----
    {
        const auto fn = FindRecompiledFunction(0x033743bcu);
        check(fn != nullptr, "0x033743bc encontrada no function_registry");
        if (fn) {
            const std::uint32_t esp0 = 0x04000000u;
            state.reg(Register::ESP) = esp0;
            state.memory.write32(esp0, 0xdeadbeefu); // endereco de retorno
            state.reg(Register::ECX) = 0x1000u;
            state.reg(Register::EAX) = 0xffffffffu;
            const bool ok = fn(state);
            check(ok, "0x033743bc retornou true");
            check(state.reg(Register::EAX) == 0x1018u,
                  "0x033743bc: EAX == 0x00001018 (ecx 0x1000 + 0x18)");
            check(state.reg(Register::ESP) == esp0 + 4u,
                  "0x033743bc: ESP avancou 4 (ret consumiu o retorno)");
        }
    }

    // ---- Teste 2: 0x03618cc1  "ret" ----
    {
        const auto fn = FindRecompiledFunction(0x03618cc1u);
        check(fn != nullptr, "0x03618cc1 encontrada no function_registry");
        if (fn) {
            const std::uint32_t esp0 = 0x04000100u;
            state.reg(Register::ESP) = esp0;
            state.memory.write32(esp0, 0x11223344u);
            const bool ok = fn(state);
            check(ok, "0x03618cc1 retornou true");
            check(state.reg(Register::ESP) == esp0 + 4u,
                  "0x03618cc1: ESP == esp0 + 4");
        }
    }

    // ---- Teste 3: 0x043b9e5b  "and dword ptr [0x297bc50], 0" x2; ret ----
    //            exercita leitura/escrita de memoria do guest e flags.
    {
        const auto fn = FindRecompiledFunction(0x043b9e5bu);
        check(fn != nullptr, "0x043b9e5b encontrada no function_registry");
        if (fn) {
            const std::uint32_t esp0 = 0x04000200u;
            state.reg(Register::ESP) = esp0;
            state.memory.write32(esp0, 0x55667788u);
            state.memory.write32(0x297bc50u, 0xffffffffu);
            state.memory.write32(0x297bc54u, 0xffffffffu);
            state.flags.zf = false;
            const bool ok = fn(state);
            check(ok, "0x043b9e5b retornou true");
            const auto a = state.memory.read32(0x297bc50u);
            const auto b = state.memory.read32(0x297bc54u);
            check(a && *a == 0u, "0x043b9e5b: [0x297bc50] == 0 apos o AND");
            check(b && *b == 0u, "0x043b9e5b: [0x297bc54] == 0 apos o AND");
            check(state.flags.zf, "0x043b9e5b: ZF ligado pelo resultado zero");
            check(state.reg(Register::ESP) == esp0 + 4u,
                  "0x043b9e5b: ESP == esp0 + 4");
        }
    }

    // ---- Teste 4: DispatchCall alcanca uma funcao recompilada ----
    {
        const std::uint32_t esp0 = 0x04000300u;
        state.reg(Register::ESP) = esp0;
        state.memory.write32(esp0, 0xcafebabeu);
        state.reg(Register::ECX) = 0x2000u;
        const bool ok = DispatchCall(state, 0x033743bcu);
        check(ok, "DispatchCall(0x033743bc) retornou true");
        check(state.reg(Register::EAX) == 0x2018u,
              "DispatchCall(0x033743bc): EAX == 0x00002018");
        check(state.reg(Register::ESP) == esp0 + 4u,
              "DispatchCall(0x033743bc): ESP == esp0 + 4");
    }

    // ---- Teste 5: DispatchCall rejeita alvo desconhecido ----
    check(!DispatchCall(state, 0x0badf00du),
          "DispatchCall(0x0badf00d) retornou false (alvo inexistente)");

    // ---- Cobertura do registro: todas as funcoes geradas presentes ----
    {
        std::size_t registered = 0;
        for (std::size_t i = 0; i < kGeneratedCount; ++i) {
            if (FindRecompiledFunction(kGeneratedAddresses[i]) != nullptr) ++registered;
        }
        std::printf("registro: %zu/%zu funcoes geradas alcancaveis via FindRecompiledFunction\n",
                    registered, kGeneratedCount);
        check(registered == kGeneratedCount,
              "todas as funcoes geradas estao registradas no binario linkado");
    }

    std::printf("\nresultado: %d falha(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
