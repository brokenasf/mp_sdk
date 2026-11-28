#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/player_state.hpp>
#include <cstdint>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Movement {
    static constexpr auto kind = Kind::movement;
    std::uint32_t sequence{};
    PlayerState state;
};

bool encode(PacketWriter& writer, const Movement& value);
bool decode(PacketReader& reader, Movement& value);

}
