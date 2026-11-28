#include "utf8.hpp"

namespace mp {

bool valid_utf8(std::string_view value)
{
    for (std::size_t i = 0; i < value.size();) {
        const auto first = static_cast<unsigned char>(value[i++]);
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return false;
        const unsigned length = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        if (length - 1 > value.size() - i) return false;

        const auto second = static_cast<unsigned char>(value[i]);
        if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second > 0x9f) ||
            (first == 0xf0 && second < 0x90) || (first == 0xf4 && second > 0x8f)) return false;
        for (unsigned n = 1; n < length; ++n) {
            if ((static_cast<unsigned char>(value[i++]) & 0xc0) != 0x80) return false;
        }
    }
    return true;
}

}
