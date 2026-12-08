#include "runtime_bridge.h"

#include <cstdio>
#include <memory>
#include <string>

#include "execution/function_registry.h"
#include "execution/machine_state.h"
#include "pe/pe_image.h"
#include "pe/pe_loader.h"
#include "pe/entry_point.h"
#include "win32/win32_bridge.h"
#include "bat/bat_initializer.h"
extern "C" std::uint32_t Win32_ResolveImport(const char* dll, const char* name);
extern "C" std::uint32_t Win32_ResolveImportOrdinal(const char* dll, std::uint16_t ordinal);
extern "C" void Win32_SetupGuestArguments(const char* exePath);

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

std::string loadPeExecutable(const std::string& path) {
    if (!g_state) {
        if (!initRuntime()) return "ERRO: runtime nao inicializado.";
    }
    pes17::PeImage pe;
    if (!pe.load(path)) {
        return std::string("ERRO: falha ao carregar PE: ") + pe.error();
    }
    if (pe.machine() != 0x014c) {
        return "ERRO: machine invalido (esperado 0x014c).";
    }
    if (pe.optionalMagic() != 0x10b) {
        return "ERRO: nao e PE32 (magic != 0x10b).";
    }

    auto* state = g_state.get();
    Win32_SetupGuestArguments(path.c_str());
    pes17::pe::PeLoader loader;
    pes17::pe::PeLoader::ImportResolver resolver =
        [](const std::string& dll, const std::string& name, std::uint16_t ord, bool byOrd) {
            if (byOrd) return Win32_ResolveImportOrdinal(dll.c_str(), ord);
            return Win32_ResolveImport(dll.c_str(), name.c_str());
        };
    auto res = loader.load(pe, state->memory, resolver, true);

    std::string report;
    report += "PE LOADER\n";
    report += std::string("status: ") + (res.success ? "OK" : "FALHA") + "\n";
    report += "imageBase: 0x" + [&](){ char b[16]; std::snprintf(b,16,"%08x",res.imageBase); return std::string(b); }() + "\n";
    report += "entryPoint: 0x" + [&](){ char b[16]; std::snprintf(b,16,"%08x",res.entryPoint); return std::string(b); }() + "\n";
    report += "sizeOfImage: 0x" + [&](){ char b[16]; std::snprintf(b,16,"%08x",res.sizeOfImage); return std::string(b); }() + "\n";
    report += "secoes mapeadas: " + std::to_string(res.sections.size()) + "\n";
    report += "imports totais: " + std::to_string(res.imports.size()) + "\n";
    std::size_t rr = 0, uu = 0;
    for (const auto& im : res.imports) { if (im.thunk) ++rr; else ++uu; }
    report += "imports resolvidos: " + std::to_string(rr) + "\n";
    report += "imports nao resolvidos: " + std::to_string(uu) + "\n";
    report += std::string("allImportsResolved: ") + (res.allImportsResolved ? "true" : "false") + "\n";
    for (const auto& e : res.errors) report += std::string("erro: ") + e + "\n";
    // List up to 10 unresolved DLLs summary
    return report;
}

std::string attemptEntryPoint(const std::string& path) {
    if (!g_state && !initRuntime()) return "ERRO: runtime nao inicializado.";
    pes17::PeImage pe;
    if (!pe.load(path)) return std::string("ERRO: falha ao carregar PE: ") + pe.error();

    auto* state = g_state.get();
    Win32_SetupGuestArguments(path.c_str());
    pes17::pe::PeLoader loader;
    pes17::pe::PeLoader::ImportResolver resolver =
        [](const std::string& dll, const std::string& name, std::uint16_t ord, bool byOrd) {
            if (byOrd) return Win32_ResolveImportOrdinal(dll.c_str(), ord);
            return Win32_ResolveImport(dll.c_str(), name.c_str());
        };
    const auto load = loader.load(pe, state->memory, resolver, true);

    std::string report = "AUDITORIA DO LOADER\n";
    report += "imagem: " + path + "\n";
    report += "imageBase: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",load.imageBase); return std::string(b); }() + "\n";
    report += "sizeOfImage: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",load.sizeOfImage); return std::string(b); }() + "\n";
    report += "EntryPoint: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",load.entryPoint); return std::string(b); }()
            + " (secao " + load.entrySectionName + ")\n";
    std::size_t resolved = 0, unresolved = 0;
    for (const auto& im : load.imports) { if (im.thunk) ++resolved; else ++unresolved; }
    report += "imports: " + std::to_string(load.imports.size()) + " (resolvidos " +
              std::to_string(resolved) + ", pendentes " + std::to_string(unresolved) + ")\n";
    report += std::string("TLS: ") + (load.hasTls ? "presente" : "ausente") + " (" +
              std::to_string(load.tlsCallbacks.size()) + " callback(s))\n";
    report += std::string("relocacoes aplicadas: ") + (load.relocationsOk ? "sim" : "nao") + "\n";
    for (const auto& note : load.auditNotes) report += "nota: " + note + "\n";

    const auto run = pes17::pe::runEntryPoint(load, *state, path);
    report += "\nEXECUCAO DO ENTRYPOINT\n";
    report += std::string("portao liberado: ") + (run.ready ? "SIM" : "NAO") + "\n";
    report += std::string("transferencia tentada: ") + (run.attempted ? "SIM" : "NAO") + "\n";
    report += std::string("codigo recompilado no EP: ") + (run.hasRecompiledCode ? "SIM" : "NAO") + "\n";
    report += "bytes iniciais do EP: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",run.firstBytes); return std::string(b); }() + "\n";
    if (run.initialEsp) report += "ESP inicial: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",run.initialEsp); return std::string(b); }() + "\n";
    if (run.attempted) {
        report += "EAX final: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",run.finalEax); return std::string(b); }() + "\n";
        report += "ESP final: 0x" + [&]{ char b[16]; std::snprintf(b,16,"%08x",run.finalEsp); return std::string(b); }() + "\n";
    }
    for (const auto& t : run.trace) report += "passo: " + t + "\n";
    for (const auto& b : run.blockers) report += "bloqueio: " + b + "\n";
    if (!run.firstFailure.empty()) report += "PRIMEIRA FALHA REAL: " + run.firstFailure + "\n";
    return report;
}

std::string prepareBatWorkingDirectory(const std::string& batPath) {
    pes17::bat::BatPlan plan = pes17::bat::loadBatFile(batPath);
    std::string err;
    bool ok = pes17::bat::prepareWorkingDirectory(plan, &err);
    std::string report = pes17::bat::renderReport(plan);
    if (!ok) report += std::string("PREP ERROR: ") + err + "\n";
    else report += "PREP: OK\n";
    report += "launch: " + pes17::bat::buildLaunchCommand(plan) + "\n";
    return report;
}

} // namespace pes17::android