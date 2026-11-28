#include <mp/server/server_rules.hpp>

#include "protocol/validation.hpp"

namespace mp {

bool ServerRules::allow_join(std::string_view) { return true; }
bool ServerRules::allow_movement(const PlayerInfo&, const PlayerState*, const PlayerState&,
                                 std::chrono::milliseconds) { return true; }
bool ServerRules::allow_chat(const PlayerInfo&, std::string_view) { return true; }

bool ServerRules::allow_entity_movement(const PlayerInfo& player, const EntityState* previous,
                                        const EntityState& proposed, std::chrono::milliseconds elapsed)
{
    const auto old_state = previous ? wire::to_player_state(*previous) : PlayerState{};
    return allow_movement(player, previous ? &old_state : nullptr, wire::to_player_state(proposed), elapsed);
}

}
