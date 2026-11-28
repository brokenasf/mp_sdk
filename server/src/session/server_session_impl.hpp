#pragma once

#include <mp/server/server_session.hpp>
#include <mp/shared/types/error.hpp>
#include "players/server_player.hpp"
#include "entities/entity_registry.hpp"
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "streaming/visibility_query.hpp"

#include <deque>
#include <unordered_map>

namespace mp {

struct ServerSession::Impl {
    Impl(ServerConfig config, std::unique_ptr<ServerRules> rules, PacketRegistry packets,
         ServerCallbacks callbacks);

    bool send(ServerPlayer& player, wire::Channel channel, const PacketWriter& packet);
    void track_udp();
    void retire(const ServerPlayer& player);
    void remove(PeerId peer);
    void close(ServerPlayer& player, Error error, bool send_reason);
    void reject(ServerPlayer& player, Error error);
    void invalid(ServerPlayer& player);
    void join(ServerPlayer& player, PacketReader& reader);
    void movement(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now);
    void input(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now);
    void simulate_input(ServerPlayer& player);
    void chat(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now);
    void receive(ServerPlayer& player, const EnetTransport::Event& event, ServerClock::time_point now);
    void simulate(ServerClock::time_point now);
    void update_visibility();
    void send_snapshots(ServerClock::time_point now);
    void baseline_control(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now);
    ServerPlayer* find(PlayerId id);
    const ServerPlayer* find(PlayerId id) const;
    Entity describe(EntityId id, const EntityRegistry::Entry& entry) const;

    ServerConfig config;
    std::unique_ptr<ServerRules> rules;
    PacketRegistry packets;
    ServerCallbacks callbacks;
    EnetTransport transport;
    ServerMetrics metrics;
    std::unordered_map<PeerId, ServerPlayer> peers;
    std::unordered_map<PlayerId, PeerId> players;
    std::deque<ServerClock::time_point> chat_times;
    VisibilityQuery visibility;
    EntityRegistry entities;
    VisibilityQuery::Candidates player_candidates;
    VisibilityQuery::Candidates object_candidates;
    std::vector<EntityId> nearest_players;
    std::vector<EntityId> nearest_objects;
    std::vector<EntityId> nearest_ids;
    std::vector<std::pair<EntityId, std::uint32_t>> nearest;
    wire::Visibility changes;
    wire::Snapshot snapshot;
    PlayerId next_player = 1;
    std::uint32_t sequence{};
    ServerClock::time_point next_tick{};
    ServerClock::time_point next_visibility{};
    ServerClock::time_point next_snapshot{};
    bool running{};
    bool ticking{};
};

}
