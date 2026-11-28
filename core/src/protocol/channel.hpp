#pragma once

#include <cstdint>

namespace mp::wire {

enum class Channel : std::uint8_t { control, chat, state, count };

}
