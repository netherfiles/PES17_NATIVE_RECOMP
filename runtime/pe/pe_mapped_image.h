#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "pe_image.h"

namespace pes17 {

class PeMappedImage {
public:
    bool map(const PeImage& image, std::uint32_t loadBase = 0);

    bool valid() const { return valid_; }
    std::uint32_t loadBase() const { return loadBase_; }
    std::uint32_t size() const { return static_cast<std::uint32_t>(bytes_.size()); }
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }
    const std::string& error() const { return error_; }

    bool read32(std::uint32_t rva, std::uint32_t& value) const;

private:
    bool applyRelocations(const PeImage& image);

    bool valid_ = false;
    std::uint32_t loadBase_ = 0;
    std::uint32_t preferredBase_ = 0;
    std::vector<std::uint8_t> bytes_;
    std::string error_;
};

}
