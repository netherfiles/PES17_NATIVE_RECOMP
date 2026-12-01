#include "pe_image.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>

namespace pes17 {

namespace {

template <typename T>
bool readValue(const std::vector<std::uint8_t>& data, std::size_t offset, T& value) {
    if (offset > data.size() || sizeof(T) > data.size() - offset)
        return false;
    std::memcpy(&value, data.data() + offset, sizeof(T));
    return true;
}

bool rangeFits(std::uint64_t start, std::uint64_t size, std::uint64_t limit) {
    return start <= limit && size <= limit - start;
}

}

bool PeSection::executable() const {
    constexpr std::uint32_t IMAGE_SCN_MEM_EXECUTE = 0x20000000u;
    return (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
}

bool PeSection::containsRva(std::uint32_t rva) const {
    const std::uint64_t start = virtualAddress;
    const std::uint64_t span = std::max<std::uint32_t>(virtualSize, rawSize);
    return static_cast<std::uint64_t>(rva) >= start &&
           static_cast<std::uint64_t>(rva) < start + span;
}

bool PeImage::load(const std::string& path) {
    valid_ = false;
    machine_ = 0;
    sectionCount_ = 0;
    optionalMagic_ = 0;
    entryPointRva_ = 0;
    imageBase_ = 0;
    sizeOfImage_ = 0;
    sizeOfHeaders_ = 0;
    error_.clear();
    sections_.clear();
    dataDirectories_.clear();
    data_.clear();

    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error_ = "Could not open file";
        return false;
    }

    file.seekg(0, std::ios::end);
    const auto length = file.tellg();
    if (length <= 0) {
        error_ = "Empty file";
        return false;
    }

    const auto unsignedLength = static_cast<std::uint64_t>(length);
    if (unsignedLength > std::numeric_limits<std::size_t>::max() ||
        unsignedLength > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max())) {
        error_ = "File is too large to inspect";
        return false;
    }

    file.seekg(0, std::ios::beg);
    data_.resize(static_cast<std::size_t>(unsignedLength));
    if (!file.read(reinterpret_cast<char*>(data_.data()),
                   static_cast<std::streamsize>(data_.size()))) {
        error_ = "Could not read file";
        data_.clear();
        return false;
    }

    if (data_.size() < 0x40 || data_[0] != 'M' || data_[1] != 'Z') {
        error_ = "Invalid DOS/MZ header";
        return false;
    }

    std::uint32_t peOffset = 0;
    if (!readValue(data_, 0x3c, peOffset) ||
        !rangeFits(peOffset, 24, data_.size())) {
        error_ = "PE header outside file";
        return false;
    }

    if (data_[peOffset] != 'P' || data_[peOffset + 1] != 'E' ||
        data_[peOffset + 2] != 0 || data_[peOffset + 3] != 0) {
        error_ = "Invalid PE signature";
        return false;
    }

    const std::size_t coff = static_cast<std::size_t>(peOffset) + 4;
    std::uint16_t optionalSize = 0;
    if (!readValue(data_, coff, machine_) ||
        !readValue(data_, coff + 2, sectionCount_) ||
        !readValue(data_, coff + 16, optionalSize)) {
        error_ = "Truncated COFF header";
        return false;
    }

    const std::size_t optional = coff + 20;
    if (!rangeFits(optional, optionalSize, data_.size())) {
        error_ = "Truncated optional header";
        return false;
    }

    // PE32 fixed optional-header fields occupy at least 96 bytes.
    if (optionalSize < 96 ||
        !readValue(data_, optional, optionalMagic_) ||
        !readValue(data_, optional + 16, entryPointRva_) ||
        !readValue(data_, optional + 28, imageBase_) ||
        !readValue(data_, optional + 56, sizeOfImage_) ||
        !readValue(data_, optional + 60, sizeOfHeaders_)) {
        error_ = "Incomplete PE32 optional header";
        return false;
    }

    if (optionalMagic_ != 0x10b) {
        error_ = "Executable is not PE32";
        return false;
    }

    if (sizeOfImage_ == 0 || sizeOfHeaders_ == 0 ||
        sizeOfHeaders_ > data_.size() ||
        !rangeFits(imageBase_, sizeOfImage_, 0x100000000ULL)) {
        error_ = "Invalid PE32 image or header size";
        return false;
    }

    std::uint32_t directoryCount = 0;
    if (!readValue(data_, optional + 92, directoryCount)) {
        error_ = "Missing data-directory count";
        return false;
    }

    const std::size_t availableDirectoryCount = (optionalSize - 96) / 8;
    if (directoryCount > availableDirectoryCount) {
        error_ = "Data-directory table exceeds optional header";
        return false;
    }

    dataDirectories_.reserve(directoryCount);
    for (std::uint32_t i = 0; i < directoryCount; ++i) {
        PeDataDirectory directory;
        const std::size_t offset = optional + 96 + static_cast<std::size_t>(i) * 8;
        if (!readValue(data_, offset, directory.virtualAddress) ||
            !readValue(data_, offset + 4, directory.size)) {
            error_ = "Truncated data-directory entry";
            return false;
        }
        dataDirectories_.push_back(directory);
    }

    const std::size_t sectionTable = optional + optionalSize;
    constexpr std::size_t sectionHeaderSize = 40;
    const std::uint64_t sectionTableBytes =
        static_cast<std::uint64_t>(sectionCount_) * sectionHeaderSize;
    if (!rangeFits(sectionTable, sectionTableBytes, data_.size())) {
        error_ = "Truncated section table";
        return false;
    }

    sections_.reserve(sectionCount_);
    for (std::uint16_t i = 0; i < sectionCount_; ++i) {
        const std::size_t off = sectionTable + static_cast<std::size_t>(i) * sectionHeaderSize;
        char nameRaw[9] = {};
        std::memcpy(nameRaw, data_.data() + off, 8);

        PeSection section;
        section.name = nameRaw;
        if (!readValue(data_, off + 8, section.virtualSize) ||
            !readValue(data_, off + 12, section.virtualAddress) ||
            !readValue(data_, off + 16, section.rawSize) ||
            !readValue(data_, off + 20, section.rawOffset) ||
            !readValue(data_, off + 36, section.characteristics)) {
            error_ = "Could not read section header";
            return false;
        }

        if (section.rawSize != 0 &&
            !rangeFits(section.rawOffset, section.rawSize, data_.size())) {
            error_ = "Section raw data extends beyond file: " + section.name;
            return false;
        }

        const std::uint64_t virtualSpan =
            std::max(section.virtualSize, section.rawSize);
        if (!rangeFits(section.virtualAddress, virtualSpan, sizeOfImage_)) {
            error_ = "Section virtual range exceeds SizeOfImage: " + section.name;
            return false;
        }

        sections_.push_back(std::move(section));
    }

    if (entryPointRva_ != 0) {
        const auto* entrySection = sectionForRva(entryPointRva_);
        if (!entrySection || !entrySection->executable() ||
            !rvaToFileOffset(entryPointRva_)) {
            error_ = "EntryPoint is not backed by executable section data";
            return false;
        }
    }

    valid_ = true;
    return true;
}

const PeDataDirectory* PeImage::dataDirectory(std::size_t index) const {
    return index < dataDirectories_.size() ? &dataDirectories_[index] : nullptr;
}

const PeSection* PeImage::sectionForRva(std::uint32_t rva) const {
    for (const auto& section : sections_) {
        if (section.containsRva(rva))
            return &section;
    }
    return nullptr;
}

std::optional<std::uint32_t> PeImage::rvaToFileOffset(std::uint32_t rva) const {
    if (rva < sizeOfHeaders_ && rva < data_.size())
        return rva;

    const auto* section = sectionForRva(rva);
    if (!section)
        return std::nullopt;

    const std::uint64_t delta =
        static_cast<std::uint64_t>(rva) - section->virtualAddress;
    if (delta >= section->rawSize)
        return std::nullopt;

    const std::uint64_t result =
        static_cast<std::uint64_t>(section->rawOffset) + delta;
    if (result >= data_.size() || result > std::numeric_limits<std::uint32_t>::max())
        return std::nullopt;

    return static_cast<std::uint32_t>(result);
}

std::vector<std::uint8_t> PeImage::readBytesAtRva(
    std::uint32_t rva, std::size_t count) const {
    const auto offset = rvaToFileOffset(rva);
    if (!offset)
        return {};

    std::size_t available = 0;
    if (rva < sizeOfHeaders_) {
        available = std::min<std::size_t>(sizeOfHeaders_ - rva, data_.size() - *offset);
    } else {
        const auto* section = sectionForRva(rva);
        if (!section)
            return {};
        const std::uint64_t delta =
            static_cast<std::uint64_t>(rva) - section->virtualAddress;
        available = static_cast<std::size_t>(
            std::min<std::uint64_t>(section->rawSize - delta, data_.size() - *offset));
    }

    const std::size_t actual = std::min(count, available);
    return {data_.begin() + *offset, data_.begin() + *offset + actual};
}

}
