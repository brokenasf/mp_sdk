#include <mp/client/client_session.hpp>
#include <mp_game.h>

#include <cstring>

// The adapter owns both sessions on the game thread. The legacy queue carries
// copies of SDK events to an existing adapter callback, not network packets.
namespace example {

class RuntimeBridge {
public:
    RuntimeBridge() : client_(callbacks())
    {
        const mp_hooks hooks{sizeof(mp_hooks), this, on_event, nullptr, unused_send};
        status_ = mp_create(MP_ABI_VERSION, &hooks, &legacy_);
    }

    ~RuntimeBridge() { if (legacy_) mp_destroy(legacy_); }

    bool connect(const std::string& address, std::uint16_t port, const std::string& nickname)
    {
        return status_ == MP_OK && client_.connect(address, port, nickname);
    }

    bool tick(std::uint32_t elapsed_ms, const mp::PlayerState& state)
    {
        if (!legacy_) return false;
        client_.send_state(state);
        client_.tick();
        const auto result = mp_tick(legacy_, elapsed_ms);
        if (status_ == MP_OK) status_ = result;
        return status_ == MP_OK;
    }

    void disconnect() { client_.disconnect(); }

private:
    mp::ClientCallbacks callbacks()
    {
        mp::ClientCallbacks callbacks;
        callbacks.spawned = [this](const mp::PlayerInfo& player) { post(MP_CONNECTED, player.id); };
        callbacks.despawned = [this](mp::PlayerId id) { post(MP_DISCONNECTED, id); };
        callbacks.remote_state = [this](mp::PlayerId id, const mp::PlayerState& state) {
            post(MP_MESSAGE, id, &state, sizeof(state));
        };
        return callbacks;
    }

    void post(mp_event event, mp::PlayerId player, const void* data = nullptr, std::uint32_t size = 0)
    {
        if (status_ != MP_OK) return;
        status_ = mp_post(legacy_, event, player, data, size);
        if (status_ != MP_OK) client_.disconnect();
    }

    static void MP_CALL on_event(void* user, mp_event event, mp_peer, const void* data, std::uint32_t size)
    {
        auto& bridge = *static_cast<RuntimeBridge*>(user);
        if (event == MP_MESSAGE && size == sizeof(bridge.last_state_)) {
            std::memcpy(&bridge.last_state_, data, size);
        }
    }

    static std::int32_t MP_CALL unused_send(void*, mp_peer, const void*, std::uint32_t)
    {
        return MP_TRANSPORT_ERROR;
    }

    mp_session* legacy_{};
    mp_result status_ = MP_OK;
    mp::PlayerState last_state_{};
    mp::ClientSession client_;
};

}
