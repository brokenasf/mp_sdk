#pragma once

#include <mp/runtime/session.h>

#include "events/queued_event.hpp"

#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>

struct mp_session final {
    explicit mp_session(const mp_hooks& callbacks) : hooks_(callbacks) {}

    mp_result post(mp_event event, mp_peer peer, const void* data, uint32_t size);
    mp_result tick(uint32_t elapsed_ms);
    mp_result send(mp_peer peer, const void* data, uint32_t size);

private:
    static bool valid_message(mp_peer peer, const void* data, uint32_t size) noexcept;
    bool update_peers(const mp::runtime::QueuedEvent& event);

    const mp_hooks hooks_;
    std::mutex inbox_mutex_;
    std::thread::id game_thread_;
    std::deque<mp::runtime::QueuedEvent> inbox_;
    std::deque<mp::runtime::QueuedEvent> dispatch_;
    std::unordered_set<mp_peer> peers_;
    bool ticking_ = false;
};
