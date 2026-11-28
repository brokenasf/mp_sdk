#pragma once

#include <array>

namespace mp {

struct PlayerState {
    std::array<float, 3> position{};
    float yaw{}; // Radians, normalized to [-pi, pi].
};

}
