// ============================================================================
// entry_point.cpp - Transferencia REAL de controle para o EntryPoint
//
// Regras desta implementacao:
//   * o portao (evaluateEntryPointReadiness) nao e contornado: se ele negar,
//     nenhum byte do jogo e executado;
//   * se o endereco do EntryPoint nao tiver funcao recompilada, a tentativa
//     termina com essa falha concreta em vez de "executar" um stub;
//   * tudo que aparece em EntryPointRun vem de estado observado (registradores,
//     bytes da imagem, retorno de DispatchCall).
// ============================================================================

#include "entry_point.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "../execution/function_registry.h"
#include "../execution/machine_state.h"

namespace pes17::pe {

namespace {

constexpr std::uint32_t kStackReserve = 0x00040000u;   // 256 KiB
constexpr std::uint32_t kDllProcessAttach = 1;

std::string Hex(std::uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08x", v);
    return std::string(buf);
}

// Escreve uma string ANSI na pilha guest e devolve o endereco dela.
std::uint32_t PushString(execution::MachineState& state, std::uint32_t& sp, const std::string& text) {
    const std::uint32_t bytes = static_cast<std::uint32_t>(text.size() + 1);
    sp -= bytes;
    sp &= ~3u;
    for (std::uint32_t i = 0; i < bytes; ++i)
        state.memory.write8(sp + i, static_cast<std::uint8_t>(text[i]));
    return sp;
}

} // namespace

std::uint32_t buildInitialStack(execution::MachineState& state,
                               const PeLoadResult& load,
                               const std::string& imagePath,
                               std::uint32_t* argcOut,
                               std::uint32_t* argvOut) {
    const std::uint64_t memEnd = static_cast<std::uint64_t>(state.memory.base()) + state.memory.size();
    const std::uint64_t imageEnd = static_cast<std::uint64_t>(state.memory.base()) + load.sizeOfImage;
    std::uint64_t top = memEnd - 0x100u;
    if (imageEnd + kStackReserve + 0x1000u < top) top = imageEnd + kStackReserve + 0x1000u;
    if (top > memEnd || top <= state.memory.base()) return 0;
    std::uint32_t sp = static_cast<std::uint32_t>(top) & ~0xFu;

    // argv[0] = caminho da imagem (como o CRT do Windows faria).
    const std::string exe = imagePath.empty() ? std::string("pes2013.exe") : imagePath;
    const std::uint32_t argv0 = PushString(state, sp, exe);
    const std::uint32_t envp0 = PushString(state, sp, std::string());

    // Array de ponteiros: argv[1] = nullptr, envp vazio.
    sp -= 4;
    state.memory.write32(sp, 0);                   // envp[0]
    const std::uint32_t envpArray = sp;
    sp -= 8;
    state.memory.write32(sp, argv0);               // argv[0]
    state.memory.write32(sp + 4, 0);               // argv[1] = nullptr
    const std::uint32_t argvArray = sp;

    // Endereco de retorno do EntryPoint: 0 (nunca deve retornar; se retornar,
    // o dispatcher falha em vez de pular para lixo).
    sp -= 4;
    state.memory.write32(sp, 0);
    // Argumentos do CRT: argc, argv, envp (msvcrt chama main a partir daqui).
    sp -= 12;
    state.memory.write32(sp + 0, 1u);
    state.memory.write32(sp + 4, argvArray);
    state.memory.write32(sp + 8, envpArray);

    if (argcOut) *argcOut = 1;
    if (argvOut) *argvOut = argvArray;
    return sp;
}

EntryPointRun runEntryPoint(const PeLoadResult& load,
                            execution::MachineState& state,
                            const std::string& imagePath) {
    EntryPointRun run;
    run.entryPoint = load.entryPoint;
    run.entrySection = load.entrySectionName;
    if (load.protectionDetected) {
        run.trace.push_back(
            "imagem protegida (WinLicense/Themida): EntryPoint em .link; o codigo do jogo "
            "nao existe em forma x86 executavel sem unpack");
    }

    if (state.memory.contains(load.entryPoint, 4)) {
        const auto bytes = state.memory.read32(load.entryPoint);
        run.firstBytes = bytes.value_or(0u);
    }

    const EntryPointReadiness readiness = evaluateEntryPointReadiness(load);
    run.ready = readiness.canExecute;
    if (!readiness.canExecute) {
        if (readiness.unresolvedEssential > 0) {
            std::string blocker = "import essencial pendente: " + readiness.blockerDll + "!";
            blocker += readiness.blockerByOrdinal ? ("#" + std::to_string(readiness.blockerOrdinal))
                                                  : readiness.blockerName;
            blocker += " (" + std::to_string(readiness.unresolvedEssential) + " no total)";
            run.blockers.push_back(blocker);
        }
        for (const auto& b : readiness.environmentBlockers) run.blockers.push_back(b);
        if (run.blockers.empty()) run.blockers.push_back("ambiente nao consistente");
        run.firstFailure = run.blockers.front();
        run.trace.push_back("portao negou a execucao");
        return run;
    }

    // --- Pilha e registradores iniciais ---
    std::uint32_t argc = 0, argv = 0;
    const std::uint32_t esp = buildInitialStack(state, load, imagePath, &argc, &argv);
    if (esp == 0) {
        run.blockers.push_back("memoria guest insuficiente para a pilha inicial");
        run.firstFailure = run.blockers.front();
        return run;
    }
    run.initialEsp = esp;
    run.trace.push_back("pilha montada em " + Hex(esp) + " (argc=1, argv=" + Hex(argv) + ")");

    state.reg(ir::Register::ESP) = esp;
    state.reg(ir::Register::EBP) = 0;
    state.reg(ir::Register::EAX) = 0;
    state.reg(ir::Register::EBX) = 0;
    state.reg(ir::Register::ECX) = 0;
    state.reg(ir::Register::EDX) = 0;
    state.reg(ir::Register::ESI) = 0;
    state.reg(ir::Register::EDI) = 0;

    // --- Callbacks TLS (DLL_PROCESS_ATTACH), antes do EntryPoint ---
    for (std::uint32_t cb : load.tlsCallbacks) {
        if (!execution::FindRecompiledFunction(cb)) {
            run.trace.push_back("TLS callback " + Hex(cb) + ": sem codigo recompilado (ignorado)");
            continue;
        }
        const std::uint32_t args[3] = {load.imageBase, kDllProcessAttach, 0};
        if (execution::DispatchCall(state, cb)) {
            ++run.tlsCallbacksRun;
            run.trace.push_back("TLS callback " + Hex(cb) + " executado");
        } else {
            run.trace.push_back("TLS callback " + Hex(cb) + ": falha no dispatch");
        }
        state.reg(ir::Register::ESP) = esp;   // o CRT ainda nao rodou: pilha intacta
    }

    // --- Transferencia de controle ---
    run.hasRecompiledCode = execution::FindRecompiledFunction(load.entryPoint) != nullptr;
    if (!run.hasRecompiledCode) {
        run.firstFailure = "nenhuma funcao recompilada registrada em " + Hex(load.entryPoint) +
                           " (secao " + run.entrySection + ")";
        run.trace.push_back("transferencia NAO realizada: " + run.firstFailure);
        return run;
    }

    run.attempted = true;
    run.dispatched = execution::DispatchCall(state, load.entryPoint);
    run.finalEax = state.reg(ir::Register::EAX);
    run.finalEsp = state.reg(ir::Register::ESP);
    if (!run.dispatched) {
        run.firstFailure = "DispatchCall(" + Hex(load.entryPoint) + ") falhou";
    } else {
        run.trace.push_back("EntryPoint executado; EAX=" + Hex(run.finalEax) +
                            " ESP=" + Hex(run.finalEsp));
    }
    return run;
}

} // namespace pes17::pe
