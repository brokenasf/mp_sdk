#pragma once

#include <mp/shared/types/entity.hpp>

#include <optional>

namespace mp {

struct LocalPlayer {
    PlayerId id{};
    EntityId entity{};
    WorldId world{};
    std::uint32_t world_generation{};
    std::optional<EntityState> pending_state;
    std::uint32_t sequence{};
};

}
