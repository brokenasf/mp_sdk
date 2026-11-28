#include <mp/shared/types/error.hpp>

namespace mp {

const char* error_message(Error error) noexcept
{
    switch (error) {
    case Error::incompatible_protocol: return "incompatible protocol version";
    case Error::server_full: return "server full";
    case Error::invalid_nickname: return "invalid nickname";
    case Error::denied: return "rejected by server rules";
    case Error::invalid_packet: return "invalid packet";
    case Error::rate_limited: return "rate limit exceeded";
    case Error::timeout: return "connection timed out";
    case Error::transport: return "transport error";
    case Error::slow_peer: return "reliable queue limit exceeded";
    case Error::server_shutdown: return "server shutdown";
    }
    return "unknown error";
}

}
