#pragma once

#include <mp/shared/types/player_info.hpp>

#include <string>

namespace mp {

struct ChatMessage {
    PlayerInfo sender;
    std::string text;
};

}
