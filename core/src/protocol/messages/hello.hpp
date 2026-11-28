#pragma once

#include "protocol/packet_kind.hpp"

#include <cstdint>
#include <string>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Hello {
    static constexpr auto kind = Kind::hello;
    std::uint16_t version{};
    std::string nickname;
    bool supports_input{};
};

bool encode(PacketWriter& writer, const Hello& value);
bool decode(PacketReader& reader, Hello& value);

}
