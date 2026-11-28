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
 * For a PE mapped outside the loader, pass its allocation base with sections
 * laid out by virtual address. Keep the image mapped while in use. */
MP_API mp_result MP_CALL mp_resolve_signature(HMODULE module, const mp_signature* signature, void** address);
MP_API mp_result MP_CALL mp_install_signature_hooks(uint64_t group, HMODULE module,
                                                    const mp_signature_hook* hooks, uint32_t count);

typedef struct mp_mapped_image_key {
    uint32_t machine;
    uint32_t timestamp;
    uint32_t size_of_image;
    uint32_t entry_rva;
} mp_mapped_image_key;

/* Start a cancellable lookup for a mapped image. MP_OK means startup was
 * accepted. The runtime logs the eventual result. It writes image before
 * enabling the detours. Keep the image mapped and arrange for the targets
 * to be idle during installation. The detours and output slots belong to
 * one module, which the runtime retains. Keep the registration and slots
 * valid through quiescent runtime shutdown when a hook was installed.
 * Lifecycle calls are serialized
 * by the caller. Use a distinct nonzero group for each registration. */
MP_API mp_result MP_CALL mp_start_mapped_image_hooks(uint64_t group, const mp_mapped_image_key* key,
    const mp_signature_hook* hooks, uint32_t count, HMODULE* image);

/* Cancel lookup, wait for installation to finish, and disable the group.
 * In-flight detours keep their trampolines. Restart uses the same registration. */
MP_API mp_result MP_CALL mp_stop_mapped_image_hooks(uint64_t group);

#ifdef __cplusplus
}
#endif

#endif
