#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mp::wire {

inline constexpr std::size_t resource_event_arguments = 8;
inline constexpr std::size_t resource_event_string_bytes = 256;
inline constexpr std::size_t resource_event_name_bytes = 64;

// Nil is shared with the native Lua/adapter interface, but is not a wire value.
using ScriptValue = std::variant<std::monostate, bool, std::int64_t, double, std::string>;
using ScriptValues = std::vector<ScriptValue>;

constexpr bool valid_script_name(std::string_view name) noexcept
{
    if (name.empty() || name.size() > resource_event_name_bytes) return false;
    for (const char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.' || c == ':')) return false;
    }
    return true;
}

}
