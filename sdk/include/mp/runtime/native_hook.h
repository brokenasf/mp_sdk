#ifndef MP_SDK_RUNTIME_NATIVE_HOOK_H
#define MP_SDK_RUNTIME_NATIVE_HOOK_H

#include "abi.h"
#include "result.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp_native_hook {
    const char* name;
    void* target;
    void* detour;
    void** original;
} mp_native_hook;

/* Keep each original slot alive until successfully removed. Stop calls to
 * the target functions while installing or removing their hooks. */
MP_API mp_result MP_CALL mp_install_hooks(const mp_native_hook* hooks, uint32_t count);
MP_API mp_result MP_CALL mp_remove_hook(void* target);

/* Group 0 is the default; other IDs are assigned by the game. Disable keeps
 * the trampoline alive. Remove requires the target and detour to be quiescent. */
MP_API mp_result MP_CALL mp_install_hook_group(uint64_t group, const mp_native_hook* hooks, uint32_t count);
MP_API mp_result MP_CALL mp_disable_hook_group(uint64_t group);
MP_API mp_result MP_CALL mp_remove_hook_group(uint64_t group);

#ifdef __cplusplus
}
#endif

#endif
