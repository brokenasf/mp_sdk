#include "mp_game.h"

#include <cstddef>
#include <deque>
#include <mutex>
#include <new>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

struct queued_event {
    mp_event type;
    mp_peer peer;
    std::vector<unsigned char> payload;
};

struct mp_session {
    explicit mp_session(const mp_hooks& callbacks) : hooks(callbacks) {}

    mp_hooks hooks;
    std::mutex inbox_mutex;
    std::thread::id game_thread;
    std::deque<queued_event> inbox;
    std::deque<queued_event> dispatch;
    std::unordered_set<mp_peer> peers;
    bool ticking = false;
};

uint32_t MP_CALL mp_abi_version()
{
    return MP_ABI_VERSION;
}

mp_result MP_CALL mp_create(uint32_t version, const mp_hooks* hooks, mp_session** session)
{
    if (!session) return MP_INVALID_ARGUMENT;
    *session = nullptr;
    if (version != MP_ABI_VERSION || !hooks || hooks->size != sizeof(mp_hooks) ||
        !hooks->on_event || !hooks->send) {
        return MP_INVALID_ARGUMENT;
    }

    try {
        *session = new mp_session(*hooks);
        return MP_OK;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

void MP_CALL mp_destroy(mp_session* session)
{
    delete session;
}

mp_result MP_CALL mp_post(mp_session* session, mp_event event, mp_peer peer,
                          const void* data, uint32_t size)
{
    if (!session || !peer || size > MP_MAX_MESSAGE_BYTES || (size && !data)) {
        return MP_INVALID_ARGUMENT;
    }
    switch (event) {
    case MP_MESSAGE:
        break;
    case MP_CONNECTED:
    case MP_DISCONNECTED:
        if (size) return MP_INVALID_ARGUMENT;
        break;
    default:
        return MP_INVALID_ARGUMENT;
    }

    try {
        std::lock_guard<std::mutex> lock(session->inbox_mutex);
        if (session->inbox.size() >= MP_MAX_PENDING_EVENTS) return MP_QUEUE_FULL;

        queued_event item{event, peer, {}};
        if (size) {
            const auto* bytes = static_cast<const unsigned char*>(data);
            item.payload.assign(bytes, bytes + size);
        }
        session->inbox.push_back(std::move(item));
        return MP_OK;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

mp_result MP_CALL mp_tick(mp_session* session, uint32_t elapsed_ms)
{
    if (!session) return MP_INVALID_ARGUMENT;
    {
        std::lock_guard<std::mutex> lock(session->inbox_mutex);
        const auto current = std::this_thread::get_id();
        if (session->game_thread == std::thread::id{}) session->game_thread = current;
        if (session->game_thread != current) return MP_WRONG_THREAD;
    }
    if (session->ticking) return MP_BUSY;

    session->ticking = true;
    struct reset_flag {
        bool& flag;
        ~reset_flag() { flag = false; }
    } reset{session->ticking};

    if (session->dispatch.empty()) {
        std::lock_guard<std::mutex> lock(session->inbox_mutex);
        session->dispatch.swap(session->inbox);
    }

    const auto& hooks = session->hooks;
    while (!session->dispatch.empty()) {
        const auto& event = session->dispatch.front();
        bool notify;
        switch (event.type) {
        case MP_CONNECTED:
            try {
                notify = session->peers.insert(event.peer).second;
            } catch (const std::bad_alloc&) {
                return MP_OUT_OF_MEMORY;
            }
            break;
        case MP_DISCONNECTED:
            notify = session->peers.erase(event.peer) != 0;
            break;
        default:
            notify = session->peers.count(event.peer) != 0;
            break;
        }
        if (notify) {
            hooks.on_event(hooks.user, event.type, event.peer,
                           event.payload.empty() ? nullptr : event.payload.data(),
                           static_cast<uint32_t>(event.payload.size()));
        }
        session->dispatch.pop_front();
    }

    if (hooks.on_tick) hooks.on_tick(hooks.user, elapsed_ms);
    return MP_OK;
}

mp_result MP_CALL mp_send(mp_session* session, mp_peer peer, const void* data, uint32_t size)
{
    if (!session || !peer || size > MP_MAX_MESSAGE_BYTES || (size && !data)) {
        return MP_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(session->inbox_mutex);
        if (session->game_thread == std::thread::id{}) return MP_PEER_UNKNOWN;
        if (session->game_thread != std::this_thread::get_id()) return MP_WRONG_THREAD;
    }
    if (!session->peers.count(peer)) return MP_PEER_UNKNOWN;

    const auto& hooks = session->hooks;
    return hooks.send(hooks.user, peer, data, size) == 0 ? MP_OK : MP_TRANSPORT_ERROR;
}