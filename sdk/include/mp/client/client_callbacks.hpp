#pragma once

#include <mp/shared/types/chat_message.hpp>
#include <mp/shared/types/error.hpp>
#include <mp/shared/types/player_state.hpp>
#include <mp/shared/types/session_info.hpp>

#include <functional>

namespace mp {

struct ClientCallbacks {
    std::function<void(const SessionInfo&)> connected;
    std::function<void(const PlayerInfo&)> spawned;
    std::function<void(PlayerId)> despawned;
    std::function<void(PlayerId, const PlayerState&)> remote_state;
    std::function<void(const ChatMessage&)> chat;
    std::function<void(Error)> error;
    std::function<void()> disconnected;
    std::function<void(const ChatResult&)> chat_result;
};

}
