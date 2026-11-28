#pragma once

#include <mp/client/imgui_chat.hpp>
#include <mp/runtime/overlay.h>

#include "windows_key.hpp"

#include <d3d11.h>
#include <wrl/client.h>
#include <utility>

class SandboxChat {
public:
    explicit SandboxChat(mp::AdapterClient& adapter) : adapter_(adapter) {}
    ~SandboxChat()
    {
        if (ready_) mp_imgui_shutdown();
        if (window_) DestroyWindow(window_);
    }

    bool start()
    {
        const auto module = GetModuleHandleW(nullptr);
        constexpr wchar_t name[] = L"MP Sandbox chat";
        WNDCLASSW type{};
        type.lpfnWndProc = window_proc;
        type.hInstance = module;
        type.lpszClassName = name;
        type.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (!RegisterClassW(&type)) return false;
        window_ = CreateWindowExW(0, name, name, WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT, 720, 420, nullptr, nullptr, module, this);
        if (!window_) return false;

        DXGI_SWAP_CHAIN_DESC settings{};
        settings.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        settings.SampleDesc.Count = 1;
        settings.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        settings.BufferCount = 1;
        settings.OutputWindow = window_;
        settings.Windowed = TRUE;
        if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION, &settings, swap_.GetAddressOf(), nullptr, nullptr, nullptr))) return false;
        ready_ = mp_imgui_initialize(window_, swap_.Get()) == MP_OK;
        if (ready_) ShowWindow(window_, SW_SHOW);
        return ready_;
    }

    bool tick()
    {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (const auto key = std::exchange(key_down_, {}); key.first) {
                adapter_.dispatch_key(sandbox::key_name(key.first, key.second));
            }
        }
        if (closed_) return false;
        if (!IsIconic(window_)) {
            if (mp_imgui_render(draw, this) != MP_OK) return false;
            if (FAILED(swap_->Present(1, 0))) return false;
        }
        return true;
    }

private:
    static void MP_CALL draw(void* user)
    {
        auto& self = *static_cast<SandboxChat*>(user);
        self.chat_.draw(self.adapter_);
    }

    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        const auto self = reinterpret_cast<SandboxChat*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && self->ready_) {
            if (message == WM_CLOSE) { self->closed_ = true; return 0; }
            if (message == WM_SIZE && wparam != SIZE_MINIMIZED) {
                mp_imgui_before_resize();
                if (FAILED(self->swap_->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0))) self->closed_ = true;
            }
            if (self->chat_.message(self->adapter_, message, wparam, lparam) ||
                mp_imgui_message(window, message, wparam, lparam)) return 0;
            if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) &&
                !(lparam & (LPARAM{1} << 30)) && !self->chat_.capturing(self->adapter_) &&
                self->adapter_.resources_ready()) self->key_down_ = {wparam, lparam};
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    mp::AdapterClient& adapter_;
    mp::ImGuiChat chat_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swap_;
    HWND window_{};
    std::pair<WPARAM, LPARAM> key_down_{};
    bool ready_{};
    bool closed_{};
};
