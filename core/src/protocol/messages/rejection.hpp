#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/error.hpp>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Rejection {
    static constexpr auto kind = Kind::rejection;
    Error error{};
};

bool encode(PacketWriter& writer, const Rejection& value);
bool decode(PacketReader& reader, Rejection& value);

}
