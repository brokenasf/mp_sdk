#pragma once

#include <mp/server/server_callbacks.hpp>
#include <mp/server/server_config.hpp>
#include <mp/server/server_metrics.hpp>
#include <mp/server/server_rules.hpp>
#include <mp/shared/protocol/packet_registry.hpp>

#include <mp/shared/types/entity.hpp>

#include <memory>
#include <optional>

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
    // World operations run on the owner thread. Zero owner means server ownership.
    // A nonzero owner must be an active player in the requested world.
    EntityId create_object(WorldId world, const EntityState& state = {}, PlayerId owner = 0);
    std::optional<Entity> entity(EntityId id) const;
    EntityId player_entity(PlayerId player) const;
    bool update_object(EntityId id, const EntityState& state);
    bool destroy_object(EntityId id);
    bool set_player_world(PlayerId player, WorldId world, const EntityState& spawn);
    std::uint16_t port() const noexcept;
    const ServerMetrics& metrics() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
