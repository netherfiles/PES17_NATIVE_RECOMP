#include "pe_image_test.h"
#include "pe_image.h"
#include "pe_mapped_image.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace pes17 {
namespace {

template <typename T>
void put(std::vector<std::uint8_t>& bytes, std::size_t offset, T value) {
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(
            (static_cast<std::uint64_t>(value) >> (i * 8)) & 0xffu);
}

bool writeFixture(const std::filesystem::path& path, bool corruptRawRange) {
    std::vector<std::uint8_t> bytes(0x400, 0);
    bytes[0] = 'M'; bytes[1] = 'Z';
    put<std::uint32_t>(bytes, 0x3c, 0x80);
    bytes[0x80] = 'P'; bytes[0x81] = 'E';
    put<std::uint16_t>(bytes, 0x84, 0x014c);
    put<std::uint16_t>(bytes, 0x86, 1);
    put<std::uint16_t>(bytes, 0x94, 0x00e0);

    const std::size_t opt = 0x98;
    put<std::uint16_t>(bytes, opt, 0x10b);
    put<std::uint32_t>(bytes, opt + 16, 0x1000);
    put<std::uint32_t>(bytes, opt + 28, 0x00400000);
    put<std::uint32_t>(bytes, opt + 56, 0x2000);
    put<std::uint32_t>(bytes, opt + 60, 0x200);
    put<std::uint32_t>(bytes, opt + 92, 16);
    put<std::uint32_t>(bytes, opt + 96 + 8, 0x1100);
    put<std::uint32_t>(bytes, opt + 96 + 12, 20);
    put<std::uint32_t>(bytes, opt + 96 + 5 * 8, 0x1100);
    put<std::uint32_t>(bytes, opt + 96 + 5 * 8 + 4, 12);

    const std::size_t section = opt + 0xe0;
    const char name[] = ".text";
    for (std::size_t i = 0; i < 5; ++i) bytes[section + i] = name[i];
    put<std::uint32_t>(bytes, section + 8, 0x100);
    put<std::uint32_t>(bytes, section + 12, 0x1000);
    put<std::uint32_t>(bytes, section + 16, corruptRawRange ? 0x400 : 0x200);
    put<std::uint32_t>(bytes, section + 20, 0x200);
    put<std::uint32_t>(bytes, section + 36, 0x60000020);
    bytes[0x200] = 0x55; bytes[0x201] = 0x8b;
    bytes[0x202] = 0xec; bytes[0x203] = 0xc3;
    put<std::uint32_t>(bytes, 0x220, 0x00401234);
    put<std::uint32_t>(bytes, 0x300, 0x1000);
    put<std::uint32_t>(bytes, 0x304, 12);
    put<std::uint16_t>(bytes, 0x308, 0x3020); // HIGHLOW at RVA 0x1020
    put<std::uint16_t>(bytes, 0x30a, 0);

    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

}

bool runPeImageSelfTest() {
    const auto path = std::filesystem::temp_directory_path() / "pes17_pe_image_selftest.exe";
    if (!writeFixture(path, false))
        return false;

    PeImage image;
    const bool loaded = image.load(path.string());
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    if (!loaded || !image.valid())
        return false;

    if (image.machine() != 0x014c || image.imageBase() != 0x00400000 ||
        image.entryPointRva() != 0x1000 || image.sizeOfImage() != 0x2000 ||
        image.sizeOfHeaders() != 0x200 || image.sectionCount() != 1)
        return false;

    if (!image.dataDirectory(1) ||
        image.dataDirectory(1)->virtualAddress != 0x1100 ||
        image.dataDirectory(1)->size != 20)
        return false;

    const auto headerOffset = image.rvaToFileOffset(0x100);
    const auto codeOffset = image.rvaToFileOffset(0x1000);
    if (!headerOffset || *headerOffset != 0x100 ||
        !codeOffset || *codeOffset != 0x200)
        return false;

    const auto code = image.readBytesAtRva(0x1000, 16);
    if (code.size() != 16 || code[0] != 0x55 || code[3] != 0xc3)
        return false;

    if (image.rvaToFileOffset(0x1200).has_value())
        return false;

    PeMappedImage preferred;
    if (!preferred.map(image))
        return false;
    std::uint32_t relocatedValue = 0;
    if (!preferred.read32(0x1020, relocatedValue) || relocatedValue != 0x00401234)
        return false;

    PeMappedImage relocated;
    if (!relocated.map(image, 0x00500000) ||
        !relocated.read32(0x1020, relocatedValue) ||
        relocatedValue != 0x00501234)
        return false;

    if (!writeFixture(path, true))
        return false;
    const bool rejectedMalformed = !image.load(path.string());
    std::filesystem::remove(path, ignored);
    return rejectedMalformed && !image.valid() &&
           image.error().find("raw data extends beyond file") != std::string::npos;
}

}
