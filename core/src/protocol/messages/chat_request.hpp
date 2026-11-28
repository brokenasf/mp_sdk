#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/chat_message.hpp>

#include <string>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct ChatRequest {
    static constexpr auto kind = Kind::chat_request;
    std::uint32_t request{};
    std::string text;
};

struct ChatReply {
    static constexpr auto kind = Kind::chat_result;
    ChatResult result;
};

bool encode(PacketWriter& writer, const ChatRequest& value);
bool decode(PacketReader& reader, ChatRequest& value);
bool encode(PacketWriter& writer, const ChatReply& value);
bool decode(PacketReader& reader, ChatReply& value);

}
