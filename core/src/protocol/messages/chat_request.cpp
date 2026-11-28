#include "chat_request.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const ChatRequest& value)
{
    return !value.text.empty() && writer.utf8(value.text, max_chat_bytes);
}

bool decode(PacketReader& reader, ChatRequest& value)
{
    return reader.utf8(value.text, max_chat_bytes) && !value.text.empty();
}

}
