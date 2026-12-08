#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../execution/machine_state.h"
#include "pe_loader.h"

namespace pes17::pe {

// Resultado de uma tentativa REAL de transferir controle ao EntryPoint.
// Nada aqui e simulado: se nao houver codigo recompilado no endereco, a
// tentativa termina com a primeira falha concreta registrada.
struct EntryPointRun {
    bool ready = false;             // o portao liberou a execucao
    bool attempted = false;         // chegamos a transferir controle
    std::uint32_t entryPoint = 0;
    std::string entrySection;
    std::uint32_t firstBytes = 0;   // 4 primeiros bytes (prova do conteudo real)
    std::size_t tlsCallbacksRun = 0;
    bool hasRecompiledCode = false;
    bool dispatched = false;
    std::uint32_t finalEax = 0;
    std::uint32_t finalEsp = 0;
    std::uint32_t initialEsp = 0;
    std::vector<std::string> blockers;     // motivos para nao executar
    std::string firstFailure;              // primeira falha real observada
    std::vector<std::string> trace;        // passos executados, em ordem
};

// Prepara pilha/registradores/CRT e tenta despachar o EntryPoint recompilado.
// Nunca remove o portao: se evaluateEntryPointReadiness negar, nao executa.
EntryPointRun runEntryPoint(const PeLoadResult& load,
                            execution::MachineState& state,
                            const std::string& imagePath);

// Monta argc/argv/envp na pilha guest (convencao do CRT da Microsoft).
// Retorna o ESP inicial, ou 0 se a memoria for insuficiente.
std::uint32_t buildInitialStack(execution::MachineState& state,
                               const PeLoadResult& load,
                               const std::string& imagePath,
                               std::uint32_t* argcOut,
                               std::uint32_t* argvOut);

} // namespace pes17::pe
