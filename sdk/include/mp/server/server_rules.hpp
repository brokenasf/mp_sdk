#pragma once

#include <mp/shared/types/player_info.hpp>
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
};

}
