#include "mp_runtime.h"
#include "hooking/hook_scope.hpp"
#include "platform/windows/overlay/imgui_dx11.hpp"

#include <commctrl.h>

extern "C" void mp_dxgi_methods(IDXGISwapChain* chain, void** present, void** resize);

namespace {
using present_fn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using resize_fn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

constexpr uint64_t dxgi_group = UINT64_MAX;
constexpr UINT_PTR subclass_id = 1;
constexpr char present_name[] = "DXGI Present";
constexpr char resize_name[] = "DXGI ResizeBuffers";

struct overlay_hooks {
    HWND window = nullptr;
    IDXGISwapChain* chain = nullptr;
    DWORD thread = 0;
    mp_imgui_draw_fn draw = nullptr;
    void* user = nullptr;
    void* present = nullptr;
    void* resize = nullptr;
    bool subclassed = false;
    bool attached = false;
    bool rendering = false;
    bool reported_render_failure = false;
};

overlay_hooks overlay;

bool is_overlay_call(IDXGISwapChain* chain)
{
    return GetCurrentThreadId() == overlay.thread && overlay.attached && overlay.chain == chain;
}

HRESULT STDMETHODCALLTYPE on_present(IDXGISwapChain* chain, UINT interval, UINT flags)
{
    const auto original = reinterpret_cast<present_fn>(overlay.present);
    if (is_overlay_call(chain) && overlay.window && !(flags & DXGI_PRESENT_TEST) && !overlay.rendering) {
        const mp::windows::hook_scope scope(present_name);
        overlay.rendering = true;
        const auto result = mp_imgui_render(overlay.draw, overlay.user);
        overlay.rendering = false;
        if (result != MP_OK && !overlay.reported_render_failure) {
            mp_log("DXGI Present: ImGui rendering failed");
            overlay.reported_render_failure = true;
        }
    }
    return original(chain, interval, flags);
}

HRESULT STDMETHODCALLTYPE on_resize(IDXGISwapChain* chain, UINT count, UINT width, UINT height,
                                    DXGI_FORMAT format, UINT flags)
{
    const auto original = reinterpret_cast<resize_fn>(overlay.resize);
    if (is_overlay_call(chain)) {
        const mp::windows::hook_scope scope(resize_name);
        mp_imgui_before_resize();
    }
    return original(chain, count, width, height, format, flags);
}

LRESULT CALLBACK window_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                                UINT_PTR id, DWORD_PTR)
{
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, window_message, id);
        overlay.subclassed = false;
        overlay.window = nullptr;
    } else if (overlay.attached) {
        const auto handled = mp_imgui_message(window, message, wparam, lparam);
        if (handled) return handled;
    }
    return DefSubclassProc(window, message, wparam, lparam);
}
}

mp_result MP_CALL mp_imgui_attach_dx11(HWND window, IDXGISwapChain* chain, mp_imgui_draw_fn draw, void* user)
{
    if (!window || !chain || !draw) return MP_INVALID_ARGUMENT;
    if (overlay.thread || mp::windows::imgui_active()) return MP_BUSY;
    if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) return MP_INVALID_ARGUMENT;

    auto result = mp_imgui_initialize(window, chain);
    if (result != MP_OK) return result;
    overlay.window = window;
    overlay.chain = chain;
    overlay.thread = GetCurrentThreadId();
    overlay.draw = draw;
    overlay.user = user;

    void* present_target = nullptr;
    void* resize_target = nullptr;
    mp_dxgi_methods(chain, &present_target, &resize_target);
    const mp_native_hook hooks[] = {
        {resize_name, resize_target, reinterpret_cast<void*>(on_resize), &overlay.resize},
        {present_name, present_target, reinterpret_cast<void*>(on_present), &overlay.present}
    };
    result = mp_install_hook_group(dxgi_group, hooks, _countof(hooks));
    if (result != MP_OK) {
        if (result != MP_HOOK_CLEANUP_ERROR) {
            mp_imgui_shutdown();
            overlay = {};
        }
        return result;
    }

    if (!SetWindowSubclass(window, window_message, subclass_id, 0)) {
        mp_log("ImGui window subclass installation failed");
        return mp_imgui_detach_dx11() == MP_OK ? MP_RUNTIME_ERROR : MP_HOOK_CLEANUP_ERROR;
    }
    overlay.subclassed = true;
    overlay.attached = true;
    return MP_OK;
}

mp_result MP_CALL mp_imgui_detach_dx11()
{
    if (!overlay.thread) return MP_OK;
    if (overlay.thread != GetCurrentThreadId() || overlay.rendering) return MP_BUSY;

    overlay.attached = false;
    if (overlay.subclassed) {
        if (!RemoveWindowSubclass(overlay.window, window_message, subclass_id)) {
            mp_log("ImGui window subclass removal failed");
            return MP_HOOK_CLEANUP_ERROR;
        }
        overlay.subclassed = false;
    }
    const auto result = mp_remove_hook_group(dxgi_group);
    if (result != MP_OK) return result;

    mp_imgui_shutdown();
    overlay = {};
    return MP_OK;
}
