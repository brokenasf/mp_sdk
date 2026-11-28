#include "snapshot.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Snapshot& value)
{
    if (value.players.empty() || value.players.size() > samples_per_packet ||
        !writer.u32(value.tick) || !writer.u8(static_cast<std::uint8_t>(value.players.size()))) return false;
    for (const auto& sample : value.players) {
        if (!sample.id || !writer.u32(sample.id) || !write_state(writer, sample.state)) return false;
    }
    return true;
}

bool decode(PacketReader& reader, Snapshot& value)
{
    std::uint8_t count;
    if (!reader.u32(value.tick) || !reader.u8(count) || !count || count > samples_per_packet) return false;
    value.players.resize(count);
    for (auto& sample : value.players) {
        if (!reader.u32(sample.id) || !sample.id || !read_state(reader, sample.state)) return false;
    }
    return true;
}

}
