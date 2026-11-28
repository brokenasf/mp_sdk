#include "chat.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Chat& value)
{
    return write_player(writer, value.message.sender) && !value.message.text.empty() &&
           writer.utf8(value.message.text, max_chat_bytes, "text");
}

bool decode(PacketReader& reader, Chat& value)
{
    return read_player(reader, value.message.sender) &&
           reader.utf8(value.message.text, max_chat_bytes, "text") && !value.message.text.empty();
}

}
