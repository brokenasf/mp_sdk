#pragma once

namespace mp::windows {
void start_patches();
bool stop_patches();

#ifdef MP_PATCH_TESTING
void fail_patch_after(unsigned successful_writes);
#endif
}
