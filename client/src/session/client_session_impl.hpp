#pragma once

#include <mp/client/client_session.hpp>

#include "network/enet/enet_transport.hpp"
#include "players/local_player.hpp"
#include "players/remote_entity.hpp"
#include "protocol/packet_kind.hpp"

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mp::wire {
struct Visibility;
struct WorldChanged;
}

namespace mp {

struct ClientSession::Impl {
    using Clock = std::chrono::steady_clock;
    enum class Phase { idle, connecting, awaiting_welcome, active, closing };

    Impl(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities);

    void report(Error error);
    void finish(std::optional<Error> error = {});
    bool send(wire::Channel channel, const PacketWriter& packet);
    bool receive(wire::Channel channel, const EnetTransport::Event& packet, Clock::time_point now);
    bool receive_control(wire::Kind kind, PacketReader& reader, Clock::time_point now);
    bool apply(const wire::Visibility& message, Clock::time_point now);
    void apply(const wire::WorldChanged& world);
    void despawn(EntityId id);
    void clear_remote();

    ClientCallbacks callbacks;
    EntityCallbacks entities;
    PacketRegistry packets;
    EnetTransport transport;
    PeerId peer{};
    Phase phase = Phase::idle;
    std::string nickname;
    LocalPlayer local;
    std::map<EntityId, RemoteEntity> remote;
    std::vector<ChatMessage> early_chat;
    Clock::time_point deadline{};
    Clock::time_point next_state{};
    bool ticking = false;
    bool disconnect_requested = false;
};

}
