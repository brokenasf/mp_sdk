#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/types/limits.hpp>

#include "utf8.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

namespace mp {

bool PacketReader::integer(std::uint32_t& value, std::size_t count)
{
    if (!valid_ || !data_ || count > size_ - offset_) return valid_ = false;
    value = 0;
    for (std::size_t i = 0; i < count; ++i) {
        value |= static_cast<std::uint32_t>(data_[offset_++]) << (i * 8);
    }
    return true;
}

bool PacketReader::u8(std::uint8_t& value)
{
    std::uint32_t wide;
    if (!integer(wide, 1)) return false;
    value = static_cast<std::uint8_t>(wide);
    return true;
}

bool PacketReader::u16(std::uint16_t& value)
{
    std::uint32_t wide;
    if (!integer(wide, 2)) return false;
    value = static_cast<std::uint16_t>(wide);
    return true;
}

bool PacketReader::u32(std::uint32_t& value) { return integer(value, 4); }

bool PacketReader::f32(float& value)
{
    std::uint32_t bits;
    if (!u32(bits)) return false;
    std::memcpy(&value, &bits, sizeof(value));
    return valid_ = std::isfinite(value);
}

bool PacketReader::utf8(std::string& value, std::size_t limit)
{
    std::uint16_t length;
    if (!u16(length) || length > limit || length > size_ - offset_) return valid_ = false;
    const std::string_view text(reinterpret_cast<const char*>(data_ + offset_), length);
    if (!valid_utf8(text)) return valid_ = false;
    value.assign(text);
    offset_ += length;
    return true;
}

}
