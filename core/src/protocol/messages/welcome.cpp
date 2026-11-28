#include "welcome.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const WorldChanged& value)
{
    return value.local.kind == EntityKind::player && writer.u32(value.generation, "generation") &&
           write_entity(writer, value.local);
}

bool decode(PacketReader& reader, WorldChanged& value)
{
    return reader.u32(value.generation, "generation") && read_entity(reader, value.local) &&
           value.local.kind == EntityKind::player;
}

bool encode(PacketWriter& writer, const Welcome& value)
{
    return writer.u32(value.session.player, "player") && writer.u16(value.session.capacity, "capacity") && encode(writer, value.world) &&
           writer.u8(static_cast<std::uint8_t>(value.mode)) && writer.u8(value.snapshots_per_second, "snapshots_per_second");
}

bool decode(PacketReader& reader, Welcome& value)
{
    std::uint8_t mode{};
    const bool valid = reader.u32(value.session.player, "player") && value.session.player &&
           reader.u16(value.session.capacity, "capacity") && value.session.capacity && value.session.capacity <= max_players &&
           decode(reader, value.world) && value.world.local.player.id == value.session.player &&
           reader.u8(mode, "mode") && mode <= static_cast<std::uint8_t>(MovementMode::input) &&
           reader.u8(value.snapshots_per_second, "snapshots_per_second") && valid_snapshot_rate(value.snapshots_per_second);
    value.mode = static_cast<MovementMode>(mode);
    return valid;
}

}
