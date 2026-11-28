#pragma once

#include <mp/shared/types/player_info.hpp>

#include <functional>

namespace mp {

struct ServerCallbacks {
    // Called after admission or removal, on the session's owner thread.
    // PlayerInfo is borrowed for the call. Callbacks must not throw or reenter
    // start(), tick(), or stop(). Call stop() explicitly to notify on shutdown.
    std::function<void(const PlayerInfo&)> connected;
    std::function<void(const PlayerInfo&)> disconnected;
};

}
