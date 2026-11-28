#include "hello.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Hello& value)
{
    return writer.u16(value.version, "version") && writer.utf8(value.nickname, max_nickname_bytes, "nickname") &&
           (value.version != protocol_version || writer.u8(value.supports_input, "supports_input"));
}

bool decode(PacketReader& reader, Hello& value)
{
    std::uint8_t input{};
    if (!reader.u16(value.version, "version") || !reader.utf8(value.nickname, max_nickname_bytes, "nickname") ||
        (value.version == protocol_version && (!reader.u8(input, "input") || input > 1))) return false;
    value.supports_input = input != 0;
    return true;
}

}
