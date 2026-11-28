#pragma once

#include <mp/client/adapter_client.hpp>
#include <mp/shared/types/limits.hpp>

#include <array>
#include <windows.h>

namespace mp {

// Use on AdapterClient's owner thread, with the overlay's ImGui context current
// during draw(). Forward window messages before the game handles them.
class ImGuiChat {
public:
    bool message(const AdapterClient& client, UINT message, WPARAM wparam, LPARAM lparam) noexcept;
    void draw(AdapterClient& client);
    bool capturing(const AdapterClient& client) noexcept;

private:
    void sync(const AdapterClient& client) noexcept;
    std::array<char, max_chat_bytes + 1> draft_{};
    std::uint64_t generation_{};
    bool open_{};
    bool focus_{};
    LPARAM opening_scan_{};
    bool pending_{};
    const char* feedback_{};
};

// One overlay per process. Render on the game thread that owns the drawable.
class OpenGLChatOverlay {
public:
    OpenGLChatOverlay() = default;
    ~OpenGLChatOverlay();
    OpenGLChatOverlay(const OpenGLChatOverlay&) = delete;
    OpenGLChatOverlay& operator=(const OpenGLChatOverlay&) = delete;

    bool render(HWND window, HDC dc, AdapterClient& client, HGLRC context = nullptr);
    bool message(HWND window, UINT message, WPARAM wparam, LPARAM lparam, AdapterClient& client);
    bool capturing(const AdapterClient& client) noexcept;
    void shutdown() noexcept;

private:
    ImGuiChat chat_;
    void* imgui_{};
    HWND window_{};
    HDC dc_{};
    HGLRC gl_{};
};

}
