#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/session_info.hpp>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Welcome {
    static constexpr auto kind = Kind::welcome;
    SessionInfo session;
};

bool encode(PacketWriter& writer, const Welcome& value);
bool decode(PacketReader& reader, Welcome& value);

}
