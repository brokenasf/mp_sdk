#include <mp/shared/protocol/packet_writer.hpp>
#include <mp/shared/types/limits.hpp>

#include "utf8.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

namespace mp {

bool PacketWriter::integer(std::uint32_t value, std::size_t count)
{
    if (!valid_ || count > max_packet_bytes - bytes_.size()) return valid_ = false;
    for (std::size_t i = 0; i < count; ++i) {
        bytes_.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
    }
    return true;
}

bool PacketWriter::u8(std::uint8_t value) { return integer(value, 1); }
bool PacketWriter::u16(std::uint16_t value) { return integer(value, 2); }
bool PacketWriter::u32(std::uint32_t value) { return integer(value, 4); }

bool PacketWriter::f32(float value)
{
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    if (!std::isfinite(value)) return valid_ = false;
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return u32(bits);
}

bool PacketWriter::utf8(std::string_view value, std::size_t limit)
{
    if (value.size() > limit || value.size() > max_packet_bytes - 2 || !valid_utf8(value) ||
        value.size() + 2 > max_packet_bytes - bytes_.size()) return valid_ = false;
    if (!u16(static_cast<std::uint16_t>(value.size()))) return false;
    if (!value.empty()) bytes_.insert(bytes_.end(), value.begin(), value.end());
    return true;
}

}
