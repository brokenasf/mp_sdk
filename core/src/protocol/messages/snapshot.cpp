#include "snapshot.hpp"

namespace mp::wire {

bool encode(PacketWriter& writer, const Snapshot& value)
{
    if (value.entities.empty() || value.entities.size() > samples_per_packet ||
        !writer.u32(value.tick) || !writer.u32(value.world_generation) || !writer.u8(static_cast<std::uint8_t>(value.entities.size()))) return false;
    for (const auto& sample : value.entities) {
        if (!sample.id || !writer.u32(sample.id) || !write_state(writer, sample.state)) return false;
    }
    return true;
}

bool decode(PacketReader& reader, Snapshot& value)
{
    std::uint8_t count;
    if (!reader.u32(value.tick) || !reader.u32(value.world_generation) || !reader.u8(count) || !count || count > samples_per_packet) return false;
    value.entities.resize(count);
    for (auto& sample : value.entities) {
        if (!reader.u32(sample.id) || !sample.id || !read_state(reader, sample.state)) return false;
    }
    return true;
}

}
