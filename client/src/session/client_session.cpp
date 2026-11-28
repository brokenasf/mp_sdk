#include "client_session_impl.hpp"

#include <mp/shared/types/limits.hpp>

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/hello.hpp"
#include "protocol/messages/movement.hpp"
#include "protocol/validation.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace mp {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto tick_period = std::chrono::milliseconds(1000 / tick_hz);
constexpr auto handshake_timeout = std::chrono::seconds(5);

}

ClientSession::ClientSession(ClientCallbacks callbacks, PacketRegistry packets)
    : ClientSession(std::move(callbacks), std::move(packets), {}) {}

ClientSession::ClientSession(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities)
    : impl_(std::make_unique<Impl>(std::move(callbacks), std::move(packets), std::move(entities))) {}

ClientSession::~ClientSession() = default;

bool ClientSession::connect(const std::string& address, std::uint16_t port, std::string nickname)
{
    auto& session = *impl_;
    if (session.phase != Impl::Phase::idle) return false;
    if (nickname.empty() || wire::pack(wire::Hello{protocol_version, nickname}).bytes().empty()) {
        session.report(Error::invalid_nickname);
        return false;
    }
    if (address.empty() || !port || !(session.peer = session.transport.connect(address, port))) {
        session.report(Error::transport);
        return false;
    }
    session.nickname = std::move(nickname);
    session.phase = Impl::Phase::connecting;
    session.deadline = Clock::now() + handshake_timeout;
    session.next_state = {};
    session.disconnect_requested = false;
    return true;
}

void ClientSession::disconnect()
{
    if (impl_->phase != Impl::Phase::idle && impl_->phase != Impl::Phase::closing) {
        impl_->disconnect_requested = true;
    }
}

void ClientSession::tick()
{
    auto& session = *impl_;
    if (session.phase == Impl::Phase::idle || session.ticking) return;
    session.ticking = true;
    struct Reset { bool& active; ~Reset() { active = false; } } reset{session.ticking};

    const auto now = Clock::now();
    if (session.disconnect_requested) {
        session.disconnect_requested = false;
        if (session.phase == Impl::Phase::connecting) {
            session.finish();
            return;
        }
        session.transport.disconnect(session.peer, 0, false);
        session.phase = Impl::Phase::closing;
        session.deadline = now + handshake_timeout;
    }

    EnetTransport::Event event;
    constexpr unsigned receive_budget = 256;
    for (unsigned count = 0; count < receive_budget; ++count) {
        const auto result = session.transport.poll(event);
        if (result < 0) {
            session.finish(Error::transport);
            return;
        }
        if (!result) break;
        switch (event.type) {
        case EnetTransport::Event::Type::connected:
            session.phase = Impl::Phase::awaiting_welcome;
            if (!session.send(wire::Channel::control, wire::pack(wire::Hello{protocol_version, session.nickname, bool(session.entities.simulate_input)}))) {
                session.finish(Error::transport);
                return;
            }
            break;
        case EnetTransport::Event::Type::received:
            if (session.phase != Impl::Phase::closing &&
                !session.receive(static_cast<wire::Channel>(event.channel), event, now)) {
                session.finish(Error::invalid_packet);
                return;
            }
            break;
        case EnetTransport::Event::Type::disconnected:
            if (event.reason == static_cast<std::uint32_t>(Error::server_shutdown) ||
                event.reason == static_cast<std::uint32_t>(Error::slow_peer)) {
                session.finish(static_cast<Error>(event.reason));
            } else {
                session.finish();
            }
            return;
        }
        if (session.disconnect_requested) break;
    }
    if (session.phase == Impl::Phase::active && !session.disconnect_requested) {
        auto& local = session.local;
        if (!session.inputs.empty() && now >= session.next_state) {
            session.next_state = now + tick_period;
            const auto count = std::min(session.inputs.size(), wire::inputs_per_packet);
            const wire::InputBatch batch{local.world_generation, session.processed_input + 1,
                                         {session.inputs.begin(), session.inputs.begin() + count}};
            if (!session.send(wire::Channel::state, wire::pack(batch))) session.report(Error::transport);
        }
        if (local.pending_state && now >= session.next_state) {
            session.next_state = now + tick_period;
            if (!session.send(wire::Channel::state,
                              wire::pack(wire::Movement{++local.sequence, local.world_generation, *local.pending_state}))) {
                session.report(Error::transport);
            }
            local.pending_state.reset();
        }
        if (session.local_dirty && session.entities.local_state) {
            session.local_dirty = false;
            const auto predicted = session.predicted;
            session.entities.local_state(predicted, session.processed_input);
        }
        if (session.entities.updated || session.callbacks.remote_state) {
            const auto target = session.snapshot_clock.render_tick(now, session.snapshots_per_second);
            for (auto& entity : session.remote) {
                const auto state = entity.second.history.sample(target);
                if (!state) continue;
                if (session.entities.updated) session.entities.updated(entity.first, *state);
                if (session.callbacks.remote_state && entity.second.player) {
                    session.callbacks.remote_state(entity.second.player, wire::to_player_state(*state));
                }
            }
        }
    } else if (session.phase != Impl::Phase::active && now >= session.deadline) {
        session.finish(session.phase == Impl::Phase::closing ? std::optional<Error>{} : Error::timeout);
        return;
    }
    session.transport.flush();
}

bool ClientSession::send_state(const PlayerState& state)
{
    return wire::valid_state(state, std::numeric_limits<float>::max()) &&
           send_local_state(wire::from_player_state(state));
}

bool ClientSession::send_local_state(const EntityState& state)
{
    if (impl_->phase != Impl::Phase::active || impl_->mode != MovementMode::state ||
        !wire::valid_state(state, std::numeric_limits<float>::max())) return false;
    impl_->local.pending_state = state;
    return true;
}

bool ClientSession::send_input(const InputCommand& command)
{
    auto& session = *impl_;
    if (session.phase != Impl::Phase::active || session.mode != MovementMode::input ||
        command.bytes.size() > max_input_bytes || session.inputs.size() == max_pending_inputs) return false;
    auto next = session.predicted;
    if (!session.entities.simulate_input(session.predicted, command, simulation_step, next) ||
        !wire::valid_state(next, std::numeric_limits<float>::max())) return false;
    session.inputs.push_back(command);
    session.predicted = next;
    session.local_dirty = true;
    return true;
}

MovementMode ClientSession::movement_mode() const noexcept { return impl_->mode; }

bool ClientSession::send_chat(std::string_view text)
{
    return submit_chat(text).has_value();
}

std::optional<std::uint32_t> ClientSession::submit_chat(std::string_view text)
{
    auto& session = *impl_;
    if (session.phase != Impl::Phase::active || text.size() > max_chat_bytes) return {};
    const auto next = session.next_chat_request + 1u;
    const auto request = next ? next : 1u;
    if (!session.send(wire::Channel::chat, wire::pack(wire::ChatRequest{request, std::string(text)}))) return {};
    session.next_chat_request = request;
    return request;
}

bool ClientSession::send_packet(std::uint16_t id, const std::any& value)
{
    return impl_->phase == Impl::Phase::active && impl_->send(wire::Channel::control,
        wire::pack_custom(impl_->packets, Direction::client_to_server, id, value));
}

PlayerId ClientSession::player() const noexcept { return impl_->local.id; }
EntityId ClientSession::local_entity() const noexcept { return impl_->local.entity; }
WorldId ClientSession::world() const noexcept { return impl_->local.world; }

}
