#pragma once

#include <cstddef>
#include <cstdint>

namespace mp::wire {

enum class Channel : std::uint8_t { control, chat, state, resources, count };

inline constexpr auto base_channel_count = static_cast<std::size_t>(Channel::resources);

constexpr std::size_t channel_count(bool resources) noexcept
{
    return resources ? static_cast<std::size_t>(Channel::count) : base_channel_count;
}

}
