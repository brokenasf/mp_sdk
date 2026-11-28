#pragma once

#include <windows.h>

#include <string>

namespace sandbox {

inline std::string key_name(WPARAM key, LPARAM flags)
{
    const bool extended = flags & (LPARAM{1} << 24);
    if (key == VK_SHIFT) {
        const auto side = MapVirtualKeyW((static_cast<UINT>(flags) >> 16) & 0xffu, MAPVK_VSC_TO_VK_EX);
        if (side == VK_LSHIFT || side == VK_RSHIFT) key = side;
    }
    if (key >= 'A' && key <= 'Z') return std::string(1, static_cast<char>(key));
    if (key >= '0' && key <= '9') return std::string(1, static_cast<char>(key));
    if (key >= VK_F1 && key <= VK_F24) return "F" + std::to_string(key - VK_F1 + 1);
    if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) return "Numpad" + std::to_string(key - VK_NUMPAD0);
    switch (key) {
    case VK_BACK: return "Backspace";
    case VK_TAB: return "Tab";
    case VK_RETURN: return extended ? "NumpadEnter" : "Enter";
    case VK_ESCAPE: return "Escape";
    case VK_SPACE: return "Space";
    case VK_PRIOR: return extended ? "PageUp" : "Numpad9";
    case VK_NEXT: return extended ? "PageDown" : "Numpad3";
    case VK_END: return extended ? "End" : "Numpad1";
    case VK_HOME: return extended ? "Home" : "Numpad7";
    case VK_LEFT: return extended ? "Left" : "Numpad4";
    case VK_UP: return extended ? "Up" : "Numpad8";
    case VK_RIGHT: return extended ? "Right" : "Numpad6";
    case VK_DOWN: return extended ? "Down" : "Numpad2";
    case VK_CLEAR: return "Numpad5";
    case VK_INSERT: return extended ? "Insert" : "Numpad0";
    case VK_DELETE: return extended ? "Delete" : "NumpadDecimal";
    case VK_MULTIPLY: return "NumpadMultiply";
    case VK_ADD: return "NumpadAdd";
    case VK_SUBTRACT: return "NumpadSubtract";
    case VK_SEPARATOR: return "NumpadSeparator";
    case VK_DECIMAL: return "NumpadDecimal";
    case VK_DIVIDE: return "NumpadDivide";
    case VK_LSHIFT: return "LeftShift";
    case VK_RSHIFT: return "RightShift";
    case VK_CONTROL: return extended ? "RightControl" : "LeftControl";
    case VK_LCONTROL: return "LeftControl";
    case VK_RCONTROL: return "RightControl";
    case VK_MENU: return extended ? "RightAlt" : "LeftAlt";
    case VK_LMENU: return "LeftAlt";
    case VK_RMENU: return "RightAlt";
    case VK_LWIN: return "LeftWin";
    case VK_RWIN: return "RightWin";
    case VK_CAPITAL: return "CapsLock";
    case VK_NUMLOCK: return "NumLock";
    case VK_SCROLL: return "ScrollLock";
    case VK_PAUSE: return "Pause";
    case VK_SNAPSHOT: return "PrintScreen";
    default:
        if (!key || key > 0xff) return {};
        constexpr char digits[] = "0123456789ABCDEF";
        return {'V', 'K', '_', digits[key >> 4], digits[key & 0xf]};
    }
}

}
