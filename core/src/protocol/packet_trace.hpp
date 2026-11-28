#pragma once

#include "channel.hpp"

#include <mp/shared/protocol/packet_reader.hpp>

namespace mp { class Log; }

namespace mp::wire {

void trace_field(std::string& trace, std::size_t offset, std::string_view type,
                 std::string_view name, double value, bool valid) noexcept;
void trace_packet(Log*, std::string_view direction, Channel channel, std::size_t peer,
                  const std::uint8_t* data, std::size_t size, std::string_view fields,
                  std::string_view outcome, std::uint16_t fallback_kind = 0) noexcept;

struct ReceivedPacketTrace {
    Log* log;
    Channel channel;
    std::size_t peer;
    const std::uint8_t* data;
    std::size_t size;
    const PacketReader& reader;

    ~ReceivedPacketTrace()
    {
        trace_packet(log, "rx", channel, peer, data, size, reader.trace(),
                     reader.done() ? "consumed" : "incomplete");
    }
};

}
