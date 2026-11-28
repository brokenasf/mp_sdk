#include "client_session_impl.hpp"

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/rejection.hpp"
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
    if (callbacks.error) callbacks.error(error);
}

void ClientSession::Impl::finish(std::optional<Error> error)
{
    transport.close();
    peer = 0;
    phase = Phase::closing;
    local = {};
    early_chat.clear();
    clear_remote();
    if (error) report(*error);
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
    const auto player = found->second.player;
    remote.erase(found);
    if (entities.despawned) entities.despawned(id);
    if (player && callbacks.despawned) callbacks.despawned(player);
}

void ClientSession::Impl::clear_remote()
{
    while (!remote.empty()) despawn(remote.begin()->first);
}

void ClientSession::Impl::apply(const wire::WorldChanged& world)
{
    local = {world.local.player.id, world.local.id, world.local.world, world.generation, {}, 0};
    clear_remote();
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
        if (entity.player) players.insert(entity.player);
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

    for (const auto id : message.removed) despawn(id);
    for (const auto& entity : message.added) {
        auto& added = remote.emplace(entity.id, RemoteEntity{entity.player.id, EntityInterpolation(message.tick)})
                          .first->second;
        added.history.push(message.tick, entity.state, now);
        if (entities.spawned) entities.spawned(entity);
        if (entity.player.id && callbacks.spawned) callbacks.spawned(entity.player);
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
        apply(welcome.world);
        phase = Phase::active;
        if (entities.world_changed) entities.world_changed(welcome.world.local);
        if (callbacks.connected) callbacks.connected(welcome.session);
        if (callbacks.chat) {
            for (const auto& message : early_chat) callbacks.chat(message);
        }
        early_chat.clear();
        return true;
    }
    if (phase != Phase::active) return false;
    if (kind == wire::Kind::visibility) {
        wire::Visibility visibility;
        return wire::unpack(reader, visibility) && apply(visibility, now);
    }
    if (kind == wire::Kind::world_changed) {
        wire::WorldChanged world;
        if (!wire::unpack(reader, world) || world.generation != local.world_generation + 1 ||
            world.local.id != local.entity || world.local.player.id != local.id ||
            world.local.world == local.world) return false;
        apply(world);
        if (entities.world_changed) entities.world_changed(world.local);
        return true;
    }
    return wire::dispatch_custom(packets, Direction::server_to_client,
                                 static_cast<std::uint16_t>(kind), local.id, reader);
}

bool ClientSession::Impl::receive(wire::Channel channel, const EnetTransport::Event& packet, Clock::time_point now)
{
    if (packet.size > max_packet_bytes) return false;
    PacketReader reader(packet.bytes.data(), packet.size);
    std::uint16_t id;
    if (!reader.u16(id)) return false;
    const auto kind = static_cast<wire::Kind>(id);
    if (channel == wire::Channel::control) return receive_control(kind, reader, now);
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
    if (channel == wire::Channel::state && kind == wire::Kind::snapshot) {
        // Unreliable packets may cross the control channel's Welcome and spawn packets.
        if (phase == Phase::awaiting_welcome) return true;
        if (phase != Phase::active) return false;
        wire::Snapshot snapshot;
        if (!wire::unpack(reader, snapshot)) return false;
        if (snapshot.world_generation != local.world_generation) return true;
        for (const auto& state : snapshot.entities) {
            const auto player = remote.find(state.id);
            if (player != remote.end()) player->second.history.push(snapshot.tick, state.state, now);
        }
        return true;
    }
    return false;
}

}
