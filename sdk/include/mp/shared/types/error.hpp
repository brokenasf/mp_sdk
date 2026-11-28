#pragma once

#include <cstdint>

namespace mp {

enum class Error : std::uint8_t {
    incompatible_protocol = 1,
    server_full,
    invalid_nickname,
    denied,
    invalid_packet,
    rate_limited,
    timeout,
    transport,
    slow_peer,
    server_shutdown
};

const char* error_message(Error error) noexcept;

}
