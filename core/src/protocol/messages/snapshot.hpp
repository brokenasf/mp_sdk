#pragma once

#include "protocol/fields.hpp"
#include "protocol/packet_kind.hpp"

#include <vector>

namespace mp::wire {

struct Sample {
    EntityId id{};
    EntityState state;
    std::uint8_t mask = all_state_fields;
};
inline constexpr std::size_t snapshot_header_bytes =
    sizeof(std::uint16_t) + 4 * sizeof(std::uint32_t) + 3 * sizeof(std::uint8_t);
inline constexpr std::size_t samples_per_packet =
    (max_packet_bytes - snapshot_header_bytes) / (sizeof(EntityId) + entity_state_bytes + sizeof(std::uint8_t));
inline constexpr auto max_snapshot_parts = (max_visible_entities + samples_per_packet - 1) / samples_per_packet;

struct Snapshot {
    static constexpr auto kind = Kind::snapshot;
    std::uint32_t tick{};
    std::uint32_t world_generation{};
    std::vector<Sample> entities;
    std::uint32_t visibility_tick{};
    std::uint32_t baseline{}; // Zero for ordinary full state.
    std::uint8_t part{};
    std::uint8_t parts{}; // Nonzero for a full baseline. Zero with a baseline ID is a delta.

    bool delta() const noexcept { return baseline && !parts; }
};

struct BaselineControl {
    static constexpr auto kind = Kind::baseline_control;
    std::uint32_t world_generation{};
    std::uint32_t visibility_tick{};
    std::uint32_t baseline{}; // Zero requests a full baseline.
};

bool encode(PacketWriter& writer, const BaselineControl& value);
bool decode(PacketReader& reader, BaselineControl& value);
bool encode(PacketWriter& writer, const Snapshot& value);
bool decode(PacketReader& reader, Snapshot& value);

}
