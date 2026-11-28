#pragma once

#include <mp/client/client_session.hpp>

#include "network/enet/enet_transport.hpp"
#include "platform/windows/diagnostics/log.hpp"
#include "protocol/message_codec.hpp"
#include "players/local_player.hpp"
#include "players/remote_entity.hpp"
#include "protocol/messages/snapshot.hpp"
#include "resources/client_resources.hpp"

#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mp::wire {
struct InputState;
struct Visibility;
struct WorldChanged;
}

namespace mp {

struct ClientSession::Impl {
    using Clock = std::chrono::steady_clock;
    enum class Phase { idle, connecting, awaiting_welcome, active, closing };

    Impl(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities);

    void report(Error error);
    template<class T> PacketWriter pack(const T& value) const { return wire::pack(value, trace_packets); }
    void finish(std::optional<Error> error = {});
    bool send(wire::Channel channel, const PacketWriter& packet);
    bool receive(wire::Channel channel, const EnetTransport::Event& packet, Clock::time_point now);
    bool receive_control(wire::Kind kind, PacketReader& reader, Clock::time_point now);
    bool apply(const wire::Visibility& message, Clock::time_point now);
    void apply(const wire::WorldChanged& world);
    void despawn(EntityId id);
    void clear_remote();
    std::optional<Entity> script_entity(EntityId entity) const;
    script::Services script_services();
    void reconcile(const wire::InputState& state);
    bool apply(wire::Snapshot& snapshot, Clock::time_point now);
    bool cache_baseline(wire::Snapshot& snapshot);
    void reset_baselines();

    struct Baseline {
        std::uint32_t id{};
        std::map<EntityId, EntityState> samples;
    };
    struct Assembly {
        std::uint32_t id{};
        std::uint32_t tick{};
        std::uint8_t count{};
        std::array<std::vector<wire::Sample>, wire::max_snapshot_parts> parts;
    };
    SnapshotClock snapshot_clock;
    std::uint32_t visibility_tick{};
    Baseline baseline;
    Assembly assembly;
    bool baseline_requested{};

    MovementMode mode = MovementMode::state;
    unsigned snapshots_per_second = snapshot_hz;
    EntityState predicted;
    std::deque<InputCommand> inputs;
    std::uint32_t processed_input{};
    std::optional<std::uint32_t> input_state_tick;
    bool local_dirty{};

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
    std::uint32_t next_chat_request{};
    Clock::time_point deadline{};
    Clock::time_point next_state{};
    bool ticking = false;
    bool disconnect_requested = false;
    Entity local_snapshot;
    std::filesystem::path log_path = "mp_client.log";
    bool trace_packets{};
    Log log;
    std::unique_ptr<ClientResources> resources;
};

}
