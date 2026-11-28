#include "fields.hpp"

#include <mp/shared/types/limits.hpp>
#include "validation.hpp"
#include <limits>

namespace mp::wire {

bool write_player(PacketWriter& writer, const PlayerInfo& info)
{
    return info.id && !info.nickname.empty() && writer.u32(info.id) &&
           writer.utf8(info.nickname, max_nickname_bytes);
}

bool read_player(PacketReader& reader, PlayerInfo& info)
{
    return reader.u32(info.id) && info.id && reader.utf8(info.nickname, max_nickname_bytes) &&
           !info.nickname.empty();
}

bool write_state(PacketWriter& writer, const EntityState& state)
{
    if (!valid_state(state, std::numeric_limits<float>::max())) return false;
    for (float axis : state.position) if (!writer.f32(axis)) return false;
    for (float axis : state.rotation) if (!writer.f32(axis)) return false;
    for (float axis : state.velocity) if (!writer.f32(axis)) return false;
    return writer.u32(state.animation);
}

bool read_state(PacketReader& reader, EntityState& state)
{
    for (float& axis : state.position) if (!reader.f32(axis)) return false;
    for (float& axis : state.rotation) if (!reader.f32(axis)) return false;
    for (float& axis : state.velocity) if (!reader.f32(axis)) return false;
    return reader.u32(state.animation) && valid_state(state, std::numeric_limits<float>::max());
}

bool write_entity(PacketWriter& writer, const Entity& entity)
{
    if (!entity.id || !writer.u32(entity.id) || !writer.u32(entity.world) ||
        !writer.u8(static_cast<std::uint8_t>(entity.kind)) || !write_state(writer, entity.state)) return false;
    if (entity.kind == EntityKind::player) return write_player(writer, entity.player);
    return entity.kind == EntityKind::object && !entity.player.id;
}

bool read_entity(PacketReader& reader, Entity& entity)
{
    std::uint8_t kind;
    if (!reader.u32(entity.id) || !entity.id || !reader.u32(entity.world) ||
        !reader.u8(kind) || !read_state(reader, entity.state)) return false;
    entity.kind = static_cast<EntityKind>(kind);
    if (entity.kind == EntityKind::player) return read_player(reader, entity.player);
    entity.player = {};
    return entity.kind == EntityKind::object;
}

}
