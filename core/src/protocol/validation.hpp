#pragma once

#include <mp/shared/types/player_state.hpp>

#include <cstdint>

namespace mp::wire {

bool valid_state(const PlayerState& state, float position_limit) noexcept;
bool newer(std::uint32_t candidate, std::uint32_t previous) noexcept;

}
