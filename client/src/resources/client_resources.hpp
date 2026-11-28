#pragma once

#include <mp/client/resource_options.hpp>
#include <mp/shared/types/error.hpp>

#include "network/enet/enet_transport.hpp"
#include "protocol/packet_kind.hpp"
#include "protocol/message_codec.hpp"
#include "resources/resource_store.hpp"
#include "scripting/script_host.hpp"

#include <atomic>

namespace mp {

class Log;

class ClientResources {
public:
    using Clock = script::Clock;
    using Send = std::function<EnetTransport::Send(const PacketWriter&)>;

    ClientResources(ClientResourceOptions options, script::Services services, Log& log,
                    const bool& trace_packets, Send send);
    ~ClientResources();

    bool begin(std::string_view address, std::uint16_t port);
    void negotiated(bool supported, Clock::time_point now);
    void reset();
    bool receive(wire::Kind kind, PacketReader& reader, Clock::time_point now);
    bool receive_initial_world(PacketReader& reader, std::uint32_t world_generation);
    std::optional<Error> tick(const Entity* local, Clock::time_point now);
    void emit(std::string_view event, const Entity& entity);
    bool key(std::string_view name);
    bool death(const Entity& entity);
    bool ready() const noexcept { return ready_; }
    bool supported() const noexcept { return supported_; }
    std::uint64_t bytes_received() const noexcept { return bytes_received_; }
    std::optional<std::string_view> file(std::string_view resource, std::string_view path) const;

private:
    template<class T> PacketWriter pack(const T& value) const { return wire::pack(value, trace_packets_); }

    struct Prepared {
        resource::Catalog catalog;
        std::vector<std::optional<std::string>> bytes;
    };

    bool capability(std::string_view name) const;
    bool receive_catalog(PacketReader& reader, Clock::time_point now);
    bool receive_file(PacketReader& reader, Clock::time_point now);
    bool receive_ready(PacketReader& reader);
    bool activate();
    void diagnostic(std::string_view message) const;

    ClientResourceOptions options_;
    Log& log_;
    const bool& trace_packets_;
    script::Services services_;
    Send send_;
    std::unique_ptr<resource::Worker> worker_;
    std::optional<resource::Cache> cache_;
    std::shared_ptr<std::atomic_bool> canceled_;
    std::unique_ptr<script::ScriptHost> scripts_;
    std::future<Prepared> preparing_;
    std::future<std::string> storing_;
    std::optional<Prepared> publication_;
    std::string catalog_bytes_;
    std::string receiving_;
    std::size_t next_file_{};
    std::uint32_t generation_{};
    std::uint32_t world_publication_{};
    std::uint32_t catalog_size_{};
    std::uint64_t bytes_received_{};
    Clock::time_point deadline_{};
    bool requested_{};
    bool supported_{};
    bool activated_{};
    bool ready_submitted_{};
    std::optional<script::EventFence> initial_events_;
    bool ready_{};
};

}
