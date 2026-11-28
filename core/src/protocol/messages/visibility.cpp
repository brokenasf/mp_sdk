#include "visibility.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Visibility& value)
{
    if (value.removed.size() > max_visible_players || value.added.size() > spawns_per_packet ||
        !writer.u32(value.tick) || !writer.u8(static_cast<std::uint8_t>(value.removed.size())) ||
        !writer.u8(static_cast<std::uint8_t>(value.added.size()))) return false;
    for (const auto player : value.removed) if (!player || !writer.u32(player)) return false;
    for (const auto& player : value.added) if (!write_player(writer, player)) return false;
    return true;
}

bool decode(PacketReader& reader, Visibility& value)
{
    std::uint8_t removed, added;
    if (!reader.u32(value.tick) || !reader.u8(removed) || !reader.u8(added) ||
        removed > max_visible_players || added > spawns_per_packet) return false;
    value.removed.resize(removed);
    value.added.resize(added);
    for (auto& player : value.removed) if (!reader.u32(player) || !player) return false;
    for (auto& player : value.added) if (!read_player(reader, player)) return false;
    return true;
}

}
