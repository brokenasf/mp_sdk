#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/limits.hpp>
#include <mp/shared/types/player_id.hpp>
#include <mp/shared/types/player_state.hpp>
#include <vector>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Sample {
    PlayerId id{};
    PlayerState state;
};
inline constexpr std::size_t samples_per_packet = (max_packet_bytes - 7) / 20;

struct Snapshot {
    static constexpr auto kind = Kind::snapshot;
    std::uint32_t tick{};
    std::vector<Sample> players;
};

bool encode(PacketWriter& writer, const Snapshot& value);
bool decode(PacketReader& reader, Snapshot& value);

}
