#include "snapshot.hpp"

namespace mp::wire {
namespace {

bool valid_parts(const Snapshot& snapshot)
{
    return snapshot.parts <= max_snapshot_parts &&
           (snapshot.parts ? snapshot.baseline && snapshot.part < snapshot.parts : snapshot.part == 0);
}

}

bool encode(PacketWriter& writer, const Snapshot& value)
{
    if (value.entities.empty() || value.entities.size() > samples_per_packet || !valid_parts(value) ||
        !writer.u32(value.tick, "tick") || !writer.u32(value.world_generation, "world_generation") ||
        !writer.u32(value.visibility_tick, "visibility_tick") || !writer.u32(value.baseline, "baseline") ||
        !writer.u8(value.part, "part") || !writer.u8(value.parts, "parts") ||
        !writer.u8(static_cast<std::uint8_t>(value.entities.size()), "count")) return false;
    for (const auto& sample : value.entities) {
        if (!sample.id || !writer.u32(sample.id, "id") ||
            (value.delta() && (sample.mask > all_state_fields || !writer.u8(sample.mask, "mask"))) ||
            !write_state(writer, sample.state, value.delta() ? sample.mask : all_state_fields)) return false;
    }
    return true;
}

bool decode(PacketReader& reader, Snapshot& value)
{
    std::uint8_t count;
    if (!reader.u32(value.tick, "tick") || !reader.u32(value.world_generation, "world_generation") ||
        !reader.u32(value.visibility_tick, "visibility_tick") || !reader.u32(value.baseline, "baseline") ||
        !reader.u8(value.part, "part") || !reader.u8(value.parts, "parts") || !valid_parts(value) ||
        !reader.u8(count, "count") || !count || count > samples_per_packet) return false;
    value.entities.assign(count, {});
    for (auto& sample : value.entities) {
        if (!reader.u32(sample.id, "id") || !sample.id ||
            (value.delta() && (!reader.u8(sample.mask, "mask") || sample.mask > all_state_fields)) ||
            !read_state(reader, sample.state, sample.mask)) return false;
    }
    return true;
}

bool encode(PacketWriter& writer, const BaselineControl& value)
{
    return writer.u32(value.world_generation, "world_generation") && writer.u32(value.visibility_tick, "visibility_tick") && writer.u32(value.baseline, "baseline");
}

bool decode(PacketReader& reader, BaselineControl& value)
{
    return reader.u32(value.world_generation, "world_generation") && reader.u32(value.visibility_tick, "visibility_tick") && reader.u32(value.baseline, "baseline");
}

}
