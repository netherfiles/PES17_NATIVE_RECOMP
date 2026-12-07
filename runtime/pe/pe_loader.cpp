#include "pe_loader.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#include "../execution/machine_state.h"

namespace pes17::pe {

namespace {

std::uint32_t readU32(const execution::GuestMemory& mem, std::uint32_t addr) {
    auto v = mem.read32(addr);
    return v.value_or(0u);
}

std::uint16_t readU16(const execution::GuestMemory& mem, std::uint32_t addr) {
    auto v = mem.read16(addr);
    return v.value_or(0u);
}

std::string readCString(const PeImage& pe, std::uint32_t rva) {
    auto bytes = pe.readBytesAtRva(rva, 256);
    std::string out;
    for (std::uint8_t b : bytes) {
        if (b == 0) break;
        out.push_back(static_cast<char>(b));
    }
    return out;
}

// Data directory indices
constexpr int kImportDirIndex = 1;
constexpr int kBaseRelocDirIndex = 5;

std::uint32_t dataDirRva(const PeImage& pe, int index) {
    // PeImage doesn't expose data directories; re-derive from raw file.
    // We re-open via readBytesAtRva on the section is not enough; parse headers manually.
    return 0; // placeholder, replaced below
}

} // namespace

PeLoadResult PeLoader::load(const PeImage& pe,
                           execution::GuestMemory& memory,
                           const ImportResolver& resolver,
                           bool applyRelocations) const {
    PeLoadResult result;

    if (!pe.valid()) {
        result.error = "PE image not loaded/invalid";
        result.errors.push_back(result.error);
        return result;
    }
    if (pe.machine() != 0x014c) {
        result.error = "Invalid machine (expected 0x014c, got 0x" + std::to_string(pe.machine()) + ")";
        result.errors.push_back(result.error);
        return result;
    }
    if (pe.optionalMagic() != 0x10b) {
        result.error = "Not a PE32 (optional header magic 0x" + std::to_string(pe.optionalMagic()) + ")";
        result.errors.push_back(result.error);
        return result;
    }

    result.imageBase = pe.imageBase();
    // EntryPoint in PeImage is RVA; convert to VA.
    result.entryPoint = pe.imageBase() + pe.entryPointRva();
    // SizeOfImage not exposed by PeImage; compute from sections (max rva+size).
    std::uint32_t maxEnd = 0;
    for (const auto& s : pe.sections()) {
        std::uint32_t end = s.virtualAddress + (s.virtualSize ? s.virtualSize : s.rawSize);
        if (end > maxEnd) maxEnd = end;
    }
    result.sizeOfImage = maxEnd;

    const std::uint32_t delta = memory.base() - pe.imageBase();

    // --- Map sections ---
    for (const auto& sec : pe.sections()) {
        PeMappedSection ms;
        ms.name = sec.name;
        ms.rva = sec.virtualAddress;
        ms.virtualSize = sec.virtualSize ? sec.virtualSize : sec.rawSize;
        ms.rawSize = sec.rawSize;
        ms.address = pe.imageBase() + sec.virtualAddress;

        const std::uint32_t destBase = memory.base() + sec.virtualAddress;
        // Zero-fill virtual size first.
        for (std::uint32_t i = 0; i < ms.virtualSize; ++i) {
            memory.write8(destBase + i, 0);
        }
        // Copy raw bytes.
        if (sec.rawSize > 0 && sec.rawOffset > 0) {
            // Read from PeImage file data via readBytesAtRva is section-based; use rva=file? 
            // PeImage::readBytesAtRva reads by RVA. Use raw bytes by RVA of section start.
            auto bytes = pe.readBytesAtRva(sec.virtualAddress, sec.rawSize);
            for (std::size_t i = 0; i < bytes.size() && i < sec.rawSize; ++i) {
                memory.write8(destBase + static_cast<std::uint32_t>(i), bytes[i]);
            }
        }
        result.sections.push_back(ms);
    }

    // Map PE headers from raw file bytes.
    {
        const auto& raw = pe.raw();
        std::size_t n = std::min<std::size_t>(raw.size(), 0x1000);
        for (std::size_t i = 0; i < n; ++i) {
            memory.write8(memory.base() + static_cast<std::uint32_t>(i), raw[i]);
        }
    }

    // --- Base relocations ---
    if (applyRelocations && delta != 0) {
        // Find .reloc section.
        const PeSection* relocSec = nullptr;
        for (const auto& s : pe.sections()) {
            if (s.name == ".reloc") { relocSec = &s; break; }
        }
        if (relocSec) {
            std::uint32_t pos = relocSec->virtualAddress;
            std::uint32_t end = relocSec->virtualAddress + relocSec->virtualSize;
            while (pos + 8 <= end) {
                std::uint32_t pageRva = readU32(memory, memory.base() + pos); // but memory has reloc data copied
                // Actually reloc data is in pe file; read via PeImage
                (void)pageRva;
                break;
            }
            // Re-read properly from PeImage
            std::uint32_t cursor = relocSec->virtualAddress;
            while (cursor + 8 <= relocSec->virtualAddress + relocSec->virtualSize) {
                auto pageBytes = pe.readBytesAtRva(cursor, 8);
                if (pageBytes.size() < 8) break;
                std::uint32_t pageRva = 0;
                std::uint32_t blockSize = 0;
                std::memcpy(&pageRva, pageBytes.data(), 4);
                std::memcpy(&blockSize, pageBytes.data() + 4, 4);
                if (blockSize < 8) break;
                std::uint32_t numEntries = (blockSize - 8) / 2;
                auto entries = pe.readBytesAtRva(cursor + 8, numEntries * 2);
                for (std::uint32_t i = 0; i < numEntries; ++i) {
                    std::uint16_t entry = entries[i*2] | (entries[i*2+1] << 8);
                    std::uint8_t type = (entry >> 12) & 0xF;
                    std::uint16_t offset = entry & 0xFFF;
                    std::uint32_t target = pe.imageBase() + pageRva + offset;
                    std::uint32_t guestTarget = memory.base() + pageRva + offset;
                    if (type == 0) continue; // absolute
                    if (type == 3) { // highlow
                        std::uint32_t val = readU32(memory, guestTarget);
                        val += delta;
                        memory.write32(guestTarget, val);
                    } else if (type == 1) { // high
                        std::uint16_t hi = readU16(memory, guestTarget);
                        // add high 16 of delta
                        std::uint32_t newval = (static_cast<std::uint32_t>(hi) << 16) + (delta >> 16);
                        memory.write16(guestTarget, static_cast<std::uint16_t>(newval >> 16));
                    } else if (type == 2) { // low
                        std::uint16_t lo = readU16(memory, guestTarget);
                        memory.write16(guestTarget, static_cast<std::uint16_t>(lo + (delta & 0xFFFF)));
                    } else if (type == 10) { // dir64
                        // read 64
                        std::uint64_t val = 0;
                        for (int b = 0; b < 8; ++b) {
                            auto rb = memory.read8(guestTarget + b);
                            if (rb) val |= (static_cast<std::uint64_t>(*rb) << (b*8));
                        }
                        val += delta;
                        for (int b = 0; b < 8; ++b) {
                            memory.write8(guestTarget + b, static_cast<std::uint8_t>((val >> (b*8)) & 0xFF));
                        }
                    }
                    (void)target;
                }
                cursor += blockSize;
            }
        }
    }

    // --- Imports ---
    std::uint32_t importDirRva = pe.dataDirectoryRva(1);
    std::uint32_t importDirSize = pe.dataDirectorySize(1);
    (void)importDirSize;

    bool anyUnresolved = false;
    if (importDirRva != 0) {
        std::uint32_t descRva = importDirRva;
        while (true) {
            // read 20-byte descriptor
            std::uint32_t ilt = readU32(memory, memory.base() + descRva);     // OriginalFirstThunk
            std::uint32_t td  = readU32(memory, memory.base() + descRva + 4);
            std::uint32_t fc  = readU32(memory, memory.base() + descRva + 8);
            std::uint32_t nameRva = readU32(memory, memory.base() + descRva + 12);
            std::uint32_t iat = readU32(memory, memory.base() + descRva + 16);
            (void)td; (void)fc;
            if (nameRva == 0 && iat == 0) break;

            std::string dllName = readCString(pe, nameRva);

            std::uint32_t thunkTable = (ilt != 0) ? ilt : iat;
            std::uint32_t slotRva = iat;
            std::uint32_t idx = 0;
            while (true) {
                std::uint32_t val = readU32(memory, memory.base() + thunkTable + idx * 4);
                if (val == 0) break;
                PeResolvedImport imp;
                imp.dll = dllName;
                imp.iatAddress = pe.imageBase() + slotRva + idx * 4;
                bool byOrd = (val & 0x80000000u) != 0;
                if (byOrd) {
                    imp.byOrdinal = true;
                    imp.ordinal = static_cast<std::uint16_t>(val & 0xFFFF);
                } else {
                    // val is RVA to IMAGE_IMPORT_BY_NAME
                    auto hintBytes = pe.readBytesAtRva(val, 2);
                    std::uint16_t hint = 0;
                    if (hintBytes.size() >= 2) hint = hintBytes[0] | (hintBytes[1] << 8);
                    (void)hint;
                    std::string funcName = readCString(pe, val + 2);
                    imp.name = funcName;
                }
                std::uint32_t resolved = 0;
                if (resolver) {
                    resolved = resolver(imp.dll, imp.name, imp.ordinal, imp.byOrdinal);
                }
                imp.thunk = resolved;
                if (resolved == 0) {
                    anyUnresolved = true;
                } else {
                    // write into IAT slot in memory
                    std::uint32_t guestSlot = memory.base() + slotRva + idx * 4;
                    memory.write32(guestSlot, resolved);
                }
                result.imports.push_back(imp);
                ++idx;
            }

            descRva += 20;
        }
    }

    result.allImportsResolved = !anyUnresolved && !result.imports.empty();
    // If no imports found, consider resolved (nothing to resolve).
    if (result.imports.empty()) result.allImportsResolved = true;

    result.success = true;
    // If there were unresolved imports, still success (load succeeded) but flag false.
    if (anyUnresolved) {
        result.errors.push_back("Some imports could not be resolved");
    }
    (void)importDirSize;
    return result;
}

EntryPointReadiness evaluateEntryPointReadiness(const PeLoadResult& result) {
    // DLLs cuja ausência impede a inicialização real do PES 2017.
    static const char* kEssential[] = {
        "kernel32.dll", "user32.dll", "gdi32.dll", "advapi32.dll",
        "d3d9.dll", "dinput8.dll", "dsound.dll", "msvcr100.dll"
    };
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        return s;
    };

    EntryPointReadiness out;
    for (const auto& imp : result.imports) {
        const std::string dll = lower(imp.dll);
        bool essential = false;
        for (const char* e : kEssential) if (dll == e) { essential = true; break; }
        if (!essential || imp.thunk != 0) continue;
        if (out.unresolvedEssential == 0) {
            out.blockerDll = imp.dll;
            out.blockerName = imp.name;
            out.blockerByOrdinal = imp.byOrdinal;
            out.blockerOrdinal = imp.ordinal;
        }
        ++out.unresolvedEssential;
    }
    out.canExecute = result.success && result.entryPoint != 0 && out.unresolvedEssential == 0;
    return out;
}

} // namespace pes17::pe
