#pragma once

#include <cstdint>

namespace mp {

struct ChannelMetrics {
    std::uint64_t received_packets{};
    std::uint64_t received_bytes{};
    std::uint64_t sent_packets{};
    std::uint64_t sent_bytes{};
};

}
