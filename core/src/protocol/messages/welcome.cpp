#include "welcome.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const WorldChanged& value)
{
    return value.local.kind == EntityKind::player && writer.u32(value.generation) &&
           write_entity(writer, value.local);
}

bool decode(PacketReader& reader, WorldChanged& value)
{
    return reader.u32(value.generation) && read_entity(reader, value.local) &&
           value.local.kind == EntityKind::player;
}

bool encode(PacketWriter& writer, const Welcome& value)
{
    return writer.u32(value.session.player) && writer.u16(value.session.capacity) && encode(writer, value.world);
}

bool decode(PacketReader& reader, Welcome& value)
{
    return reader.u32(value.session.player) && value.session.player &&
           reader.u16(value.session.capacity) && value.session.capacity && value.session.capacity <= max_players &&
           decode(reader, value.world) && value.world.local.player.id == value.session.player;
}

}
