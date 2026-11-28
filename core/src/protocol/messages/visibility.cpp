#include "visibility.hpp"

namespace mp::wire {

bool encode(PacketWriter& writer, const Visibility& value)
{
    if (value.removed.size() > max_visible_entities || value.added.size() > spawns_per_packet ||
        !writer.u32(value.tick, "tick") || !writer.u8(static_cast<std::uint8_t>(value.removed.size())) ||
        !writer.u8(static_cast<std::uint8_t>(value.added.size()), "added")) return false;
    for (const auto player : value.removed) if (!player || !writer.u32(player, "player")) return false;
    for (const auto& player : value.added) if (!write_entity(writer, player)) return false;
    return true;
}

bool decode(PacketReader& reader, Visibility& value)
{
    std::uint8_t removed, added;
    if (!reader.u32(value.tick, "tick") || !reader.u8(removed, "removed") || !reader.u8(added, "added") ||
        removed > max_visible_entities || added > spawns_per_packet) return false;
    value.removed.resize(removed);
    value.added.resize(added);
    for (auto& player : value.removed) if (!reader.u32(player, "player") || !player) return false;
    for (auto& player : value.added) if (!read_entity(reader, player)) return false;
    return true;
}

}
