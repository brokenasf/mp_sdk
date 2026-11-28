#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/types/limits.hpp>

#include "utf8.hpp"
#include "packet_trace.hpp"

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

bool PacketReader::field(std::size_t offset, std::string_view type, std::string_view name,
                         double value, bool valid)
{
    if (tracing_) wire::trace_field(trace_, offset, type, name, value, valid);
    return valid_ = valid;
}

bool PacketReader::u8(std::uint8_t& value, std::string_view name)
{
    const auto begin = offset_;
    std::uint32_t wide{};
    const bool read = integer(wide, 1);
    if (read) value = static_cast<std::uint8_t>(wide);
    return field(begin, "u8", name, wide, read);
}

bool PacketReader::u16(std::uint16_t& value, std::string_view name)
{
    const auto begin = offset_;
    std::uint32_t wide{};
    const bool read = integer(wide, 2);
    if (read) value = static_cast<std::uint16_t>(wide);
    return field(begin, "u16", name, wide, read);
}

bool PacketReader::u32(std::uint32_t& value, std::string_view name)
{
    const auto begin = offset_;
    const bool read = integer(value, 4);
    return field(begin, "u32", name, read ? value : 0, read);
}

bool PacketReader::f32(float& value, std::string_view name)
{
    const auto begin = offset_;
    std::uint32_t bits{};
    if (!integer(bits, 4)) return field(begin, "f32", name, 0, false);
    std::memcpy(&value, &bits, sizeof(value));
    return field(begin, "f32", name, value, std::isfinite(value));
}

bool PacketReader::utf8(std::string& value, std::size_t limit, std::string_view name)
{
    const auto begin = offset_;
    std::uint32_t length{};
    if (!integer(length, 2) || length > limit || length > size_ - offset_)
        return field(begin, "utf8.bytes", name, length, false);
    const std::string_view text(reinterpret_cast<const char*>(data_ + offset_), length);
    if (!valid_utf8(text)) return field(begin, "utf8.bytes", name, length, false);
    value.assign(text);
    offset_ += length;
    return field(begin, "utf8.bytes", name, length, true);
}

bool PacketReader::raw(std::string& value, std::size_t count, std::string_view name)
{
    const auto begin = offset_;
    if (!valid_ || !data_ || count > size_ - offset_) return field(begin, "raw.bytes", name, count, false);
    value.assign(reinterpret_cast<const char*>(data_ + offset_), count);
    offset_ += count;
    return field(begin, "raw.bytes", name, count, true);
}

}
