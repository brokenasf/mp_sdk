#pragma once

#include <mp/shared/types/entity.hpp>

#include <functional>

namespace mp {

struct EntityCallbacks {
    // Synchronous on the session owner thread. Arguments are borrowed for the call.
    // Called for the local entity at admission and after changing worlds.
    std::function<void(const Entity&)> world_changed;
    std::function<void(const Entity&)> spawned;
    std::function<void(EntityId, const EntityState&)> updated;
    std::function<void(EntityId)> despawned;
};

}
