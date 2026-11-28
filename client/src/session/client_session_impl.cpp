#include "client_session_impl.hpp"
#include "protocol/packet_trace.hpp"

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/rejection.hpp"
#include "protocol/messages/movement.hpp"
#include "protocol/validation.hpp"

#include <algorithm>
#include <limits>
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "protocol/messages/welcome.hpp"

#include <unordered_set>
#include <utility>

namespace mp {

ClientSession::Impl::Impl(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities)
    : callbacks(std::move(callbacks)), entities(std::move(entities)), packets(std::move(packets))
{
}

void ClientSession::Impl::report(Error error)
{
    log.write("client", "Error", error_message(error));
    if (callbacks.error) callbacks.error(error);
}

void ClientSession::Impl::finish(std::optional<Error> error)
{
    transport.close();
    peer = 0;
    phase = Phase::closing;
    local = {};
    local_snapshot = {};
    if (resources) resources->reset();
    mode = MovementMode::state;
    inputs.clear();
    reset_baselines();
    snapshot_clock = {};
    local_dirty = false;
    early_chat.clear();
    next_chat_request = 0;
    clear_remote();
    if (error) report(*error);
    log.write("client", "Disconnected");
    phase = Phase::idle;
    if (callbacks.disconnected) callbacks.disconnected();
}

bool ClientSession::Impl::send(wire::Channel channel, const PacketWriter& packet)
{
    return transport.send(peer, channel, packet) == EnetTransport::Send::sent;
}

void ClientSession::Impl::despawn(EntityId id)
{
    const auto found = remote.find(id);
    if (found == remote.end()) return;
    auto entity = std::move(found->second.entity);
    remote.erase(found);
    if (resources) resources->emit("entityDestroyed", entity);
    if (entities.despawned) entities.despawned(id);
    if (entity.player.id && callbacks.despawned) callbacks.despawned(entity.player.id);
}

void ClientSession::Impl::clear_remote()
{
    while (!remote.empty()) despawn(remote.begin()->first);
}

void ClientSession::Impl::apply(const wire::WorldChanged& world)
{
    local = {world.local.player.id, world.local.id, world.local.world, world.generation, {}, 0};
    local_snapshot = world.local;
    inputs.clear();
    processed_input = 0;
    input_state_tick.reset();
    visibility_tick = 0;
    reset_baselines();
    snapshot_clock = {};
    predicted = world.local.state;
    local_dirty = mode == MovementMode::input;
    clear_remote();
}

std::optional<Entity> ClientSession::Impl::script_entity(EntityId entity) const
{
    if (!entity) return {};
    if (entity == local.entity) {
        auto value = local_snapshot;
        if (mode == MovementMode::input) value.state = predicted;
        return value;
    }
    const auto found = remote.find(entity);
    return found != remote.end() ? std::optional<Entity>(found->second.entity) : std::nullopt;
}

script::Services ClientSession::Impl::script_services()
{
    script::Services services;
    services.entity = [this](EntityId entity) { return script_entity(entity); };
    services.player_entity = [this](PlayerId player) -> EntityId {
        if (!player) return {};
        if (local.id == player) return local.entity;
        for (const auto& entry : remote) {
            if (entry.second.entity.player.id == player) return entry.first;
        }
        return {};
    };
    services.list_entities = [this](std::optional<WorldId> world) {
        std::vector<Entity> found;
        if (!local.entity || (world && *world != local.world)) return found;
        found.reserve(remote.size() + 1);
        found.push_back(*script_entity(local.entity));
        for (const auto& entry : remote) found.push_back(entry.second.entity);
        return found;
    };
    services.local_player = [this] { return local.id; };
    return services;
}

void ClientSession::Impl::reconcile(const wire::InputState& state)
{
    if (state.generation != local.world_generation ||
        (input_state_tick && !wire::newer(state.tick, *input_state_tick))) return;
    const auto acknowledged = state.processed - processed_input;
    if (acknowledged > inputs.size()) return;
    input_state_tick = state.tick;
    processed_input = state.processed;
    inputs.erase(inputs.begin(), inputs.begin() + acknowledged);
    predicted = state.state;
    for (const auto& command : inputs) {
        auto next = predicted;
        if (entities.simulate_input(predicted, command, simulation_step, next) &&
            wire::valid_state(next, std::numeric_limits<float>::max())) predicted = next;
    }
    local_dirty = true;
}

bool ClientSession::Impl::apply(const wire::Visibility& message, Clock::time_point now)
{
    std::unordered_set<EntityId> changed;
    for (const auto id : message.removed) {
        if (!remote.count(id) || !changed.insert(id).second) return false;
    }
    std::unordered_set<PlayerId> players;
    std::size_t objects = 0;
    for (const auto& [id, entity] : remote) {
        if (changed.count(id)) continue;
        if (entity.entity.player.id) players.insert(entity.entity.player.id);
        else ++objects;
    }
    for (const auto& entity : message.added) {
        if (entity.world != local.world || entity.id == local.entity ||
            remote.count(entity.id) || !changed.insert(entity.id).second) return false;
        if (entity.kind == EntityKind::player) {
            if (entity.player.id == local.id || !players.insert(entity.player.id).second) return false;
        } else {
            ++objects;
        }
    }
    if (players.size() > max_visible_players || objects > max_visible_objects) return false;

    if (message.tick != visibility_tick) {
        visibility_tick = message.tick;
        reset_baselines();
    }
    const auto tick = snapshot_clock.observe(message.tick, now);
    for (const auto id : message.removed) despawn(id);
    for (const auto& entity : message.added) {
        auto& added = remote.emplace(entity.id, RemoteEntity{entity, {}})
                          .first->second;
        added.history.push(tick, entity.state);
        if (resources) resources->emit("entityCreated", entity);
        if (entities.spawned) entities.spawned(entity);
        if (entity.player.id && callbacks.spawned) callbacks.spawned(entity.player);
    }
    return true;
}

void ClientSession::Impl::reset_baselines()
{
    baseline = {};
    assembly = {};
    baseline_requested = false;
}

bool ClientSession::Impl::cache_baseline(wire::Snapshot& snapshot)
{
    if (baseline.id && !wire::newer(snapshot.baseline, baseline.id)) return true;
    if (snapshot.baseline != assembly.id) {
        if (assembly.id && !wire::newer(snapshot.baseline, assembly.id)) return true;
        assembly = {snapshot.baseline, snapshot.tick, snapshot.parts, {}};
    }
    if (assembly.count != snapshot.parts || assembly.tick != snapshot.tick) return false;
    if (!assembly.parts[snapshot.part].empty()) return true;

    // State and control travel on independent channels. A later spawn fragment
    // can still be in flight. The server will retry the full baseline.
    for (const auto& sample : snapshot.entities) if (!remote.count(sample.id)) return true;
    auto total = snapshot.entities.size();
    for (const auto& part : assembly.parts) total += part.size();
    if (total > max_visible_entities) return false;
    assembly.parts[snapshot.part] = std::move(snapshot.entities);
    const auto end = assembly.parts.begin() + assembly.count;
    if (std::any_of(assembly.parts.begin(), end, [](const auto& part) { return part.empty(); })) return true;

    Baseline completed;
    completed.id = assembly.id;
    for (auto part = assembly.parts.begin(); part != end; ++part) {
        for (const auto& sample : *part) {
            if (!remote.count(sample.id) || !completed.samples.emplace(sample.id, sample.state).second) return false;
        }
    }
    baseline = std::move(completed);
    assembly = {};
    baseline_requested = false;
    return send(wire::Channel::control,
                pack(wire::BaselineControl{local.world_generation, visibility_tick, baseline.id}));
}

bool ClientSession::Impl::apply(wire::Snapshot& snapshot, Clock::time_point now)
{
    if (snapshot.world_generation != local.world_generation || snapshot.visibility_tick != visibility_tick ||
        (snapshot.tick != visibility_tick && !wire::newer(snapshot.tick, visibility_tick))) return true;
    if (snapshot.parts) return cache_baseline(snapshot);
    if (snapshot.delta() && snapshot.baseline != baseline.id) {
        if (baseline.id && !wire::newer(snapshot.baseline, baseline.id)) return true;
        if (baseline_requested) return true;
        baseline_requested = send(wire::Channel::control,
                                   pack(wire::BaselineControl{local.world_generation, visibility_tick, 0}));
        return baseline_requested;
    }
    for (auto& sample : snapshot.entities) {
        if (!snapshot.delta()) continue;
        const auto base = baseline.samples.find(sample.id);
        if (base == baseline.samples.end()) return false;
        auto state = base->second;
        wire::apply_state_fields(state, sample.state, sample.mask);
        sample.state = state;
    }
    const auto tick = snapshot_clock.observe(snapshot.tick, now);
    for (const auto& state : snapshot.entities) {
        const auto entity = remote.find(state.id);
        if (entity != remote.end()) entity->second.history.push(tick, state.state);
    }
    return true;
}

bool ClientSession::Impl::receive_control(wire::Kind kind, PacketReader& reader, Clock::time_point now)
{
    if (kind == wire::Kind::rejection) {
        wire::Rejection rejection;
        if (!wire::unpack(reader, rejection)) return false;
        report(rejection.error);
        return true;
    }
    if (phase == Phase::awaiting_welcome && kind == wire::Kind::welcome) {
        wire::Welcome welcome;
        if (!wire::unpack(reader, welcome)) return false;
        if (welcome.world.generation != 0 || welcome.world.local.world != 0) return false;
        if (welcome.mode == MovementMode::input && !entities.simulate_input) return false;
        mode = welcome.mode;
        snapshots_per_second = welcome.snapshots_per_second;
        apply(welcome.world);
        phase = Phase::active;
        log.write("client", "Session accepted");
        if (entities.world_changed) entities.world_changed(welcome.world.local);
        if (callbacks.connected) callbacks.connected(welcome.session);
        if (callbacks.chat) {
            for (const auto& message : early_chat) callbacks.chat(message);
        }
        early_chat.clear();
        return true;
    }
    if (phase != Phase::active) return false;
    if (kind == wire::Kind::resource_initial_world)
        return resources && resources->receive_initial_world(reader, local.world_generation);
    if (kind == wire::Kind::visibility) {
        wire::Visibility visibility;
        return wire::unpack(reader, visibility) && apply(visibility, now);
    }
    if (kind == wire::Kind::world_changed) {
        wire::WorldChanged world;
        if (!wire::unpack(reader, world) || world.generation != local.world_generation + 1 ||
            world.local.id != local.entity || world.local.player.id != local.id ||
            (world.local.world == local.world && (!resources || !resources->supported()))) return false;
        apply(world);
        if (entities.world_changed) entities.world_changed(world.local);
        if (resources) resources->emit("worldChanged", world.local);
        return true;
    }
    return wire::dispatch_custom(packets, Direction::server_to_client,
                                 static_cast<std::uint16_t>(kind), local.id, reader);
}

bool ClientSession::Impl::receive(wire::Channel channel, const EnetTransport::Event& packet, Clock::time_point now)
{
    if (packet.size > max_packet_bytes) return false;
    PacketReader reader(packet.bytes.data(), packet.size, trace_packets);
    const wire::ReceivedPacketTrace trace{trace_packets ? &log : nullptr, channel, packet.peer,
                                          packet.bytes.data(), packet.size, reader};
    std::uint16_t id;
    if (!reader.u16(id, "kind")) return false;
    const auto kind = static_cast<wire::Kind>(id);
    if (channel == wire::Channel::control) return receive_control(kind, reader, now);
    if (channel == wire::Channel::resources)
        return resources && resources->receive(kind, reader, now);
    if (channel == wire::Channel::chat && kind == wire::Kind::chat_result) {
        wire::ChatReply reply;
        if (phase != Phase::active || !wire::unpack(reader, reply)) return false;
        if (callbacks.chat_result) callbacks.chat_result(reply.result);
        if (reply.result.error) report(*reply.result.error);
        return true;
    }
    if (channel == wire::Channel::chat && kind == wire::Kind::chat_message) {
        wire::Chat chat;
        if (!wire::unpack(reader, chat)) return false;
        if (phase == Phase::awaiting_welcome && early_chat.size() < 32) {
            early_chat.push_back(std::move(chat.message));
            return true;
        }
        if (phase != Phase::active) return false;
        if (callbacks.chat) callbacks.chat(chat.message);
        return true;
    }
    if (channel == wire::Channel::state && kind == wire::Kind::input_state) {
        if (phase == Phase::awaiting_welcome) return true;
        wire::InputState state;
        if (phase != Phase::active || mode != MovementMode::input || !wire::unpack(reader, state)) return false;
        reconcile(state);
        return true;
    }
    if (channel == wire::Channel::state && kind == wire::Kind::snapshot) {
        // Unreliable packets may cross the control channel's Welcome and spawn packets.
        if (phase == Phase::awaiting_welcome) return true;
        if (phase != Phase::active) return false;
        wire::Snapshot snapshot;
        if (!wire::unpack(reader, snapshot)) return false;
        return apply(snapshot, now);
    }
    return false;
}

}
