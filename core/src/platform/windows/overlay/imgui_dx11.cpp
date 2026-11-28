#include "mp_runtime.h"
#include "platform/windows/overlay/imgui_dx11.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "imgui_fonts.hpp"

#include <d3d11.h>
#include <wrl/client.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
using Microsoft::WRL::ComPtr;
ImGuiContext* context = nullptr;
HWND game_window = nullptr;
ComPtr<IDXGISwapChain> swap_chain;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> immediate;
ComPtr<ID3D11RenderTargetView> back_buffer;
bool rendering = false;

struct context_scope {
    explicit context_scope(ImGuiContext* selected) : previous(ImGui::GetCurrentContext())
    {
        ImGui::SetCurrentContext(selected);
    }
    ~context_scope() { ImGui::SetCurrentContext(previous); }
    ImGuiContext* previous;
};

bool create_back_buffer()
{
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(swap_chain->GetBuffer(0, IID_PPV_ARGS(texture.GetAddressOf()))) &&
           SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, back_buffer.GetAddressOf()));
}
}

bool mp::windows::imgui_active()
{
    return context != nullptr;
}

mp_result MP_CALL mp_imgui_initialize(HWND window, IDXGISwapChain* chain)
{
    if (!window || !chain) return MP_INVALID_ARGUMENT;
    if (context) return window == game_window && chain == swap_chain.Get() ? MP_OK : MP_BUSY;

    ComPtr<ID3D11Device> found_device;
    if (FAILED(chain->GetDevice(IID_PPV_ARGS(found_device.GetAddressOf())))) return MP_RUNTIME_ERROR;
    ComPtr<ID3D11DeviceContext> found_context;
    found_device->GetImmediateContext(found_context.GetAddressOf());

    context_scope restore(ImGui::GetCurrentContext());
    IMGUI_CHECKVERSION();
    auto* created = ImGui::CreateContext();
    ImGui::SetCurrentContext(created);
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    mp_imgui_load_fonts();
    if (!ImGui_ImplWin32_Init(window)) {
        ImGui::DestroyContext(created);
        return MP_RUNTIME_ERROR;
    }
    if (!ImGui_ImplDX11_Init(found_device.Get(), found_context.Get())) {
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(created);
        return MP_RUNTIME_ERROR;
    }

    context = created;
    game_window = window;
    swap_chain = chain;
    device = found_device;
    immediate = found_context;
    return MP_OK;
}

LRESULT MP_CALL mp_imgui_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (!context || window != game_window) return 0;
    context_scope scope(context);
    const auto handled = ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam);
    if (handled) return handled;

    auto& io = ImGui::GetIO();
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !wparam)) {
        for (auto& down : io.KeysDown) down = false;
        for (auto& down : io.MouseDown) down = false;
    }
    return ((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) && io.WantCaptureMouse) ||
           ((message >= WM_KEYFIRST && message <= WM_KEYLAST) && io.WantCaptureKeyboard);
}

mp_result MP_CALL mp_imgui_render(mp_imgui_draw_fn draw, void* user)
{
    if (!draw) return MP_INVALID_ARGUMENT;
    if (!context) return MP_RUNTIME_ERROR;
    if (rendering) return MP_BUSY;
    if (!back_buffer && !create_back_buffer()) return MP_RUNTIME_ERROR;

    context_scope scope(context);
    rendering = true;
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    draw(user);
    ImGui::Render();

    ID3D11RenderTargetView* previous[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ComPtr<ID3D11DepthStencilView> depth;
    immediate->OMGetRenderTargets(_countof(previous), previous, depth.GetAddressOf());
    auto* target = back_buffer.Get();
    immediate->OMSetRenderTargets(1, &target, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    immediate->OMSetRenderTargets(_countof(previous), previous, depth.Get());
    for (auto* view : previous) {
        if (view) view->Release();
    }
    rendering = false;
    return MP_OK;
}

void MP_CALL mp_imgui_before_resize()
{
    if (!rendering) back_buffer.Reset();
}

void MP_CALL mp_imgui_shutdown()
{
    if (!context || rendering) return;
    context_scope scope(context);
    if (scope.previous == context) scope.previous = nullptr;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(context);
    context = nullptr;
    game_window = nullptr;
    back_buffer.Reset();
    immediate.Reset();
    device.Reset();
    swap_chain.Reset();
}
