#include <mp/shared/protocol/packet_writer.hpp>
#include <mp/shared/types/limits.hpp>

#include "utf8.hpp"
#include "packet_trace.hpp"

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

bool PacketWriter::field(std::size_t offset, std::string_view type, std::string_view name,
                         double value, bool valid)
{
    if (tracing_) wire::trace_field(trace_, offset, type, name, value, valid);
    return valid_ = valid;
}

bool PacketWriter::u8(std::uint8_t value, std::string_view name)
{
    const auto begin = bytes_.size();
    return field(begin, "u8", name, value, integer(value, 1));
}

bool PacketWriter::u16(std::uint16_t value, std::string_view name)
{
    const auto begin = bytes_.size();
    if (tracing_ && begin == 0) trace_kind_ = value;
    return field(begin, "u16", name, value, integer(value, 2));
}

bool PacketWriter::u32(std::uint32_t value, std::string_view name)
{
    const auto begin = bytes_.size();
    return field(begin, "u32", name, value, integer(value, 4));
}

bool PacketWriter::f32(float value, std::string_view name)
{
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    const auto begin = bytes_.size();
    if (!std::isfinite(value)) return field(begin, "f32", name, value, false);
    std::uint32_t bits{};
    std::memcpy(&bits, &value, sizeof(bits));
    return field(begin, "f32", name, value, integer(bits, 4));
}

bool PacketWriter::utf8(std::string_view value, std::size_t limit, std::string_view name)
{
    const auto begin = bytes_.size();
    if (value.size() > limit || value.size() > max_packet_bytes - 2 || !valid_utf8(value) ||
        value.size() + 2 > max_packet_bytes - bytes_.size() ||
        !integer(static_cast<std::uint32_t>(value.size()), 2))
        return field(begin, "utf8.bytes", name, value.size(), false);
    if (!value.empty()) bytes_.insert(bytes_.end(), value.begin(), value.end());
    return field(begin, "utf8.bytes", name, value.size(), true);
}

bool PacketWriter::raw(std::string_view value, std::string_view name)
{
    const auto begin = bytes_.size();
    if (!valid_ || value.size() > max_packet_bytes - begin)
        return field(begin, "raw.bytes", name, value.size(), false);
    if (!value.empty()) bytes_.insert(bytes_.end(), value.begin(), value.end());
    return field(begin, "raw.bytes", name, value.size(), true);
}

}
