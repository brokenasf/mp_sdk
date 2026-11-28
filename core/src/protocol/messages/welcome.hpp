#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/session_info.hpp>
#include <mp/shared/types/input.hpp>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct WorldChanged {
    static constexpr auto kind = Kind::world_changed;
    std::uint32_t generation{};
    Entity local;
};

struct Welcome {
    static constexpr auto kind = Kind::welcome;
    SessionInfo session;
    WorldChanged world;
    MovementMode mode = MovementMode::state;
    std::uint8_t snapshots_per_second = snapshot_hz;
};

bool encode(PacketWriter& writer, const WorldChanged& value);
bool decode(PacketReader& reader, WorldChanged& value);
bool encode(PacketWriter& writer, const Welcome& value);
bool decode(PacketReader& reader, Welcome& value);

}
