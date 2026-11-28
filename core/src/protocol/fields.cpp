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

namespace {
constexpr std::uint8_t position = 1, rotation = 2, velocity = 4, animation = 8;
}

std::uint8_t changed_state_fields(const EntityState& baseline, const EntityState& state)
{
    return (baseline.position != state.position ? position : 0) |
           (baseline.rotation != state.rotation ? rotation : 0) |
           (baseline.velocity != state.velocity ? velocity : 0) |
           (baseline.animation != state.animation ? animation : 0);
}

void apply_state_fields(EntityState& state, const EntityState& fields, std::uint8_t mask)
{
    if (mask & position) state.position = fields.position;
    if (mask & rotation) state.rotation = fields.rotation;
    if (mask & velocity) state.velocity = fields.velocity;
    if (mask & animation) state.animation = fields.animation;
}

bool write_state(PacketWriter& writer, const EntityState& state, std::uint8_t mask)
{
    if (!valid_state(state, std::numeric_limits<float>::max())) return false;
    if (mask & position) for (float axis : state.position) if (!writer.f32(axis)) return false;
    if (mask & rotation) for (float axis : state.rotation) if (!writer.f32(axis)) return false;
    if (mask & velocity) for (float axis : state.velocity) if (!writer.f32(axis)) return false;
    return !(mask & animation) || writer.u32(state.animation);
}

bool read_state(PacketReader& reader, EntityState& state, std::uint8_t mask)
{
    if (mask & position) for (float& axis : state.position) if (!reader.f32(axis)) return false;
    if (mask & rotation) for (float& axis : state.rotation) if (!reader.f32(axis)) return false;
    if (mask & velocity) for (float& axis : state.velocity) if (!reader.f32(axis)) return false;
    return (!(mask & animation) || reader.u32(state.animation)) &&
           valid_state(state, std::numeric_limits<float>::max());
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
