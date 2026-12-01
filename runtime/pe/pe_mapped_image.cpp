#include "pe_mapped_image.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace pes17 {
namespace {

std::uint16_t read16(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return static_cast<std::uint16_t>(data[offset]) |
           static_cast<std::uint16_t>(data[offset + 1] << 8);
}

std::uint32_t read32le(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

void write32le(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
}

bool fits(std::uint64_t offset, std::uint64_t length, std::uint64_t limit) {
    return offset <= limit && length <= limit - offset;
}

}

bool PeMappedImage::map(const PeImage& image, std::uint32_t loadBase) {
    valid_ = false;
    loadBase_ = 0;
    preferredBase_ = 0;
    bytes_.clear();
    error_.clear();

    if (!image.valid() || image.sizeOfImage() == 0) {
        error_ = "Cannot map an invalid PE image";
        return false;
    }

    preferredBase_ = image.imageBase();
    loadBase_ = loadBase == 0 ? preferredBase_ : loadBase;
    if (!fits(loadBase_, image.sizeOfImage(), 0x100000000ULL)) {
        error_ = "Mapped image exceeds the 32-bit address space";
        return false;
    }

    bytes_.assign(image.sizeOfImage(), 0);

    const auto headers = image.readBytesAtRva(0, image.sizeOfHeaders());
    if (headers.size() != image.sizeOfHeaders()) {
        error_ = "Could not map complete PE headers";
        bytes_.clear();
        return false;
    }
    std::copy(headers.begin(), headers.end(), bytes_.begin());

    for (const auto& section : image.sections()) {
        if (section.rawSize == 0)
            continue;
        if (!fits(section.virtualAddress, section.rawSize, bytes_.size())) {
            error_ = "Section exceeds mapped image: " + section.name;
            bytes_.clear();
            return false;
        }
        const auto raw = image.readBytesAtRva(section.virtualAddress, section.rawSize);
        if (raw.size() != section.rawSize) {
            error_ = "Could not read complete raw section: " + section.name;
            bytes_.clear();
            return false;
        }
        std::copy(raw.begin(), raw.end(), bytes_.begin() + section.virtualAddress);
    }

    if (loadBase_ != preferredBase_ && !applyRelocations(image)) {
        bytes_.clear();
        return false;
    }

    valid_ = true;
    return true;
}

bool PeMappedImage::applyRelocations(const PeImage& image) {
    // IMAGE_DIRECTORY_ENTRY_BASERELOC = 5; IMAGE_REL_BASED_HIGHLOW = 3.
    const auto* directory = image.dataDirectory(5);
    if (!directory || !directory->present()) {
        error_ = "Image needs relocation but has no base-relocation directory";
        return false;
    }

    const auto relocations = image.readBytesAtRva(
        directory->virtualAddress, directory->size);
    if (relocations.size() != directory->size) {
        error_ = "Base-relocation directory is not fully backed by file data";
        return false;
    }

    const std::int64_t delta =
        static_cast<std::int64_t>(loadBase_) -
        static_cast<std::int64_t>(preferredBase_);

    std::size_t cursor = 0;
    while (cursor < relocations.size()) {
        if (relocations.size() - cursor < 8) {
            error_ = "Truncated base-relocation block";
            return false;
        }

        const std::uint32_t pageRva = read32le(relocations, cursor);
        const std::uint32_t blockSize = read32le(relocations, cursor + 4);
        if (blockSize < 8 || (blockSize & 1u) != 0 ||
            blockSize > relocations.size() - cursor) {
            error_ = "Invalid base-relocation block size";
            return false;
        }

        const std::size_t entryCount = (blockSize - 8) / 2;
        for (std::size_t i = 0; i < entryCount; ++i) {
            const std::uint16_t entry = read16(relocations, cursor + 8 + i * 2);
            const std::uint16_t type = entry >> 12;
            const std::uint16_t offset = entry & 0x0fff;
            if (type == 0) // IMAGE_REL_BASED_ABSOLUTE padding
                continue;
            if (type != 3) {
                error_ = "Unsupported PE32 relocation type: " + std::to_string(type);
                return false;
            }

            const std::uint64_t targetRva =
                static_cast<std::uint64_t>(pageRva) + offset;
            if (!fits(targetRva, 4, bytes_.size())) {
                error_ = "Base-relocation target is outside mapped image";
                return false;
            }

            const auto oldValue = read32le(bytes_, static_cast<std::size_t>(targetRva));
            const auto newValue = static_cast<std::uint32_t>(
                static_cast<std::int64_t>(oldValue) + delta);
            write32le(bytes_, static_cast<std::size_t>(targetRva), newValue);
        }

        cursor += blockSize;
    }

    return true;
}

bool PeMappedImage::read32(std::uint32_t rva, std::uint32_t& value) const {
    if (!valid_ || !fits(rva, 4, bytes_.size()))
        return false;
    value = read32le(bytes_, rva);
    return true;
}

}
