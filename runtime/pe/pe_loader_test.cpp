#include "pe_loader.h"
#include "pe_image.h"

#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" uint32_t Win32_ResolveImport(const char* dll, const char* name);

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <pe.exe>\n", argv[0]);
        return 1;
    }
    pes17::PeImage pe;
    if (!pe.load(argv[1])) {
        std::fprintf(stderr, "PE load failed: %s\n", pe.error().c_str());
        return 2;
    }
    if (pe.machine() != 0x014c) {
        std::fprintf(stderr, "bad machine 0x%x\n", pe.machine());
        return 3;
    }

    // Guest memory covering the whole image (base = ImageBase).
    pes17::execution::GuestMemory mem(pe.imageBase(), 0x07000000);
    pes17::pe::PeLoader loader;
    pes17::pe::PeLoader::ImportResolver resolver =
        [](const std::string& dll, const std::string& name, std::uint16_t ord, bool byOrd) {
            if (byOrd) return 0u; // ordinals not resolved by name table here
            return Win32_ResolveImport(dll.c_str(), name.c_str());
        };
    auto res = loader.load(pe, mem, resolver, true);

    std::printf("PE loader result:\n");
    std::printf("  success            = %s\n", res.success ? "true" : "false");
    std::printf("  allImportsResolved = %s\n", res.allImportsResolved ? "true" : "false");
    std::printf("  imageBase          = 0x%08x\n", res.imageBase);
    std::printf("  entryPoint         = 0x%08x\n", res.entryPoint);
    std::printf("  sizeOfImage        = 0x%08x\n", res.sizeOfImage);
    std::printf("  sections mapped    = %zu\n", res.sections.size());
    for (const auto& s : res.sections) {
        std::printf("    %-8s rva=0x%08x vsize=0x%08x addr=0x%08x\n",
                    s.name.c_str(), s.rva, s.virtualSize, s.address);
    }
    std::printf("  imports total      = %zu\n", res.imports.size());
    std::size_t resolved = 0, unresolved = 0;
    for (const auto& im : res.imports) {
        if (im.thunk) ++resolved; else ++unresolved;
    }
    std::printf("  imports resolved   = %zu\n", resolved);
    std::printf("  imports unresolved = %zu\n", unresolved);

    auto readiness = pes17::pe::evaluateEntryPointReadiness(res);
    std::printf("  entryPoint canExecute = %s\n", readiness.canExecute ? "true" : "false");
    std::printf("  essential unresolved  = %zu\n", readiness.unresolvedEssential);
    if (!readiness.canExecute) {
        if (readiness.blockerByOrdinal)
            std::printf("  first blocker         = %s!ordinal#%u\n", readiness.blockerDll.c_str(), readiness.blockerOrdinal);
        else
            std::printf("  first blocker         = %s!%s\n", readiness.blockerDll.c_str(), readiness.blockerName.c_str());
    }
    // Show first few unresolved
    int shown = 0;
    for (const auto& im : res.imports) {
        if (!im.thunk && shown < 20) {
            if (im.byOrdinal) std::printf("    UNRESOLVED: %s!ordinal#%u\n", im.dll.c_str(), im.ordinal);
            else std::printf("    UNRESOLVED: %s!%s\n", im.dll.c_str(), im.name.c_str());
            ++shown;
        }
    }
    for (const auto& e : res.errors) {
        std::printf("  error: %s\n", e.c_str());
    }
    // Verify entry point bytes readable
    auto ep = mem.read32(res.entryPoint);
    std::printf("  entryPoint[0..3]   = 0x%08x\n", ep.value_or(0u));

    // Basic checks
    int failures = 0;
    if (!res.success) ++failures;
    if (res.imageBase != 0x00400000u) ++failures;
    if (res.entryPoint != 0x00400000u + 0x043d6000u) ++failures;
    if (res.sections.size() != 14) ++failures;
    if (res.imports.empty()) ++failures;
    // Com dependências essenciais pendentes o portão deve recusar a execução.
    if (readiness.canExecute) ++failures;
    std::printf("  basic checks       = %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 10;
}
