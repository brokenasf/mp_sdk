#pragma once

#include <mp/shared/types/limits.hpp>

#include <charconv>
#include <string_view>

inline bool parse_port(std::string_view text, std::uint16_t& port)
{
    const auto result = std::from_chars(text.data(), text.data() + text.size(), port);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() && port != 0;
}
