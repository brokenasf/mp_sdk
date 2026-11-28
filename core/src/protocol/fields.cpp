#include "fields.hpp"

#include <mp/shared/types/limits.hpp>
#include <cmath>

namespace mp::wire {

bool write_player(PacketWriter& writer, const PlayerInfo& info)
{
    return info.id && !info.nickname.empty() && writer.u32(info.id) &&
           writer.utf8(info.nickname, max_nickname_bytes);
}

bool read_player(PacketReader& reader, PlayerInfo& info)
{
    return reader.u32(info.id) && info.id && reader.utf8(info.nickname, max_nickname_bytes) &&
           !info.nickname.empty();
}

bool write_state(PacketWriter& writer, const PlayerState& state)
{
    for (float axis : state.position) if (!writer.f32(axis)) return false;
    return writer.f32(state.yaw);
}

bool read_state(PacketReader& reader, PlayerState& state)
{
    for (float& axis : state.position) if (!reader.f32(axis)) return false;
    return reader.f32(state.yaw) && std::abs(state.yaw) <= 3.14159265f;
}

}
