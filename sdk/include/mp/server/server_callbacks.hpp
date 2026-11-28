#pragma once

#include <mp/shared/types/player_info.hpp>

#include <functional>
#include <string_view>

namespace mp {

struct ServerCallbacks {
    // Called after admission or removal, on the session's owner thread.
    // PlayerInfo is borrowed for the call. Callbacks must not throw or reenter
    // start(), tick(), or stop(). Call stop() explicitly to notify on shutdown.
    std::function<void(const PlayerInfo&)> connected;
    std::function<void(const PlayerInfo&)> disconnected;
    // Optional additional policy after session readiness and per-player rate checks.
    std::function<bool(const PlayerInfo&, std::string_view resource, std::string_view event)> allow_script_event;
};

}
