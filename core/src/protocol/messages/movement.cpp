#include "movement.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Movement& value)
{
    return writer.u32(value.sequence) && write_state(writer, value.state);
}

bool decode(PacketReader& reader, Movement& value)
{
    return reader.u32(value.sequence) && read_state(reader, value.state);
}

}
