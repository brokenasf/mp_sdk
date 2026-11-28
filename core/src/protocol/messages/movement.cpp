#include "movement.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Movement& value)
{
    return writer.u32(value.sequence, "sequence") && writer.u32(value.world_generation, "world_generation") && write_state(writer, value.state);
}

bool decode(PacketReader& reader, Movement& value)
{
    return reader.u32(value.sequence, "sequence") && reader.u32(value.world_generation, "world_generation") && read_state(reader, value.state);
}

bool encode(PacketWriter& writer, const InputBatch& value)
{
    if (value.commands.empty() || value.commands.size() > inputs_per_packet ||
        !writer.u32(value.generation, "generation") || !writer.u32(value.first, "first") ||
        !writer.u8(static_cast<std::uint8_t>(value.commands.size()), "count")) return false;
    for (const auto& command : value.commands) {
        if (command.bytes.size() > max_input_bytes ||
            !writer.u8(static_cast<std::uint8_t>(command.bytes.size()), "length")) return false;
        for (auto byte : command.bytes) if (!writer.u8(byte, "byte")) return false;
    }
    return true;
}

bool decode(PacketReader& reader, InputBatch& value)
{
    std::uint8_t count;
    if (!reader.u32(value.generation, "generation") || !reader.u32(value.first, "first") ||
        !reader.u8(count, "count") || !count || count > inputs_per_packet) return false;
    value.commands.resize(count);
    for (auto& command : value.commands) {
        std::uint8_t size;
        if (!reader.u8(size, "size") || size > max_input_bytes) return false;
        command.bytes.resize(size);
        for (auto& byte : command.bytes) if (!reader.u8(byte, "byte")) return false;
    }
    return true;
}

bool encode(PacketWriter& writer, const InputState& value)
{
    return writer.u32(value.generation, "generation") && writer.u32(value.tick, "tick") &&
           writer.u32(value.processed, "processed") && write_state(writer, value.state);
}

bool decode(PacketReader& reader, InputState& value)
{
    return reader.u32(value.generation, "generation") && reader.u32(value.tick, "tick") &&
           reader.u32(value.processed, "processed") && read_state(reader, value.state);
}

}
