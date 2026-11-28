#include "rejection.hpp"

#include "protocol/fields.hpp"
#include <mp/shared/types/limits.hpp>

namespace mp::wire {

bool encode(PacketWriter& writer, const Rejection& value)
{
    return writer.u8(static_cast<std::uint8_t>(value.error), "error");
}

bool decode(PacketReader& reader, Rejection& value)
{
    std::uint8_t error;
    if (!reader.u8(error, "error") || error < static_cast<std::uint8_t>(Error::incompatible_protocol) ||
        error > static_cast<std::uint8_t>(Error::server_shutdown)) return false;
    value.error = static_cast<Error>(error);
    return true;
}

}
