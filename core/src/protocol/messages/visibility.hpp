#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/limits.hpp>
#include <mp/shared/types/player_info.hpp>
#include <vector>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

inline constexpr std::size_t spawns_per_packet = (max_packet_bytes - 8) / (6 + max_nickname_bytes);

struct Visibility {
    static constexpr auto kind = Kind::visibility;
    std::uint32_t tick{};
    std::vector<PlayerId> removed;
    std::vector<PlayerInfo> added;
};

bool encode(PacketWriter& writer, const Visibility& value);
bool decode(PacketReader& reader, Visibility& value);

}
