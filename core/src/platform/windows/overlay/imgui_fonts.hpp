#pragma once

#include "imgui.h"
#include <windows.h>

inline void mp_imgui_load_fonts()
{
    char windows[MAX_PATH]{};
    const auto size = GetWindowsDirectoryA(windows, MAX_PATH);
    constexpr char font[] = "\\Fonts\\segoeui.ttf";
    if (!size || size + sizeof(font) > MAX_PATH) return;
    for (unsigned index = 0; index < sizeof(font); ++index) windows[size + index] = font[index];
    if (GetFileAttributesA(windows) == INVALID_FILE_ATTRIBUTES) return;
    auto* atlas = ImGui::GetIO().Fonts;
    atlas->AddFontFromFileTTF(windows, 16.0f, nullptr, atlas->GetGlyphRangesCyrillic());
}
