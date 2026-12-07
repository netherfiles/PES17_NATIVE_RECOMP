#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pes17 {

struct PeSection {
    std::string name;
    std::uint32_t virtualAddress = 0;
    std::uint32_t virtualSize = 0;
    std::uint32_t rawOffset = 0;
    std::uint32_t rawSize = 0;
    std::uint32_t characteristics = 0;

    bool executable() const;
    bool containsRva(std::uint32_t rva) const;
};

struct PeExport {
    std::string name;
    std::uint32_t rva = 0;
};

class PeImage {
public:
    bool load(const std::string& path);

    bool valid() const { return valid_; }
    std::uint16_t machine() const { return machine_; }
    std::uint16_t sectionCount() const { return sectionCount_; }
    std::uint32_t entryPointRva() const { return entryPointRva_; }
    std::uint32_t imageBase() const { return imageBase_; }
    std::uint16_t optionalMagic() const { return optionalMagic_; }

    std::size_t dataDirectoryCount() const { return dataDirectories_.size(); }
    std::uint32_t dataDirectoryRva(std::size_t index) const {
        return index < dataDirectories_.size() ? dataDirectories_[index].first : 0u;
    }
    std::uint32_t dataDirectorySize(std::size_t index) const {
        return index < dataDirectories_.size() ? dataDirectories_[index].second : 0u;
    }

    const std::vector<PeSection>& sections() const { return sections_; }
    const std::vector<PeExport>& exports() const { return exports_; }
    const std::vector<std::uint8_t>& raw() const { return data_; }
    const std::string& error() const { return error_; }

    const PeSection* sectionForRva(std::uint32_t rva) const;

    std::optional<std::uint32_t>
    rvaToFileOffset(std::uint32_t rva) const;

    std::vector<std::uint8_t>
    readBytesAtRva(std::uint32_t rva, std::size_t count) const;

private:
    bool valid_ = false;
    std::uint16_t machine_ = 0;
    std::uint16_t sectionCount_ = 0;
    std::uint16_t optionalMagic_ = 0;
    std::uint32_t entryPointRva_ = 0;
    std::uint32_t imageBase_ = 0;

    std::vector<std::uint8_t> data_;
    std::vector<PeSection> sections_;
    std::vector<PeExport> exports_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> dataDirectories_;
    std::string error_;
};

}
