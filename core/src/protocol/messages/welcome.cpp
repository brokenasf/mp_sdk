#include "welcome.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Welcome& value)
{
    return writer.u32(value.session.player) && writer.u16(value.session.capacity);
}

bool decode(PacketReader& reader, Welcome& value)
{
    return reader.u32(value.session.player) && value.session.player &&
           reader.u16(value.session.capacity) && value.session.capacity && value.session.capacity <= max_players;
}

}
