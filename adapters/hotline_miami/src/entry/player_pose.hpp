#pragma once

#include <mp/adapter/adapter.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hotline_miami {

using std::uint32_t;

struct Position {
    double x, y;
};

inline constexpr double pixels_per_unit = 64.0;
inline constexpr double pi = 3.14159265358979323846;
inline constexpr uint32_t pose_ready = 0x80000000u;
inline constexpr uint32_t image_mask = 0x7FFFu;
inline constexpr uint32_t sprite_mask = 0xFFFFu;
// The native atlas resolves archive sprites below this bound. Higher IDs refer to process-local resources.
inline constexpr uint32_t archive_sprite_limit = 0x5E4u;

inline uint32_t encode_animation(int sprite, int image) noexcept
{
    if (sprite < 0 || static_cast<uint32_t>(sprite) >= archive_sprite_limit ||
        image < 0 || static_cast<uint32_t>(image) > image_mask) return pose_ready;
    return pose_ready | ((static_cast<uint32_t>(sprite) + 1) << 15) | static_cast<uint32_t>(image);
}

inline bool decode_animation(uint32_t animation, int& sprite, int& image) noexcept
{
    const auto encoded_sprite = (animation >> 15) & sprite_mask;
    if (!(animation & pose_ready) || !encoded_sprite || encoded_sprite > archive_sprite_limit) return false;
    sprite = static_cast<int>(encoded_sprite - 1);
    image = static_cast<int>(animation & image_mask);
    return true;
}

inline bool has_pose(const mp_adapter_state& state) noexcept
{
    return state.animation & pose_ready;
}

// The native game already resolved obstacles along start -> end. Never push off that path.
inline double contact_progress(Position start, Position end, Position remote) noexcept
{
    constexpr double body_distance = 10.0;
    constexpr double approach_distance = 16.0;
    constexpr double max_step = 24.0;
    const double dx = end.x - start.x, dy = end.y - start.y;
    const double length_squared = dx * dx + dy * dy;
    if (!(length_squared > 0.0 && length_squared <= max_step * max_step)) return 1.0;

    const double x = start.x - remote.x, y = start.y - remote.y;
    const double dot = x * dx + y * dy;
    // Allow an overlapping player to leave the shared spawn or retreat from a peer.
    if (!(dot < 0.0)) return 1.0;
    const double distance_squared = x * x + y * y;
    const auto entry = [&](double radius) {
        if (distance_squared < radius * radius) return 0.0;
        const auto discriminant = dot * dot - length_squared * (distance_squared - radius * radius);
        if (discriminant <= 0.0) return 1.0;
        return std::clamp((-dot - std::sqrt(discriminant)) / length_squared, 0.0, 1.0);
    };
    const auto approach = entry(approach_distance);
    // A tangent to the inner circle is unobstructed. Inside it, only improving separation is allowed.
    return std::min(approach + (1.0 - approach) * 0.4, entry(body_distance));
}

}
