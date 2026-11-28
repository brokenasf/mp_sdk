#pragma once

#include <mp/shared/types/player_id.hpp>

#include <cstdint>

namespace mp {

struct SessionInfo {
    PlayerId player{};
    std::uint16_t capacity{};
};

}
