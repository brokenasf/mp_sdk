#pragma once

#include "protocol/channel.hpp"

#include <mp/shared/protocol/packet_writer.hpp>
#include <mp/shared/types/limits.hpp>

#include <array>
#include <memory>
#include <string>
#include <vector>

struct _ENetAddress;
struct _ENetHost;

namespace mp {

class Log;

using PeerId = std::size_t;

class EnetTransport {
public:
    struct Event {
        enum class Type { connected, received, disconnected };
        Type type{};
        PeerId peer{};
        std::uint8_t channel{};
        std::uint32_t reason{};
        std::array<std::uint8_t, max_packet_bytes> bytes;
        std::size_t size{};
        bool resources{}; // Negotiated on connect; old peers request three channels.
    };

    enum class Send { sent, failed, queue_full };
    static constexpr std::size_t reliable_limit = 64 * 1024;

    bool listen(const std::string& address, std::uint16_t port, std::size_t slots, bool resources = false);
    PeerId connect(const std::string& address, std::uint16_t port, bool resources = false);
    bool supports_resources(PeerId peer) const noexcept;
    int poll(Event& event);
    void set_packet_log(Log* log) noexcept { packet_log_ = log; }
    Send send(PeerId peer, wire::Channel channel, const PacketWriter& packet);
    void disconnect(PeerId peer, std::uint32_t reason, bool after_sending);
    void flush();
    void close();
    std::uint16_t port() const noexcept;
    std::size_t max_queue_bytes() const noexcept;
    struct PeerQuality { std::uint32_t rtt_ms{}; double loss{}; };
    PeerQuality peer_quality(PeerId peer) const noexcept;
    std::pair<std::uint32_t, std::uint32_t> take_udp_bytes() noexcept;

private:
    bool open(const _ENetAddress* address, std::size_t slots, bool resources);

    struct DestroyHost { void operator()(_ENetHost* host) const noexcept; };
    std::vector<std::size_t> reliable_bytes_;
    std::unique_ptr<_ENetHost, DestroyHost> host_;
    Log* packet_log_{};
};

}
