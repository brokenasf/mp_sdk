#pragma once

#include <mp/runtime/result.h>

namespace mp::windows {

bool start_hooks();
bool stop_hooks();
mp_result enable_hook_group(uint64_t group);
void join_mapped_hook_searches();
void release_mapped_hook_groups();

}
