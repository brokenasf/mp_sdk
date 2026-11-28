#pragma once

#include <mp/runtime/event.h>
#include <mp/runtime/session_types.h>

#include <vector>

namespace mp::runtime {

struct QueuedEvent {
    mp_event type;
    mp_peer peer;
    std::vector<unsigned char> payload;
};

}
