#pragma once

#include <mp/shared/types/entity.hpp>
#include <mp/shared/types/player_state.hpp>

#include <cstdint>
#include <string_view>

namespace mp::wire {

bool allowed_text(std::string_view text) noexcept;
bool valid_state(const PlayerState& state, float position_limit) noexcept;
bool valid_state(const EntityState& state, float position_limit) noexcept;
EntityState from_player_state(const PlayerState& state) noexcept;
PlayerState to_player_state(const EntityState& state) noexcept;
bool newer(std::uint32_t candidate, std::uint32_t previous) noexcept;

}
