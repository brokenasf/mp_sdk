#pragma once

#include <mp/shared/types/input.hpp>

#include <optional>

#include <string>

namespace mp {

struct ServerConfig {
    std::string bind = "0.0.0.0";
    std::uint16_t port = default_port;
    std::uint16_t capacity = max_players;
    float position_limit = 100000.0f;
    unsigned snapshots_per_second = snapshot_hz;
    std::optional<float> streaming_radius{};
    MovementMode movement_mode = MovementMode::state;
    InputSimulation simulate_input{};
};

}
