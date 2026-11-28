#pragma once

#include "protocol/packet_kind.hpp"

#include <string>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct ChatRequest {
    static constexpr auto kind = Kind::chat_request;
    std::string text;
};

bool encode(PacketWriter& writer, const ChatRequest& value);
bool decode(PacketReader& reader, ChatRequest& value);

}
