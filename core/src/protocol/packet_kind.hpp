#pragma once

#include <cstdint>

namespace mp::wire {

enum class Kind : std::uint16_t {
    hello = 1, welcome, rejection, movement, chat_request, chat_message, visibility, snapshot, world_changed, input_batch, input_state, baseline_control, chat_result,
    resource_catalog_chunk, resource_file_request, resource_file_chunk, resource_ready, script_event,
    resource_initial_world
};

}
