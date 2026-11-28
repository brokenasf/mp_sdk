#pragma once

#include <mp/shared/types/input.hpp>

namespace sandbox {

inline bool simulate(const mp::EntityState& previous, const mp::InputCommand& command,
                     std::chrono::milliseconds step, mp::EntityState& next)
{
    if (command.bytes.size() != 1 || command.bytes.front() > 2) return false;
    next = previous;
    const auto action = command.bytes.front();
    next.velocity[0] = action == 2 ? 50.0f : action == 1 ? 5.0f : 0.0f;
    next.position[0] += next.velocity[0] * std::chrono::duration<float>(step).count();
    next.animation = action != 0;
    return true;
}

}
