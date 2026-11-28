#pragma once

#include <mp/shared/types/player_info.hpp>

#include <array>
#include <cstdint>

namespace mp {

using EntityId = std::uint32_t;
using WorldId = std::uint32_t;
using AnimationStateId = std::uint32_t;

enum class EntityKind : std::uint8_t { player = 1, object = 2 };

struct EntityState {
    std::array<float, 3> position{};
    std::array<float, 4> rotation{0, 0, 0, 1}; // Unit quaternion (x, y, z, w), +Z up.
    std::array<float, 3> velocity{}; // World units per second.
    AnimationStateId animation{}; // Zero is the default; other IDs are consumer-defined.
};

struct Entity {
    EntityId id{};
    WorldId world{};
    EntityKind kind = EntityKind::object;
    EntityState state;
    PlayerInfo player; // Empty for objects.
};

}
