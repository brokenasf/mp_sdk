#include "server_session_impl.hpp"

#include <mp/shared/types/limits.hpp>

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/utf8.hpp"
#include "protocol/validation.hpp"

#include <cmath>
#include <utility>

namespace mp {
namespace {

using namespace std::chrono_literals;
constexpr auto handshake_timeout = 5s;
constexpr std::size_t handshake_slots = 32;
constexpr std::size_t receive_budget = 4096;
constexpr auto receive_time_budget = 4ms;

struct DispatchScope {
    explicit DispatchScope(bool& active) : active(active) { active = true; }
    ~DispatchScope() { active = false; }
    bool& active;
};

}

ServerSession::ServerSession(ServerConfig config, std::unique_ptr<ServerRules> rules, PacketRegistry packets)
    : ServerSession(std::move(config), std::move(rules), std::move(packets), {}) {}

ServerSession::ServerSession(ServerConfig config, std::unique_ptr<ServerRules> rules,
                             PacketRegistry packets, ServerCallbacks callbacks)
    : impl_(std::make_unique<Impl>(std::move(config), std::move(rules), std::move(packets),
                                   std::move(callbacks))) {}

ServerSession::~ServerSession() = default;

bool ServerSession::start()
{
    auto& session = *impl_;
    const auto& config = session.config;
    if (session.running || session.ticking) return false;
    session.diagnostic.clear();
    session.log.open(config.log_file);
    const auto fail = [&session](std::string_view reason) {
        session.diagnostic = reason;
        session.log.write("server", reason);
        session.log.close();
        return false;
    };
    session.log.write("server", "Starting");
    session.transport.set_packet_log(config.trace_packets ? &session.log : nullptr);
    if (!config.capacity || config.capacity > max_players ||
        !valid_snapshot_rate(config.snapshots_per_second) ||
        (config.movement_mode != MovementMode::state &&
         (config.movement_mode != MovementMode::input || !config.simulate_input)) ||
        (config.streaming_radius && (!std::isfinite(*config.streaming_radius) || *config.streaming_radius <= 0)) ||
        !std::isfinite(config.position_limit) || config.position_limit <= 0) return fail("Invalid server configuration");
    if (!session.transport.listen(config.bind, config.port, config.capacity + handshake_slots,
                                  session.resources.configured())) return fail("Unable to listen");
    session.peers.reserve(config.capacity + handshake_slots);
    session.players.reserve(config.capacity);
    session.player_candidates.reserve(config.capacity);
    session.object_candidates.reserve(max_objects);
    session.nearest_ids.reserve(max_visible_entities);
    session.nearest.reserve(max_visible_entities);
    session.changes.removed.reserve(max_visible_entities);
    session.changes.added.reserve(wire::spawns_per_packet);
    session.snapshot.entities.reserve(wire::samples_per_packet);
    session.metrics = {};
    session.sequence = 0;
    session.next_tick = session.next_visibility = session.next_snapshot = ServerClock::now();
    session.running = true;
    if (session.resources.configured() && !session.start_resources()) {
        session.log.write("server", session.diagnostic);
        stop();
        return false;
    }
    session.log.write("server", "Listening on port", std::to_string(session.transport.port()));
    return true;
}

void ServerSession::tick()
{
    auto& session = *impl_;
    if (!session.running || session.ticking) return;
    const DispatchScope dispatch(session.ticking);
    session.poll_resource_reload();

    const auto started = ServerClock::now();
    EnetTransport::Event event;
    std::size_t count = 0;
    for (; count < receive_budget; ++count) {
        const auto now = ServerClock::now();
        if (now - started >= receive_time_budget) break;
        const auto result = session.transport.poll(event);
        if (result < 0) {
            ++session.metrics.rejections[static_cast<std::size_t>(Error::transport)];
            session.ticking = false;
            stop();
            return;
        }
        if (!result) break;
        switch (event.type) {
        case EnetTransport::Event::Type::connected:
            session.peers.try_emplace(event.peer, event.peer, now + handshake_timeout)
                .first->second.resource_capable = event.resources;
            break;
        case EnetTransport::Event::Type::disconnected:
            session.remove(event.peer);
            break;
        case EnetTransport::Event::Type::received: {
            const auto peer = session.peers.find(event.peer);
            if (peer != session.peers.end()) session.receive(peer->second, event, now);
            break;
        }
        }
    }
    session.metrics.max_receive_events = std::max(session.metrics.max_receive_events, count);
    const auto now = ServerClock::now();
    if (now >= session.next_tick) session.simulate(now);
    session.track_udp();
}

void ServerSession::stop()
{
    auto& session = *impl_;
    if (!session.running || session.ticking) return;
    const DispatchScope dispatch(session.ticking);
    session.running = false;
    for (auto& entry : session.peers) {
        if (!entry.second.closing) {
            session.transport.disconnect(entry.first, static_cast<std::uint32_t>(Error::server_shutdown), false);
        }
    }
    session.transport.flush();
    session.track_udp();
    session.transport.close();
    for (const auto& entry : session.peers) session.retire(entry.second);
    if (session.scripts) session.scripts->flush_events();
    session.stop_resources();
    session.peers.clear();
    session.entities.clear();
    session.chat_times.clear();
    session.metrics.max_peer_queue_bytes = 0;
    session.log.write("server", "Stopped");
    session.log.close();
}

bool ServerSession::send_packet(PlayerId id, std::uint16_t kind, const std::any& value)
{
    auto& session = *impl_;
    if (!session.running) return false;
    auto* player = session.find(id);
    return player && session.send(*player, wire::Channel::control,
        wire::pack_custom(session.packets, Direction::server_to_client, kind, value, session.config.trace_packets));
}

EntityId ServerSession::create_object(WorldId world, const EntityState& state, PlayerId owner)
{
    return impl_->create_object(world, state, owner);
}

std::optional<Entity> ServerSession::entity(EntityId id) const
{
    const auto* entry = std::as_const(*impl_).entities.find(id);
    if (!entry) return std::nullopt;
    return impl_->describe(id, *entry);
}

EntityId ServerSession::player_entity(PlayerId id) const
{
    const auto* player = std::as_const(*impl_).find(id);
    return player ? player->entity : 0;
}

bool ServerSession::update_object(EntityId id, const EntityState& state)
{
    return impl_->update_object(id, state);
}

bool ServerSession::destroy_object(EntityId id)
{
    return impl_->running && impl_->destroy_object(id);
}

bool ServerSession::set_player_world(PlayerId id, WorldId world, const EntityState& spawn)
{
    return impl_->relocate(id, world, spawn, false);
}

bool ServerSession::teleport_player(PlayerId id, WorldId world, const EntityState& state)
{
    return impl_->relocate(id, world, state, true);
}

bool ServerSession::send_message(PlayerId id, std::string_view message)
{
    return impl_->message(id, message);
}

bool ServerSession::notify_player_death(PlayerId id)
{
    auto& session = *impl_;
    const auto* player = session.find(id);
    if (!session.running || !session.scripts || !player || !session.script_adapter.supports("death")) return false;
    session.script_event("death", player->entity);
    return true;
}

bool ServerSession::command(std::string_view line)
{
    auto& session = *impl_;
    if (!session.running || session.ticking || line.size() > max_chat_bytes ||
        !wire::allowed_text(line) || !valid_utf8(line)) return false;
    if (line == "resources restart") return restart_resources();
    if (!session.scripts) return false;
    const DispatchScope dispatch(session.ticking);
    const auto result = session.scripts->command(line);
    session.check_script_health();
    return result == script::CommandResult::ok;
}

bool ServerSession::restart_resources()
{
    auto& session = *impl_;
    return session.running && !session.ticking && session.resources.request_reload();
}

const std::string& ServerSession::diagnostic() const noexcept { return impl_->diagnostic; }
std::uint16_t ServerSession::port() const noexcept { return impl_->transport.port(); }
const ServerMetrics& ServerSession::metrics() const noexcept { return impl_->metrics; }

}
