#pragma once

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>

#include <mp/shared/types/entity.hpp>
#include <mp/shared/types/limits.hpp>

#include <tuple>

namespace mp::wire {

// Fixed wire fields are encoded individually. Each state scalar occupies 32 bits.
inline constexpr std::size_t entity_state_bytes = sizeof(std::uint32_t) *
    (std::tuple_size<decltype(EntityState::position)>::value +
     std::tuple_size<decltype(EntityState::rotation)>::value +
     std::tuple_size<decltype(EntityState::velocity)>::value + 1);
inline constexpr std::size_t max_entity_bytes =
    sizeof(EntityId) + sizeof(WorldId) + sizeof(std::uint8_t) + entity_state_bytes +
    sizeof(PlayerId) + sizeof(std::uint16_t) + max_nickname_bytes;

bool write_player(PacketWriter& writer, const PlayerInfo& info);
bool read_player(PacketReader& reader, PlayerInfo& info);
bool write_state(PacketWriter& writer, const EntityState& state);
bool read_state(PacketReader& reader, EntityState& state);

bool write_entity(PacketWriter& writer, const Entity& entity);
bool read_entity(PacketReader& reader, Entity& entity);

}
