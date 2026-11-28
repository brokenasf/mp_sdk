#pragma once

#include <charconv>
#include <string_view>

namespace mp {

// Numeric endpoints use the canonical dotted-decimal form accepted by ENet.
inline bool is_ipv4_address(std::string_view address) noexcept
{
    for (int octet = 0; octet < 4; ++octet) {
        const auto dot = address.find('.');
        if ((dot == std::string_view::npos) != (octet == 3)) return false;
        const auto digits = address.substr(0, dot);
        if (digits.empty() || digits.size() > 3 || (digits.size() > 1 && digits.front() == '0')) return false;
        unsigned number{};
        const auto end = digits.data() + digits.size();
        const auto parsed = std::from_chars(digits.data(), end, number);
        if (parsed.ec != std::errc{} || parsed.ptr != end || number > 255) return false;
        if (octet != 3) address.remove_prefix(dot + 1);
    }
    return true;
}

}
