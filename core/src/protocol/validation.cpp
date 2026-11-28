#include "validation.hpp"

#include <algorithm>
#include <cmath>

namespace mp::wire {

bool allowed_text(std::string_view text) noexcept
{
    return text.find_first_not_of(' ') != std::string_view::npos &&
        std::none_of(text.begin(), text.end(), [](unsigned char byte) { return byte < 32 || byte == 127; });
}

bool valid_state(const PlayerState& state, float position_limit) noexcept
{
    if (!std::isfinite(state.yaw) || std::abs(state.yaw) > 3.14159265f) return false;
    for (float axis : state.position) {
        if (!std::isfinite(axis) || std::abs(axis) > position_limit) return false;
    }
    return true;
}

bool valid_state(const EntityState& state, float position_limit) noexcept
{
    for (float axis : state.position) {
        if (!std::isfinite(axis) || std::abs(axis) > position_limit) return false;
    }
    for (float axis : state.velocity) if (!std::isfinite(axis)) return false;
    double norm = 0;
    for (float axis : state.rotation) norm += static_cast<double>(axis) * axis;
    return std::abs(norm - 1.0) <= 0.001;
}

EntityState from_player_state(const PlayerState& state) noexcept
{
    EntityState entity;
    entity.position = state.position;
    entity.rotation[2] = std::sin(state.yaw / 2);
    entity.rotation[3] = std::cos(state.yaw / 2);
    return entity;
}

PlayerState to_player_state(const EntityState& state) noexcept
{
    const auto& q = state.rotation;
    const auto yaw = std::atan2(2 * (q[3] * q[2] + q[0] * q[1]),
                                1 - 2 * (q[1] * q[1] + q[2] * q[2]));
    return {state.position, yaw};
}

bool newer(std::uint32_t candidate, std::uint32_t previous) noexcept
{
    const auto difference = candidate - previous;
    return difference && difference < 0x80000000u;
}

}
