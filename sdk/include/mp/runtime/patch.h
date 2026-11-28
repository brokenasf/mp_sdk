#ifndef MP_SDK_RUNTIME_PATCH_H
#define MP_SDK_RUNTIME_PATCH_H

#include "abi.h"
#include "result.h"
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp_native_patch {
    void* address;
    const uint8_t* expected;
    const uint8_t* replacement;
    uint32_t size;
} mp_native_patch;

/* Current process only. Keep the image loaded and callers quiescent until
 * removal. The runtime copies the bytes. Group IDs are unique among patches.
 * Serialize with runtime lifecycle and native hook changes. */
MP_API mp_result MP_CALL mp_apply_patch_group(uint64_t group, HMODULE image,
                                              const mp_native_patch* patches, uint32_t count);
/* MP_PATCH_CLEANUP_ERROR retains the group for a later removal attempt. */
MP_API mp_result MP_CALL mp_remove_patch_group(uint64_t group);

#ifdef __cplusplus
}
#endif

#endif
