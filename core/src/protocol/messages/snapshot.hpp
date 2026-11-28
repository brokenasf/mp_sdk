#pragma once

#include "protocol/fields.hpp"
#include "protocol/packet_kind.hpp"

#include <vector>

namespace mp::wire {

struct Sample {
    EntityId id{};
    EntityState state;
};
inline constexpr std::size_t snapshot_header_bytes =
    sizeof(std::uint16_t) + 2 * sizeof(std::uint32_t) + sizeof(std::uint8_t);
inline constexpr std::size_t samples_per_packet =
    (max_packet_bytes - snapshot_header_bytes) / (sizeof(EntityId) + entity_state_bytes);

struct Snapshot {
    static constexpr auto kind = Kind::snapshot;
    std::uint32_t tick{};
    std::uint32_t world_generation{};
    std::vector<Sample> entities;
};

bool encode(PacketWriter& writer, const Snapshot& value);
bool decode(PacketReader& reader, Snapshot& value);

}
