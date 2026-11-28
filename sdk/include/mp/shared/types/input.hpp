#pragma once

#include <mp/shared/types/entity.hpp>
#include <mp/shared/types/limits.hpp>

#include <chrono>
#include <functional>
#include <vector>

namespace mp {

enum class MovementMode : std::uint8_t { state, input };
inline constexpr std::size_t max_input_bytes = 32;
inline constexpr std::size_t max_pending_inputs = 32;
inline constexpr auto simulation_step = std::chrono::milliseconds(1000 / tick_hz);

struct InputCommand {
    std::vector<std::uint8_t> bytes;
};

// Called on the owner thread, including during replay. Derive the output solely
// from the arguments, with no side effects. False rejects the command.
using InputSimulation = std::function<bool(const EntityState&, const InputCommand&,
                                          std::chrono::milliseconds, EntityState&)>;

}
