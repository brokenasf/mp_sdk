#pragma once

#include <mp/client/client_callbacks.hpp>
#include <mp/client/entity_callbacks.hpp>
#include <mp/shared/protocol/packet_registry.hpp>

#include <memory>

namespace mp {

class ClientSession {
public:
    explicit ClientSession(ClientCallbacks callbacks = {}, PacketRegistry packets = {});
    ClientSession(ClientCallbacks callbacks, PacketRegistry packets, EntityCallbacks entities);
    ~ClientSession();

    // Use one owner thread. All callbacks are synchronous on that thread.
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
