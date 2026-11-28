#pragma once

#include <mp/shared/types/entity.hpp>
#include <mp/shared/types/player_state.hpp>

#include <chrono>
#include <string_view>

namespace mp {

class ServerRules {
public:
    virtual ~ServerRules() = default;
    virtual bool allow_join(std::string_view nickname);
    virtual bool allow_movement(const PlayerInfo& player, const PlayerState* previous,
                                const PlayerState& proposed, std::chrono::milliseconds elapsed);
    virtual bool allow_chat(const PlayerInfo& player, std::string_view message);

    // The default applies allow_movement to position and yaw. Override to validate
    // the full state. Previous is null before the first accepted state at admission.
    // Arguments are borrowed for the call.
    virtual bool allow_entity_movement(const PlayerInfo& player, const EntityState* previous,
                                       const EntityState& proposed, std::chrono::milliseconds elapsed);
};

}
