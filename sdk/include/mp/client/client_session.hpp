#pragma once

#include <mp/client/client_export.hpp>
#include <mp/client/client_callbacks.hpp>
#include <mp/client/entity_callbacks.hpp>
#include <mp/client/resource_options.hpp>
#include <mp/shared/protocol/packet_registry.hpp>

#include <memory>
#include <optional>
#include <filesystem>

namespace mp {

class MP_CLIENT_API ClientSession {
public:
    explicit ClientSession(ClientCallbacks callbacks = {}, PacketRegistry packets = {});
    ClientSession(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities);
    ~ClientSession();

    // Use one owner thread. All callbacks are synchronous on that thread.
    // Select the log while disconnected. connect() truncates it. Default: mp_client.log.
    bool configure_log(const std::filesystem::path& path, bool trace_packets = false);
    // Configure while disconnected. An empty cache root disables remote Lua.
    bool configure_resources(ClientResourceOptions options);
    bool resources_ready() const noexcept;
    std::uint64_t resource_bytes_received() const noexcept;
    // Views remain valid until disconnect, reconfiguration or destruction.
    std::optional<std::string_view> resource_file(std::string_view resource, std::string_view path) const;
    bool dispatch_key(std::string_view key);
    // Requires the host capability "death" and a currently visible player entity.
    bool notify_death(EntityId entity);
    bool connect(const std::string& address, std::uint16_t port, std::string nickname);
    void disconnect();
    void tick();
    bool send_state(const PlayerState& state);
    bool send_local_state(const EntityState& state);
    bool send_input(const InputCommand& command);
    MovementMode movement_mode() const noexcept;
    bool send_chat(std::string_view text);
    // Local queue success returns an ID. The server replies through chat_result.
    std::optional<std::uint32_t> submit_chat(std::string_view text);
    bool send_packet(std::uint16_t id, const std::any& value);
    PlayerId player() const noexcept;
    EntityId local_entity() const noexcept;
    WorldId world() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
