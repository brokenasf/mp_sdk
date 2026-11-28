#pragma once

#include "network/enet/enet_transport.hpp"
#include "protocol/messages/movement.hpp"
#include "protocol/messages/snapshot.hpp"

#include <mp/shared/time/rate_limit.hpp>
#include <chrono>
#include <optional>
#include <map>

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
    std::map<std::uint32_t, InputCommand> inputs;
    std::uint32_t processed_input{};
    ServerClock::time_point state_at{};
    ServerClock::time_point next_chat{};
    std::vector<std::pair<EntityId, std::uint32_t>> visible; // ID and the observed world generation.
    struct Baseline {
        std::uint32_t id{};
        std::uint32_t tick{};
        std::vector<wire::Sample> samples;
    };
    std::uint32_t visibility_tick{};
    std::uint32_t next_baseline{};
    Baseline confirmed;
    Baseline pending_baseline;
    ServerClock::time_point next_baseline_send{};
    RateLimit recovery_limit{1, 2};
    RateLimit receive_limit{96, 64};
    RateLimit movement_limit{tick_hz, 8};
    RateLimit script_limit{12, 8};
    std::optional<std::uint64_t> initial_world_events;
    bool resource_capable{};
    unsigned invalid_packets{};
    bool closing{};
};

}
