#include "mp_session.hpp"

#include <new>
#include <utility>

bool mp_session::valid_message(mp_peer peer, const void* data, uint32_t size) noexcept
{
    return peer && size <= MP_MAX_MESSAGE_BYTES && (!size || data);
}

mp_result mp_session::post(mp_event event, mp_peer peer, const void* data, uint32_t size)
{
    if (!valid_message(peer, data, size)) return MP_INVALID_ARGUMENT;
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
        const std::lock_guard<std::mutex> lock(inbox_mutex_);
        if (inbox_.size() >= MP_MAX_PENDING_EVENTS) return MP_QUEUE_FULL;

        mp::runtime::QueuedEvent item{event, peer, {}};
        if (size) {
            const auto* bytes = static_cast<const unsigned char*>(data);
            item.payload.assign(bytes, bytes + size);
        }
        inbox_.push_back(std::move(item));
        return MP_OK;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

bool mp_session::update_peers(const mp::runtime::QueuedEvent& event)
{
    switch (event.type) {
    case MP_CONNECTED: return peers_.insert(event.peer).second;
    case MP_DISCONNECTED: return peers_.erase(event.peer) != 0;
    default: return peers_.count(event.peer) != 0;
    }
}

mp_result mp_session::tick(uint32_t elapsed_ms)
{
    {
        const std::lock_guard<std::mutex> lock(inbox_mutex_);
        const auto current = std::this_thread::get_id();
        if (game_thread_ == std::thread::id{}) game_thread_ = current;
        if (game_thread_ != current) return MP_WRONG_THREAD;
        if (ticking_) return MP_BUSY;
        if (dispatch_.empty()) dispatch_.swap(inbox_);
    }

    ticking_ = true;
    struct Reset {
        bool& flag;
        ~Reset() { flag = false; }
    } reset{ticking_};

    while (!dispatch_.empty()) {
        const auto& event = dispatch_.front();
        bool notify;
        try {
            notify = update_peers(event);
        } catch (const std::bad_alloc&) {
            return MP_OUT_OF_MEMORY;
        }
        if (notify) {
            hooks_.on_event(hooks_.user, event.type, event.peer,
                            event.payload.empty() ? nullptr : event.payload.data(),
                            static_cast<uint32_t>(event.payload.size()));
        }
        dispatch_.pop_front();
    }

    if (hooks_.on_tick) hooks_.on_tick(hooks_.user, elapsed_ms);
    return MP_OK;
}

mp_result mp_session::send(mp_peer peer, const void* data, uint32_t size)
{
    if (!valid_message(peer, data, size)) return MP_INVALID_ARGUMENT;
    {
        const std::lock_guard<std::mutex> lock(inbox_mutex_);
        if (game_thread_ == std::thread::id{}) return MP_PEER_UNKNOWN;
        if (game_thread_ != std::this_thread::get_id()) return MP_WRONG_THREAD;
    }
    if (!peers_.count(peer)) return MP_PEER_UNKNOWN;
    return hooks_.send(hooks_.user, peer, data, size) == 0 ? MP_OK : MP_TRANSPORT_ERROR;
}
