#pragma once

#include <mp/shared/types/error.hpp>
#include <mp/shared/types/player_info.hpp>

#include <optional>
#include <string>

namespace mp {

struct ChatMessage {
    PlayerInfo sender;
    std::string text;
};

struct ChatResult {
    std::uint32_t request{};
    // Empty on acceptance. The broadcast carries the display text separately.
    std::optional<Error> error;
};

}
