#ifndef MP_SDK_RUNTIME_SIGNATURE_H
#define MP_SDK_RUNTIME_SIGNATURE_H

#include "abi.h"
#include "result.h"
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t mp_signature_kind;
enum { MP_SIGNATURE_FUNCTION = 1, MP_SIGNATURE_RIP_RELATIVE = 2 };

typedef struct mp_signature {
    const char* name;
    const char* pattern;
    mp_signature_kind kind;
    uint32_t displacement_offset;
} mp_signature;

typedef struct mp_signature_hook {
    mp_signature signature;
    void* detour;
    void** original;
} mp_signature_hook;

/* Search executable sections of a loaded x86 or x64 image for one match.
 * Patterns use fixed hex bytes and '?' wildcards. On x64 a RIP displacement
 * is signed disp32 relative to the end of the operand. On x86 requesting
 * MP_SIGNATURE_RIP_RELATIVE returns MP_INVALID_ARGUMENT.
 * Keep the module mapped while in use. */
MP_API mp_result MP_CALL mp_resolve_signature(HMODULE module, const mp_signature* signature, void** address);
MP_API mp_result MP_CALL mp_install_signature_hooks(uint64_t group, HMODULE module,
                                                    const mp_signature_hook* hooks, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif
