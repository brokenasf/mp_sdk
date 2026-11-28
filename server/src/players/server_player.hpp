#pragma once

#include "network/enet/enet_transport.hpp"
#include "protocol/messages/movement.hpp"

#include <mp/shared/time/rate_limit.hpp>
#include <chrono>
#include <optional>

namespace mp {

using ServerClock = std::chrono::steady_clock;

struct ServerPlayer {
    explicit ServerPlayer(PeerId peer, ServerClock::time_point deadline) : peer(peer), deadline(deadline) {}
    PeerId peer;
    ServerClock::time_point deadline;
    PlayerInfo info;
    EntityId entity{};
    std::optional<wire::Movement> pending;
    std::optional<std::uint32_t> last_sequence;
    ServerClock::time_point state_at{};
    ServerClock::time_point next_chat{};
    std::vector<std::pair<EntityId, std::uint32_t>> visible; // ID and the observed world generation.
    RateLimit receive_limit{96, 64};
    RateLimit movement_limit{tick_hz, 8};
    unsigned invalid_packets{};
    bool closing{};
};

}
