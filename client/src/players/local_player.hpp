#pragma once

#include <mp/shared/types/player_id.hpp>
#include <mp/shared/types/player_state.hpp>

#include <optional>

namespace mp {

struct LocalPlayer {
    PlayerId id{};
    std::optional<PlayerState> pending_state;
    std::uint32_t sequence{};
};

}
