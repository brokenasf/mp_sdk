#pragma once

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>

#include <mp/shared/types/player_info.hpp>
#include <mp/shared/types/player_state.hpp>

namespace mp::wire {

bool write_player(PacketWriter& writer, const PlayerInfo& info);
bool read_player(PacketReader& reader, PlayerInfo& info);
bool write_state(PacketWriter& writer, const PlayerState& state);
bool read_state(PacketReader& reader, PlayerState& state);

}
