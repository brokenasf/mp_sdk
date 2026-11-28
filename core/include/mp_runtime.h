#ifndef MP_RUNTIME_H
#define MP_RUNTIME_H

#include "mp_game.h"
#include <windows.h>
#include <dxgi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp_native_hook {
    const char* name;
    void* target;
    void* detour;
    void** original;
} mp_native_hook;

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

typedef void (MP_CALL *mp_imgui_draw_fn)(void* user);

/* Lifecycle and native hook changes are serialized by the game. */
MP_API mp_result MP_CALL mp_runtime_initialize(const wchar_t* log_directory);
MP_API mp_result MP_CALL mp_runtime_shutdown(void);
MP_API void MP_CALL mp_log(const char* message);

/* Keep each original slot alive until successfully removed. Stop calls to
 * the target functions while installing or removing their hooks. */
MP_API mp_result MP_CALL mp_install_hooks(const mp_native_hook* hooks, uint32_t count);
MP_API mp_result MP_CALL mp_remove_hook(void* target);

/* Group 0 is the default; other IDs are assigned by the game. Disable keeps
 * the trampoline alive. Remove requires the target and detour to be quiescent. */
MP_API mp_result MP_CALL mp_install_hook_group(uint64_t group, const mp_native_hook* hooks, uint32_t count);
MP_API mp_result MP_CALL mp_disable_hook_group(uint64_t group);
MP_API mp_result MP_CALL mp_remove_hook_group(uint64_t group);

/* Search executable sections of a loaded x64 image for one match. Patterns
 * use fixed hex bytes and '?' wildcards. A RIP displacement is signed disp32
 * relative to the end of the operand. Keep the module mapped while in use. */
MP_API mp_result MP_CALL mp_resolve_signature(HMODULE module, const mp_signature* signature, void** address);
MP_API mp_result MP_CALL mp_install_signature_hooks(uint64_t group, HMODULE module,
                                                    const mp_signature_hook* hooks, uint32_t count);

/* Call all ImGui functions on one owning thread. Forward window messages
 * from the game window and release the back buffer before ResizeBuffers. */
MP_API mp_result MP_CALL mp_imgui_initialize(HWND window, IDXGISwapChain* swap_chain);
MP_API LRESULT MP_CALL mp_imgui_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
MP_API mp_result MP_CALL mp_imgui_render(mp_imgui_draw_fn draw, void* user);
MP_API void MP_CALL mp_imgui_before_resize(void);
MP_API void MP_CALL mp_imgui_shutdown(void);

/* Alternative to manual forwarding. Attach and detach on the window thread
 * with all callers of the shared DXGI methods quiescent. The game's window
 * and supplied swap chain run on that same thread. Group UINT64_MAX is reserved. */
MP_API mp_result MP_CALL mp_imgui_attach_dx11(HWND window, IDXGISwapChain* swap_chain,
                                               mp_imgui_draw_fn draw, void* user);
MP_API mp_result MP_CALL mp_imgui_detach_dx11(void);

#ifdef __cplusplus
}
#endif
#endif