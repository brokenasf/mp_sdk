#include "chat_request.hpp"

#include "protocol/validation.hpp"
#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const ChatRequest& value)
{
    return value.request && writer.u32(value.request, "request") && allowed_text(value.text) &&
        writer.utf8(value.text, max_chat_bytes, "text");
}

bool decode(PacketReader& reader, ChatRequest& value)
{
    return reader.u32(value.request, "request") && value.request && reader.utf8(value.text, max_chat_bytes, "text") &&
        allowed_text(value.text);
}

bool encode(PacketWriter& writer, const ChatReply& value)
{
    return value.result.request && writer.u32(value.result.request, "request") &&
        writer.u8(value.result.error ? static_cast<std::uint8_t>(*value.result.error) : 0, "error");
}

bool decode(PacketReader& reader, ChatReply& value)
{
    std::uint8_t error{};
    if (!reader.u32(value.result.request, "request") || !value.result.request || !reader.u8(error, "error")) return false;
    switch (error) {
    case 0: value.result.error.reset(); break;
    case static_cast<std::uint8_t>(Error::invalid_packet):
    case static_cast<std::uint8_t>(Error::rate_limited):
    case static_cast<std::uint8_t>(Error::denied): value.result.error = static_cast<Error>(error); break;
    default: return false;
    }
    return true;
}

}
