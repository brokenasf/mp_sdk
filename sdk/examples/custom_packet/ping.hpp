#pragma once

#include <mp/shared/protocol/packet_registry.hpp>

namespace example {

inline constexpr auto ping_packet = mp::first_custom_packet;
struct Ping { std::uint32_t token{}; };

inline bool register_ping(mp::PacketRegistry& packets, std::function<void(mp::PlayerId, const Ping&)> handle)
{
    return packets.add<Ping>(ping_packet, mp::Direction::both,
        [](mp::PacketWriter& writer, const Ping& ping) { return writer.u32(ping.token); },
        [](mp::PacketReader& reader, Ping& ping) { return reader.u32(ping.token); },
        std::move(handle));
}

}
