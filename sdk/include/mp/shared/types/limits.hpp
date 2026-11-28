#pragma once

#include <cstddef>
#include <cstdint>

namespace mp {

inline constexpr std::uint16_t protocol_version = 4;
inline constexpr std::size_t max_players = 1000;
inline constexpr std::size_t max_visible_players = 64;
inline constexpr std::size_t max_objects = 1024;
inline constexpr std::size_t max_visible_objects = 64;
inline constexpr std::size_t max_visible_entities = max_visible_players + max_visible_objects;
inline constexpr std::size_t max_packet_bytes = 1000;
inline constexpr std::size_t max_nickname_bytes = 32;
inline constexpr std::size_t max_chat_bytes = 256;
inline constexpr unsigned tick_hz = 20;
inline constexpr unsigned visibility_hz = 5;
inline constexpr unsigned snapshot_hz = 10;
constexpr bool valid_snapshot_rate(unsigned hz) noexcept { return hz == 5 || hz == 10 || hz == 20; }
inline constexpr unsigned interpolation_ms = 150;
inline constexpr std::uint16_t default_port = 27020;

}
