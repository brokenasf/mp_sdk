#include "resource.hpp"

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>

#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace mp::wire {
namespace {

bool write_chunk(PacketWriter& writer, std::string_view bytes)
{
    return bytes.size() <= resource_chunk_bytes &&
           writer.u16(static_cast<std::uint16_t>(bytes.size()), "length") && writer.raw(bytes, "payload");
}

bool read_chunk(PacketReader& reader, std::string& bytes)
{
    std::uint16_t size;
    return reader.u16(size, "length") && size <= resource_chunk_bytes && reader.raw(bytes, size, "payload");
}

bool valid_catalog_span(const ResourceCatalogChunk& value)
{
    return value.generation && value.total_size <= resource_catalog_bytes && value.offset < value.total_size &&
           !value.bytes.empty() && value.bytes.size() <= value.total_size - value.offset;
}

bool valid_file_span(const ResourceFileChunk& value)
{
    return value.generation && value.index < resource_max_files && value.offset < resource_file_bytes &&
           (!value.bytes.empty() || value.offset == 0) && value.bytes.size() <= resource_file_bytes - value.offset;
}

bool write_bits(PacketWriter& writer, std::uint64_t bits)
{
    return writer.u32(static_cast<std::uint32_t>(bits), "low") &&
           writer.u32(static_cast<std::uint32_t>(bits >> 32), "high");
}

bool read_bits(PacketReader& reader, std::uint64_t& bits)
{
    std::uint32_t low, high;
    if (!reader.u32(low, "low") || !reader.u32(high, "high")) return false;
    bits = low | (static_cast<std::uint64_t>(high) << 32);
    return true;
}

enum class Tag : std::uint8_t { boolean = 1, integer, number, utf8 };
static_assert(sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559);

bool write_argument(PacketWriter& writer, const ScriptValue& argument)
{
    if (const auto* flag = std::get_if<bool>(&argument)) {
        return writer.u8(static_cast<std::uint8_t>(Tag::boolean), "tag") && writer.u8(*flag, "flag");
    }
    if (const auto* integer = std::get_if<std::int64_t>(&argument)) {
        return writer.u8(static_cast<std::uint8_t>(Tag::integer), "tag") &&
               write_bits(writer, static_cast<std::uint64_t>(*integer));
    }
    if (const auto* number = std::get_if<double>(&argument)) {
        std::uint64_t bits;
        std::memcpy(&bits, number, sizeof(bits));
        return std::isfinite(*number) && writer.u8(static_cast<std::uint8_t>(Tag::number), "tag") &&
               write_bits(writer, bits);
    }
    if (const auto* string = std::get_if<std::string>(&argument)) {
        return writer.u8(static_cast<std::uint8_t>(Tag::utf8), "tag") &&
               writer.utf8(*string, resource_event_string_bytes, "text");
    }
    return false;
}

bool read_argument(PacketReader& reader, ScriptValue& argument)
{
    std::uint8_t tag;
    if (!reader.u8(tag, "tag")) return false;
    switch (static_cast<Tag>(tag)) {
    case Tag::boolean: {
        std::uint8_t flag;
        if (!reader.u8(flag, "flag") || flag > 1) return false;
        argument = flag != 0;
        return true;
    }
    case Tag::integer: {
        std::uint64_t bits;
        if (!read_bits(reader, bits)) return false;
        if (bits <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            argument = static_cast<std::int64_t>(bits);
        } else {
            argument = -1 - static_cast<std::int64_t>(std::numeric_limits<std::uint64_t>::max() - bits);
        }
        return true;
    }
    case Tag::number: {
        std::uint64_t bits;
        if (!read_bits(reader, bits)) return false;
        double number;
        std::memcpy(&number, &bits, sizeof(number));
        if (!std::isfinite(number)) return false;
        argument = number;
        return true;
    }
    case Tag::utf8: {
        std::string string;
        if (!reader.utf8(string, resource_event_string_bytes, "string")) return false;
        argument = std::move(string);
        return true;
    }
    }
    return false;
}

}

bool encode(PacketWriter& writer, const ResourceCatalogChunk& value)
{
    return valid_catalog_span(value) && writer.u32(value.generation, "generation") && writer.u32(value.total_size, "total_size") &&
           writer.u32(value.offset, "offset") && write_chunk(writer, value.bytes);
}

bool decode(PacketReader& reader, ResourceCatalogChunk& value)
{
    return reader.u32(value.generation, "generation") && reader.u32(value.total_size, "total_size") && reader.u32(value.offset, "offset") &&
           read_chunk(reader, value.bytes) && valid_catalog_span(value);
}

bool encode(PacketWriter& writer, const ResourceFileRequest& value)
{
    return value.generation && value.index < resource_max_files && writer.u32(value.generation, "generation") && writer.u32(value.index, "index");
}

bool decode(PacketReader& reader, ResourceFileRequest& value)
{
    return reader.u32(value.generation, "generation") && value.generation && reader.u32(value.index, "index") && value.index < resource_max_files;
}

bool encode(PacketWriter& writer, const ResourceFileChunk& value)
{
    return valid_file_span(value) && writer.u32(value.generation, "generation") && writer.u32(value.index, "index") &&
           writer.u32(value.offset, "offset") && write_chunk(writer, value.bytes);
}

bool decode(PacketReader& reader, ResourceFileChunk& value)
{
    return reader.u32(value.generation, "generation") && reader.u32(value.index, "index") && reader.u32(value.offset, "offset") &&
           read_chunk(reader, value.bytes) && valid_file_span(value);
}

bool encode(PacketWriter& writer, const ResourceReady& value)
{
    return value.generation && writer.u32(value.generation, "generation");
}

bool decode(PacketReader& reader, ResourceReady& value)
{
    return reader.u32(value.generation, "generation") && value.generation;
}

bool encode(PacketWriter& writer, const ResourceInitialWorld& value)
{
    return value.generation && writer.u32(value.generation, "generation") &&
           writer.u32(value.world_generation, "world_generation");
}

bool decode(PacketReader& reader, ResourceInitialWorld& value)
{
    return reader.u32(value.generation, "generation") && value.generation &&
           reader.u32(value.world_generation, "world_generation");
}

bool encode(PacketWriter& writer, const ScriptEvent& value)
{
    if (!value.generation || !valid_script_name(value.resource) || !valid_script_name(value.name) ||
        value.arguments.size() > resource_event_arguments || !writer.u32(value.generation, "generation") ||
        !writer.utf8(value.resource, resource_event_name_bytes, "resource") || !writer.utf8(value.name, resource_event_name_bytes, "name") ||
        !writer.u8(static_cast<std::uint8_t>(value.arguments.size()), "count")) return false;
    for (const auto& argument : value.arguments) {
        if (!write_argument(writer, argument)) return false;
    }
    return true;
}

bool decode(PacketReader& reader, ScriptEvent& value)
{
    std::uint8_t count;
    if (!reader.u32(value.generation, "generation") || !value.generation ||
        !reader.utf8(value.resource, resource_event_name_bytes, "resource") || !valid_script_name(value.resource) ||
        !reader.utf8(value.name, resource_event_name_bytes, "name") || !valid_script_name(value.name) ||
        !reader.u8(count, "count") || count > resource_event_arguments) return false;
    value.arguments.resize(count);
    for (auto& argument : value.arguments) {
        if (!read_argument(reader, argument)) return false;
    }
    return true;
}

}
