#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "execution/machine_state.h"

namespace pes17::android {

// Inicializa o runtime global (MachineState) com a arena de memória guest.
// Idempotente: chamadas subsequentes não recriam o estado.
bool initRuntime(std::uint32_t memoryBase = 0x00400000u,
                 std::size_t memorySize = 0x07000000u);

// Ponteiro para o MachineState global (nullptr se não inicializado).
pes17::execution::MachineState* machineState();

// Executa o smoke test da função recompilada 0x033743bc e retorna relatório textual.
std::string runRecompiledSmokeTest();

// Consulta o registry de funções recompiladas.
bool findRecompiledFunction(std::uint32_t address);

// Dispara DispatchCall sobre o estado global.
bool dispatchCall(std::uint32_t target);

std::uint32_t currentEax();
std::uint32_t currentEsp();

// Carrega um executável PE32 em memória guest e retorna relatório textual.
std::string loadPeExecutable(const std::string& path);

// Prepara o diretório de trabalho a partir de um arquivo BAT do PES 2017.
std::string prepareBatWorkingDirectory(const std::string& batPath);

// Auditoria completa do loader + tentativa REAL de transferir controle ao
// EntryPoint. O portao de seguranca continua valendo.
std::string attemptEntryPoint(const std::string& path);

} // namespace pes17::android