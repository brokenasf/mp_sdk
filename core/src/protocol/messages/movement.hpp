#pragma once

#include "protocol/packet_kind.hpp"

#include <mp/shared/types/input.hpp>
#include <vector>
#include <cstdint>

namespace mp {
class PacketWriter;
class PacketReader;
}

namespace mp::wire {

struct Movement {
    static constexpr auto kind = Kind::movement;
    std::uint32_t sequence{};
    std::uint32_t world_generation{};
    EntityState state;
};

inline constexpr auto inputs_per_packet =
    (max_packet_bytes - 11) / (max_input_bytes + 1);

struct InputBatch {
    static constexpr auto kind = Kind::input_batch;
    std::uint32_t generation{};
    std::uint32_t first{};
    std::vector<InputCommand> commands;
};

struct InputState {
    static constexpr auto kind = Kind::input_state;
    std::uint32_t generation{};
    std::uint32_t tick{};
    std::uint32_t processed{};
    EntityState state;
};

bool encode(PacketWriter& writer, const InputBatch& value);
bool decode(PacketReader& reader, InputBatch& value);
bool encode(PacketWriter& writer, const InputState& value);
bool decode(PacketReader& reader, InputState& value);
bool encode(PacketWriter& writer, const Movement& value);
bool decode(PacketReader& reader, Movement& value);

}
