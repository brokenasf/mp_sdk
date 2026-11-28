#include "server_session_impl.hpp"

#include <mp/shared/types/limits.hpp>

#include "protocol/custom.hpp"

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
    if (session.running || session.ticking || !config.capacity || config.capacity > max_players ||
        !std::isfinite(config.position_limit) || config.position_limit <= 0 ||
        !session.transport.listen(config.bind, config.port, config.capacity + handshake_slots)) return false;
    session.peers.reserve(config.capacity + handshake_slots);
    session.players.reserve(config.capacity);
    session.candidates.reserve(config.capacity);
    session.nearest.reserve(max_visible_players);
    session.changes.removed.reserve(max_visible_players);
    session.changes.added.reserve(wire::spawns_per_packet);
    session.snapshot.players.reserve(wire::samples_per_packet);
    session.metrics = {};
    session.sequence = 0;
    session.next_tick = session.next_visibility = session.next_snapshot = ServerClock::now();
    session.running = true;
    return true;
}

void ServerSession::tick()
{
    auto& session = *impl_;
    if (!session.running || session.ticking) return;
    const DispatchScope dispatch(session.ticking);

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
            session.peers.try_emplace(event.peer, event.peer, now + handshake_timeout);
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
    session.peers.clear();
    session.chat_times.clear();
    session.metrics.max_peer_queue_bytes = 0;
}

bool ServerSession::send_packet(PlayerId id, std::uint16_t kind, const std::any& value)
{
    auto& session = *impl_;
    if (!session.running) return false;
    auto* player = session.find(id);
    return player && session.send(*player, wire::Channel::control,
        wire::pack_custom(session.packets, Direction::server_to_client, kind, value));
}

std::uint16_t ServerSession::port() const noexcept { return impl_->transport.port(); }
const ServerMetrics& ServerSession::metrics() const noexcept { return impl_->metrics; }

}
