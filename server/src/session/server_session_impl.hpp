#pragma once

#include <mp/server/server_session.hpp>
#include <mp/shared/types/error.hpp>
#include "players/server_player.hpp"
#include "entities/entity_registry.hpp"
#include "platform/windows/diagnostics/log.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "resources/server_resources.hpp"
#include "scripting/script_host.hpp"
#include "scripting/server_adapter.hpp"
#include "streaming/visibility_query.hpp"

#include <deque>
#include <limits>
#include <unordered_map>

namespace mp {

struct ServerSession::Impl {
    Impl(ServerConfig config, std::unique_ptr<ServerRules> rules, PacketRegistry packets,
         ServerCallbacks callbacks);
    ~Impl();

    bool send(ServerPlayer& player, wire::Channel channel, const PacketWriter& packet);
    template<class T> PacketWriter pack(const T& value) const { return wire::pack(value, config.trace_packets); }
    EnetTransport::Send transmit(ServerPlayer& player, wire::Channel channel, const PacketWriter& packet);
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
    EntityId create_object(WorldId world, const EntityState& state, PlayerId owner);
    bool update_object(EntityId id, const EntityState& state);
    bool destroy_object(EntityId id);
    bool relocate(PlayerId id, WorldId world, const EntityState& state, bool same_world);
    void erase_owned(PlayerId owner, EntityId keep = 0);
    bool message(PlayerId id, std::string_view text);
    void script_event(std::string_view event, EntityId id);

    bool start_resources();
    bool validate_resource_capabilities(const resource::Plan& plan);
    bool activate_resources(resource::Plan plan);
    void send_initial_worlds();
    void stop_scripts();
    void check_script_health();
    void stop_resources();
    void poll_resource_reload();
    void receive_resource(ServerPlayer& player, wire::Kind kind, PacketReader& reader,
                          ServerClock::time_point now);
    static constexpr auto server_message_sender = std::numeric_limits<PlayerId>::max();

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
    Log log;
    ServerResources resources;
    script::ServerAdapter script_adapter;
    std::unique_ptr<script::ScriptHost> scripts;
    std::filesystem::path loaded_server_adapter;
    std::string diagnostic;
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
