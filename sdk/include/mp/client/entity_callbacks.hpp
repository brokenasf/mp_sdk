#pragma once

#include <mp/shared/types/input.hpp>

#include <functional>

namespace mp {

struct EntityCallbacks {
    // Synchronous on the session owner thread. Arguments are borrowed for the call.
    // Called for the local entity at admission, teleport and world change.
    std::function<void(const Entity&)> world_changed;
    std::function<void(const Entity&)> spawned;
    std::function<void(EntityId, const EntityState&)> updated;
    std::function<void(EntityId)> despawned;
    InputSimulation simulate_input;
    // Published by tick after prediction or reconciliation. The sequence is the
    // last input processed by the server, including inputs it rejected.
    std::function<void(const EntityState&, std::uint32_t)> local_state;
};

}
