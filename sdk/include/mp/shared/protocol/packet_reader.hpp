#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace mp {

class PacketReader {
public:
    PacketReader(const std::uint8_t* data, std::size_t size) noexcept : data_(data), size_(size) {}
    bool u8(std::uint8_t& value);
    bool u16(std::uint16_t& value);
    bool u32(std::uint32_t& value);
    bool f32(float& value);
    bool utf8(std::string& value, std::size_t limit);
    bool done() const noexcept { return valid_ && offset_ == size_; }

private:
    bool integer(std::uint32_t& value, std::size_t count);
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t offset_ = 0;
    bool valid_ = true;
};

}
