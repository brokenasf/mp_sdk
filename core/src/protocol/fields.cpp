#include "fields.hpp"

#include <mp/shared/types/limits.hpp>
#include "validation.hpp"
#include <array>
#include <limits>

namespace mp::wire {

bool write_player(PacketWriter& writer, const PlayerInfo& info)
{
    return info.id && !info.nickname.empty() && writer.u32(info.id, "id") &&
           writer.utf8(info.nickname, max_nickname_bytes, "nickname");
}

bool read_player(PacketReader& reader, PlayerInfo& info)
{
    return reader.u32(info.id, "id") && info.id && reader.utf8(info.nickname, max_nickname_bytes, "nickname") &&
           !info.nickname.empty();
}

namespace {
constexpr std::uint8_t position = 1, rotation = 2, velocity = 4, animation = 8;
constexpr std::array<std::string_view, 3> position_names{"position.x", "position.y", "position.z"};
constexpr std::array<std::string_view, 4> rotation_names{"rotation.x", "rotation.y", "rotation.z", "rotation.w"};
constexpr std::array<std::string_view, 3> velocity_names{"velocity.x", "velocity.y", "velocity.z"};

template<class Packet, class Vector, std::size_t Size>
bool vector_fields(Packet& packet, Vector& values, const std::array<std::string_view, Size>& names)
{
    for (std::size_t i = 0; i < Size; ++i) {
        if (!packet.f32(values[i], names[i])) return false;
    }
    return true;
}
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
    return (!(mask & position) || vector_fields(writer, state.position, position_names)) &&
           (!(mask & rotation) || vector_fields(writer, state.rotation, rotation_names)) &&
           (!(mask & velocity) || vector_fields(writer, state.velocity, velocity_names)) &&
           (!(mask & animation) || writer.u32(state.animation, "animation"));
}

bool read_state(PacketReader& reader, EntityState& state, std::uint8_t mask)
{
    return (!(mask & position) || vector_fields(reader, state.position, position_names)) &&
           (!(mask & rotation) || vector_fields(reader, state.rotation, rotation_names)) &&
           (!(mask & velocity) || vector_fields(reader, state.velocity, velocity_names)) &&
           (!(mask & animation) || reader.u32(state.animation, "animation")) &&
           valid_state(state, std::numeric_limits<float>::max());
}

bool write_entity(PacketWriter& writer, const Entity& entity)
{
    if (!entity.id || !writer.u32(entity.id, "id") || !writer.u32(entity.world, "world") ||
        !writer.u8(static_cast<std::uint8_t>(entity.kind), "entity_kind") || !write_state(writer, entity.state)) return false;
    if (entity.kind == EntityKind::player) return write_player(writer, entity.player);
    return entity.kind == EntityKind::object && !entity.player.id;
}

bool read_entity(PacketReader& reader, Entity& entity)
{
    std::uint8_t kind;
    if (!reader.u32(entity.id, "id") || !entity.id || !reader.u32(entity.world, "world") ||
        !reader.u8(kind, "entity_kind") || !read_state(reader, entity.state)) return false;
    entity.kind = static_cast<EntityKind>(kind);
    if (entity.kind == EntityKind::player) return read_player(reader, entity.player);
    entity.player = {};
    return entity.kind == EntityKind::object;
}

}
