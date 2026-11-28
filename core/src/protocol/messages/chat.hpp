#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/chat_message.hpp>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Chat {
    static constexpr auto kind = Kind::chat_message;
    ChatMessage message;
};

bool encode(PacketWriter& writer, const Chat& value);
bool decode(PacketReader& reader, Chat& value);

}
