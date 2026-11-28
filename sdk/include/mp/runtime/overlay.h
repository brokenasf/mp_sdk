#ifndef MP_SDK_RUNTIME_OVERLAY_H
#define MP_SDK_RUNTIME_OVERLAY_H

#include "abi.h"
#include "result.h"
#include <windows.h>
#include <dxgi.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (MP_CALL *mp_imgui_draw_fn)(void* user);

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
