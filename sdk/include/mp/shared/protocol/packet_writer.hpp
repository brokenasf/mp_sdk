#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace mp {

class PacketWriter {
public:
    bool u8(std::uint8_t value);
    bool u16(std::uint16_t value);
    bool u32(std::uint32_t value);
    bool f32(float value);
    bool utf8(std::string_view value, std::size_t limit);
    bool valid() const noexcept { return valid_; }
    const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }

private:
    bool integer(std::uint32_t value, std::size_t count);
    std::vector<std::uint8_t> bytes_;
    bool valid_ = true;
};

}
