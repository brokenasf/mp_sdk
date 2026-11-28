#include "validation.hpp"

#include <cmath>

namespace mp::wire {

bool valid_state(const PlayerState& state, float position_limit) noexcept
{
    if (!std::isfinite(state.yaw) || std::abs(state.yaw) > 3.14159265f) return false;
    for (float axis : state.position) {
        if (!std::isfinite(axis) || std::abs(axis) > position_limit) return false;
    }
    return true;
}

bool newer(std::uint32_t candidate, std::uint32_t previous) noexcept
{
    const auto difference = candidate - previous;
    return difference && difference < 0x80000000u;
}

}
