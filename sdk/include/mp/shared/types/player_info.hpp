#pragma once

#include <mp/shared/types/player_id.hpp>

#include <string>

namespace mp {

struct PlayerInfo {
    PlayerId id{};
    std::string nickname;
};

}
