#include "client_session_impl.hpp"

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/rejection.hpp"
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "protocol/messages/welcome.hpp"

#include <utility>

namespace mp {

ClientSession::Impl::Impl(ClientCallbacks callbacks, PacketRegistry packets)
    : callbacks(std::move(callbacks)), packets(std::move(packets))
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
    for (const auto& player : remote) {
        if (callbacks.despawned) callbacks.despawned(player.first);
    }
    remote.clear();
    if (error) report(*error);
    phase = Phase::idle;
    if (callbacks.disconnected) callbacks.disconnected();
}

bool ClientSession::Impl::send(wire::Channel channel, const PacketWriter& packet)
{
    return transport.send(peer, channel, packet) == EnetTransport::Send::sent;
}

bool ClientSession::Impl::apply(const wire::Visibility& message)
{
    for (auto id : message.removed) {
        if (remote.erase(id) && callbacks.despawned) callbacks.despawned(id);
    }
    for (const auto& player : message.added) {
        if (player.id == local.id || remote.size() >= max_visible_players ||
            !remote.try_emplace(player.id, RemotePlayer{PlayerInterpolation(message.tick)}).second) return false;
        if (callbacks.spawned) callbacks.spawned(player);
    }
    return true;
}

bool ClientSession::Impl::receive_control(wire::Kind kind, PacketReader& reader)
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
        local.id = welcome.session.player;
        phase = Phase::active;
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
        return wire::unpack(reader, visibility) && apply(visibility);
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
    if (channel == wire::Channel::control) return receive_control(kind, reader);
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
        for (const auto& state : snapshot.players) {
            const auto player = remote.find(state.id);
            if (player != remote.end()) player->second.history.push(snapshot.tick, state.state, now);
        }
        return true;
    }
    return false;
}

}
