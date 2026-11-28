#pragma once

#include <mp/server/server_callbacks.hpp>
#include <mp/server/server_config.hpp>
#include <mp/server/server_metrics.hpp>
#include <mp/server/server_rules.hpp>
#include <mp/shared/protocol/packet_registry.hpp>

#include <memory>

namespace mp {

class ServerSession {
public:
    explicit ServerSession(ServerConfig config = {}, std::unique_ptr<ServerRules> rules = {},
                           PacketRegistry packets = {});
    ServerSession(ServerConfig config, std::unique_ptr<ServerRules> rules,
                  PacketRegistry packets, ServerCallbacks callbacks);
    ~ServerSession();

    // Use one owner thread. Pump frequently to service sockets between simulation ticks.
    bool start();
    void tick();
    void stop();
    bool send_packet(PlayerId player, std::uint16_t id, const std::any& value);
    std::uint16_t port() const noexcept;
    const ServerMetrics& metrics() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
