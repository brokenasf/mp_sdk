#pragma once

#include <mp/shared/types/limits.hpp>

#include <string>

namespace mp {

struct ServerConfig {
    std::string bind = "0.0.0.0";
    std::uint16_t port = default_port;
    std::uint16_t capacity = max_players;
    float position_limit = 100000.0f;
};

}
