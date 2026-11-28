#pragma once

#include "protocol/fields.hpp"
#include "protocol/packet_kind.hpp"

#include <vector>

namespace mp::wire {

inline constexpr std::size_t visibility_header_bytes =
    sizeof(std::uint16_t) + sizeof(std::uint32_t) + 2 * sizeof(std::uint8_t);
inline constexpr std::size_t spawns_per_packet = (max_packet_bytes - visibility_header_bytes) / max_entity_bytes;

struct Visibility {
    static constexpr auto kind = Kind::visibility;
    std::uint32_t tick{};
    std::vector<EntityId> removed;
    std::vector<Entity> added;
};

bool encode(PacketWriter& writer, const Visibility& value);
bool decode(PacketReader& reader, Visibility& value);

}
