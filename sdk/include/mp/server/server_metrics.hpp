#pragma once

#include <mp/server/channel_metrics.hpp>

#include <array>
#include <cstddef>

namespace mp {

struct ServerMetrics {
    std::size_t active_players{};
    std::size_t max_peer_queue_bytes{};
    std::size_t peak_peer_queue_bytes{};
    std::size_t max_receive_events{};
    std::uint64_t ticks{};
    std::uint64_t tick_overruns{};
    std::uint64_t last_tick_us{};
    std::uint64_t max_tick_us{};
    std::array<std::uint64_t, 52> tick_ms_histogram{};
    std::array<ChannelMetrics, 3> channels{};
    std::array<std::uint64_t, 11> rejections{};
    std::uint64_t udp_sent_bytes{};
    std::uint64_t udp_received_bytes{};
};

}
