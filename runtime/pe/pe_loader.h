#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../execution/machine_state.h"
#include "../pe/pe_image.h"

namespace pes17::pe {

struct PeMappedSection {
    std::string name;
    std::uint32_t rva = 0;
    std::uint32_t virtualSize = 0;
    std::uint32_t rawSize = 0;
    std::uint32_t address = 0; // guest address (imageBase + rva)
};

struct PeResolvedImport {
    std::string dll;
    std::string name;       // empty if by ordinal
    std::uint16_t ordinal = 0;
    bool byOrdinal = false;
    std::uint32_t iatAddress = 0; // guest address of the IAT slot
    std::uint32_t thunk = 0;      // resolved thunk address (0 = unresolved)
};

struct PeLoadResult {
    bool success = false;
    bool allImportsResolved = false;
    std::uint32_t imageBase = 0;
    std::uint32_t entryPoint = 0; // guest virtual address
    std::uint32_t sizeOfImage = 0;      // OptionalHeader.SizeOfImage (nao inferido)
    std::uint32_t sizeOfHeaders = 0;
    std::uint32_t sectionAlignment = 0;
    std::uint32_t fileAlignment = 0;
    std::uint32_t subsystem = 0;
    std::uint32_t dllCharacteristics = 0;
    std::uint32_t numberOfRvaAndSizes = 0;
    std::uint32_t relocationDelta = 0;   // memory.base() - imageBase
    std::uint32_t relocationCount = 0;
    std::string entrySectionName;
    bool entryInExecutableSection = false;
    bool imageFitsMemory = false;
    bool relocationsOk = false;
    bool tlsConsistent = true;
    bool protectionDetected = false;   // marcas de WinLicense/Themida no arquivo

    // TLS (DataDirectory[9])
    bool hasTls = false;
    std::uint32_t tlsIndexVa = 0;
    std::uint32_t tlsCallbackArrayVa = 0;
    std::vector<std::uint32_t> tlsCallbacks;

    std::vector<PeMappedSection> sections;
    std::vector<PeResolvedImport> imports;
    std::vector<std::string> errors;
    std::vector<std::string> auditNotes;   // observacoes da auditoria do loader
    std::string error; // primary error
};

struct EntryPointReadiness {
    bool canExecute = false;
    bool blockerByOrdinal = false;
    std::uint16_t blockerOrdinal = 0;
    std::string blockerDll;
    std::string blockerName;
    std::size_t unresolvedEssential = 0;
    std::vector<std::string> environmentBlockers;   // PE/loader inconsistentes
};

// Decide se o EntryPoint pode ser executado. Só retorna canExecute=true se
// todas as DLLs essenciais do caminho de inicialização estiverem resolvidas.
EntryPointReadiness evaluateEntryPointReadiness(const PeLoadResult& result);

class PeLoader {
public:
    // Resolver returns a thunk address (or 0 if unsupported).
    using ImportResolver = std::function<std::uint32_t(const std::string& dll,
                                                       const std::string& name,
                                                       std::uint16_t ordinal,
                                                       bool byOrdinal)>;

    // Loads `pe` into `memory`. `memory.base()` must equal pe.imageBase()
    // (or the loader applies relocations for the delta).
    PeLoadResult load(const PeImage& pe,
                      execution::GuestMemory& memory,
                      const ImportResolver& resolver,
                      bool applyRelocations = true) const;
};

} // namespace pes17::pe
