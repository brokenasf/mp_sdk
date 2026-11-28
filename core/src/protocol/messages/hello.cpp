#include "hello.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Hello& value)
{
    return writer.u16(value.version) && writer.utf8(value.nickname, max_nickname_bytes);
}

bool decode(PacketReader& reader, Hello& value)
{
    return reader.u16(value.version) && reader.utf8(value.nickname, max_nickname_bytes);
}

}
