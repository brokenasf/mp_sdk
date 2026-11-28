#include "server_session_impl.hpp"
#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/hello.hpp"
#include "protocol/messages/rejection.hpp"
#include "protocol/messages/welcome.hpp"
#include "protocol/validation.hpp"
#include "protocol/packet_trace.hpp"

#include <algorithm>
#include <utility>

namespace mp {
namespace {

using namespace std::chrono_literals;
constexpr auto tick_period = std::chrono::milliseconds(1000 / tick_hz);
constexpr std::size_t chats_per_second = 20;

std::size_t index(wire::Channel channel) { return static_cast<std::size_t>(channel); }
std::size_t index(Error error) { return static_cast<std::size_t>(error); }

}

ServerSession::Impl::Impl(ServerConfig config, std::unique_ptr<ServerRules> rules,
                          PacketRegistry packets, ServerCallbacks callbacks)
    : config(std::move(config)), rules(rules ? std::move(rules) : std::make_unique<ServerRules>()),
      packets(std::move(packets)), callbacks(std::move(callbacks)),
      resources(this->config.resource_config, {
          [this](PlayerId id, const PacketWriter& packet) {
              if (auto* player = find(id)) {
                  switch (transmit(*player, wire::Channel::resources, packet)) {
                  case EnetTransport::Send::sent: return ServerResources::Delivery::sent;
                  case EnetTransport::Send::queue_full: return ServerResources::Delivery::backpressure;
                  case EnetTransport::Send::failed: break;
                  }
              }
              return ServerResources::Delivery::failed;
          },
          [this](PlayerId id) {
              if (const auto* player = find(id)) script_event("playerReady", player->entity);
              if (scripts) scripts->flush_events();
              check_script_health();
          },
          [this](PlayerId id) {
              if (auto* player = find(id)) close(*player, Error::transport, false);
          }
      }, this->config.trace_packets) {}

EnetTransport::Send ServerSession::Impl::transmit(ServerPlayer& player, wire::Channel channel,
                                                 const PacketWriter& packet)
{
    const auto result = transport.send(player.peer, channel, packet);
    if (result == EnetTransport::Send::sent) {
        auto& counters = metrics.channels[index(channel)];
        ++counters.sent_packets;
        counters.sent_bytes += packet.bytes().size();
    }
    return result;
}

bool ServerSession::Impl::send(ServerPlayer& player, wire::Channel channel, const PacketWriter& packet)
{
    const auto result = transmit(player, channel, packet);
    if (result == EnetTransport::Send::queue_full) close(player, Error::slow_peer, false);
    return result == EnetTransport::Send::sent;
}

void ServerSession::Impl::track_udp()
{
    const auto counters = transport.take_udp_bytes();
    metrics.udp_sent_bytes += counters.first;
    metrics.udp_received_bytes += counters.second;
}

void ServerSession::Impl::retire(const ServerPlayer& player)
{
    if (!players.count(player.info.id)) return;
    script_event("playerQuit", player.entity);
    erase_owned(player.info.id);
    resources.forget(player.info.id);
    players.erase(player.info.id);
    metrics.active_players = players.size();
    log.write("server", "Player disconnected", std::to_string(player.info.id));
    if (callbacks.disconnected) callbacks.disconnected(player.info);
}

void ServerSession::Impl::remove(PeerId peer)
{
    const auto found = peers.find(peer);
    if (found == peers.end()) return;
    retire(found->second);
    peers.erase(found);
}

void ServerSession::Impl::close(ServerPlayer& player, Error error, bool send_reason)
{
    if (player.closing) return;
    player.closing = true;
    log.write("server", "Closing peer", error_message(error));
    ++metrics.rejections[index(error)];
    if (send_reason) {
        send(player, wire::Channel::control, pack(wire::Rejection{error}));
    }
    transport.disconnect(player.peer, static_cast<std::uint32_t>(error), send_reason);
    retire(player);
}

void ServerSession::Impl::reject(ServerPlayer& player, Error error)
{
    log.write("server", "Rejected request", error_message(error));
    ++metrics.rejections[index(error)];
    send(player, wire::Channel::control, pack(wire::Rejection{error}));
}

void ServerSession::Impl::invalid(ServerPlayer& player)
{
    if (++player.invalid_packets >= 8 || !player.info.id) close(player, Error::invalid_packet, true);
    else ++metrics.rejections[index(Error::invalid_packet)];
}

void ServerSession::Impl::join(ServerPlayer& player, PacketReader& reader)
{
    wire::Hello message;
    if (!wire::unpack(reader, message) || !wire::allowed_text(message.nickname)) {
        close(player, Error::invalid_nickname, true);
        return;
    }
    if (message.version != protocol_version ||
        (config.movement_mode == MovementMode::input && !message.supports_input)) {
        close(player, Error::incompatible_protocol, true);
        return;
    }
    if (resources.configured() && (!player.resource_capable || !resources.admitting())) {
        close(player, Error::denied, true);
        return;
    }
    if (players.size() >= config.capacity) {
        close(player, Error::server_full, true);
        return;
    }
    if (!rules->allow_join(message.nickname)) {
        close(player, Error::denied, true);
        return;
    }

    while (!next_player || next_player == server_message_sender || players.count(next_player)) ++next_player;
    const auto id = next_player++;
    Entity entity{0, 0, EntityKind::player, {}, {id, std::move(message.nickname)}};
    entity.id = entities.create(entity.world, entity.kind, entity.state, id);
    if (!entity.id) {
        close(player, Error::server_full, true);
        return;
    }
    if (!send(player, wire::Channel::control, pack(wire::Welcome{{id, config.capacity}, {0, entity},
                                                           config.movement_mode, static_cast<std::uint8_t>(config.snapshots_per_second)}))) {
        entities.erase(entity.id);
        close(player, Error::transport, false);
        return;
    }

    player.info = std::move(entity.player);
    player.entity = entity.id;
    player.visible.reserve(max_visible_entities);
    players.emplace(id, player.peer);
    log.write("server", "Player admitted", std::to_string(id));
    metrics.active_players = players.size();
    script_event("entityCreated", player.entity);
    script_event("playerJoin", player.entity);
    if (resources.admitting()) player.initial_world_events = scripts ? scripts->event_fence() : 0;
    resources.join(id, ServerClock::now());
    if (callbacks.connected) callbacks.connected(player.info);
}

void ServerSession::Impl::movement(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now)
{
    wire::Movement message;
    if (!wire::unpack(reader, message) || !wire::valid_state(message.state, config.position_limit)) {
        invalid(player);
        return;
    }
    if (message.world_generation != entities.find(player.entity)->world_generation) return;
    if (player.last_sequence && !wire::newer(message.sequence, *player.last_sequence)) return;
    if (!player.movement_limit.take(now)) {
        ++metrics.rejections[index(Error::rate_limited)];
        return;
    }

    player.last_sequence = message.sequence;
    player.pending = message;
}

void ServerSession::Impl::input(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now)
{
    wire::InputBatch batch;
    if (!wire::unpack(reader, batch)) {
        invalid(player);
        return;
    }
    if (batch.generation != entities.find(player.entity)->world_generation) return;
    if (!player.movement_limit.take(now)) {
        ++metrics.rejections[index(Error::rate_limited)];
        return;
    }

    auto sequence = batch.first;
    for (auto& command : batch.commands) {
        const auto distance = sequence - player.processed_input;
        if (distance && distance <= max_pending_inputs) player.inputs.try_emplace(sequence, std::move(command));
        ++sequence;
    }
}

void ServerSession::Impl::simulate_input(ServerPlayer& player)
{
    auto command = player.inputs.extract(player.processed_input + 1);
    if (command.empty()) return;
    ++player.processed_input;
    const auto* entity = entities.find(player.entity);
    const auto generation = entity->world_generation;
    const auto previous = entity->state;
    auto proposed = previous;
    if (!config.simulate_input(previous, command.mapped(), simulation_step, proposed) ||
        !wire::valid_state(proposed, config.position_limit) ||
        !rules->allow_entity_movement(player.info, &previous, proposed, simulation_step)) {
        ++metrics.rejections[index(Error::denied)];
    } else if (auto* current = entities.find(player.entity); current && current->world_generation == generation) {
        current->state = proposed;
    }
}

void ServerSession::Impl::chat(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now)
{
    wire::ChatRequest request;
    std::optional<Error> error;
    bool command = false;
    if (!wire::unpack(reader, request)) {
        if (!request.request) {
            reject(player, Error::invalid_packet);
            return;
        }
        error = Error::invalid_packet;
    } else {
        while (!chat_times.empty() && now - chat_times.front() >= 1s) chat_times.pop_front();
        if (now < player.next_chat || chat_times.size() >= chats_per_second) error = Error::rate_limited;
        else if (!rules->allow_chat(player.info, request.text)) error = Error::denied;
        else if (resources.configured() && request.text.front() == '/') {
            command = true;
            player.next_chat = now + 1s;
            chat_times.push_back(now);
            if (!resources.ready(player.info.id) || !scripts ||
                scripts->command(std::string_view(request.text).substr(1), player.info.id) != script::CommandResult::ok)
                error = Error::denied;
        }
    }

    if (error) ++metrics.rejections[index(*error)];
    if (!send(player, wire::Channel::chat, pack(wire::ChatReply{{request.request, error}})) || error || command) return;
    player.next_chat = now + 1s;
    chat_times.push_back(now);
    const auto message = pack(wire::Chat{{player.info, std::move(request.text)}});
    for (auto& entry : peers) {
        auto& recipient = entry.second;
        if (recipient.info.id && !recipient.closing) send(recipient, wire::Channel::chat, message);
    }
}

void ServerSession::Impl::receive(ServerPlayer& player, const EnetTransport::Event& event, ServerClock::time_point now)
{
    if (player.closing || event.channel >= index(wire::Channel::count)) return;
    auto& counters = metrics.channels[event.channel];
    ++counters.received_packets;
    counters.received_bytes += event.size;

    if (!player.receive_limit.take(now)) {
        close(player, Error::rate_limited, false);
        return;
    }

    const auto channel = static_cast<wire::Channel>(event.channel);
    PacketReader reader(event.bytes.data(), event.size, config.trace_packets);
    const wire::ReceivedPacketTrace trace{config.trace_packets ? &log : nullptr, channel, event.peer,
                                          event.bytes.data(), event.size, reader};
    std::uint16_t id;
    if (!reader.u16(id, "kind")) {
        invalid(player);
        return;
    }
    const auto kind = static_cast<wire::Kind>(id);
    if (!player.info.id) {
        if (channel == wire::Channel::control && kind == wire::Kind::hello) join(player, reader);
        else invalid(player);
        check_script_health();
        return;
    }

    if (channel == wire::Channel::resources) {
        receive_resource(player, kind, reader, now);
    } else if (channel == wire::Channel::state && kind == wire::Kind::input_batch &&
        config.movement_mode == MovementMode::input) {
        if (!player.resource_capable || resources.ready(player.info.id)) input(player, reader, now);
    } else if (channel == wire::Channel::state && kind == wire::Kind::movement &&
               config.movement_mode == MovementMode::state) {
        if (!player.resource_capable || resources.ready(player.info.id)) movement(player, reader, now);
    } else if (channel == wire::Channel::control && kind == wire::Kind::baseline_control) {
        baseline_control(player, reader, now);
    } else if (channel == wire::Channel::chat && kind == wire::Kind::chat_request) {
        chat(player, reader, now);
    } else if (channel != wire::Channel::control ||
               !wire::dispatch_custom(packets, Direction::client_to_server, id, player.info.id, reader)) {
        invalid(player);
    }
    check_script_health();
}

void ServerSession::Impl::simulate(ServerClock::time_point now)
{
    const auto started = ServerClock::now();
    const auto steps = (now - next_tick) / tick_period + 1;
    next_tick += tick_period * steps;
    sequence += static_cast<std::uint32_t>(steps);
    metrics.tick_overruns += static_cast<std::uint64_t>(steps - 1);
    for (auto& entry : peers) {
        auto& player = entry.second;
        if (player.closing) continue;
        if ((!player.info.id && now >= player.deadline) || resources.expired(player.info.id, now)) {
            close(player, Error::timeout, true);
            continue;
        }
        if (!player.info.id) continue;
        if (config.movement_mode == MovementMode::input) {
            simulate_input(player);
            continue;
        }
        if (!player.pending) continue;
        const auto movement = *player.pending;
        player.pending.reset();
        const auto* entry_state = entities.find(player.entity);
        if (!entry_state) continue;
        const auto has_previous = player.state_at != ServerClock::time_point{};
        const auto elapsed = has_previous
            ? std::chrono::duration_cast<std::chrono::milliseconds>(now - player.state_at)
            : std::chrono::milliseconds{};
        const auto previous = entry_state->state;
        if (!rules->allow_entity_movement(player.info, has_previous ? &previous : nullptr,
                                          movement.state, elapsed)) {
            ++metrics.rejections[index(Error::denied)];
        } else if (auto* entity = entities.find(player.entity);
                   entity && movement.world_generation == entity->world_generation) {
            entity->state = movement.state;
            player.state_at = now;
        }
    }

    if (scripts) scripts->tick(now);
    check_script_health();
    resources.pump(now);
    check_script_health();
    constexpr auto visibility_period = std::chrono::milliseconds(1000 / visibility_hz);
    const auto snapshot_period = std::chrono::milliseconds(1000 / config.snapshots_per_second);
    if (now >= next_visibility) {
        next_visibility += visibility_period * ((now - next_visibility) / visibility_period + 1);
        update_visibility();
        send_initial_worlds();
    }
    if (now >= next_snapshot) {
        next_snapshot += snapshot_period * ((now - next_snapshot) / snapshot_period + 1);
        send_snapshots(now);
    }

    transport.flush();
    ++metrics.ticks;
    metrics.max_peer_queue_bytes = transport.max_queue_bytes();
    metrics.peak_peer_queue_bytes = std::max(metrics.max_peer_queue_bytes, metrics.peak_peer_queue_bytes);
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(ServerClock::now() - started);
    metrics.last_tick_us = static_cast<std::uint64_t>(elapsed.count());
    metrics.max_tick_us = std::max(metrics.last_tick_us, metrics.max_tick_us);
    ++metrics.tick_ms_histogram[std::min<std::uint64_t>((metrics.last_tick_us + 999) / 1000, metrics.tick_ms_histogram.size() - 1)];
}

ServerPlayer* ServerSession::Impl::find(PlayerId id)
{
    return const_cast<ServerPlayer*>(std::as_const(*this).find(id));
}

const ServerPlayer* ServerSession::Impl::find(PlayerId id) const
{
    const auto found = players.find(id);
    return found == players.end() ? nullptr : &peers.at(found->second);
}

Entity ServerSession::Impl::describe(EntityId id, const EntityRegistry::Entry& entry) const
{
    return {id, entry.world, entry.kind, entry.state,
            entry.kind == EntityKind::player ? find(entry.owner)->info : PlayerInfo{}};
}

}
