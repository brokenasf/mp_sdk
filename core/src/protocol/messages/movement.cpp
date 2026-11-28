#include "movement.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Movement& value)
{
    return writer.u32(value.sequence) && writer.u32(value.world_generation) && write_state(writer, value.state);
}

bool decode(PacketReader& reader, Movement& value)
{
    return reader.u32(value.sequence) && reader.u32(value.world_generation) && read_state(reader, value.state);
}

}
