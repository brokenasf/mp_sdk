#include "player_interpolation.hpp"

#include <mp/shared/types/limits.hpp>

#include "protocol/validation.hpp"
#include <cmath>

namespace mp {
namespace {

constexpr float turn = 6.28318530f;

PlayerState interpolate(const PlayerState& a, const PlayerState& b, float amount)
{
    PlayerState result;
    for (std::size_t axis = 0; axis < result.position.size(); ++axis) {
        const auto lhs = static_cast<double>(a.position[axis]);
        const auto rhs = static_cast<double>(b.position[axis]);
        result.position[axis] = static_cast<float>(lhs + (rhs - lhs) * amount);
    }
    const auto offset = std::remainder(b.yaw - a.yaw, turn);
    result.yaw = std::remainder(a.yaw + offset * amount, turn);
    return result;
}

}

void PlayerInterpolation::push(std::uint32_t tick, const PlayerState& state, Clock::time_point now)
{
    if (samples_.empty()) {
        if (tick != visible_since_ && !wire::newer(tick, visible_since_)) return;
        samples_.push_back({tick, state});
        anchor_ = now;
        anchor_tick_ = tick;
        return;
    }

    const auto last = static_cast<std::uint32_t>(samples_.back().tick);
    if (!wire::newer(tick, last)) return;
    const auto absolute_tick = samples_.back().tick + (tick - last);
    samples_.push_back({absolute_tick, state});
    while (samples_.size() > 16) samples_.pop_front();

    const auto expected = static_cast<double>(anchor_tick_) +
        std::chrono::duration<double>(now - anchor_).count() * tick_hz;
    if (static_cast<double>(absolute_tick) > expected + 1 ||
        expected > static_cast<double>(absolute_tick) + tick_hz) {
        anchor_ = now;
        anchor_tick_ = absolute_tick;
    }
}

std::optional<PlayerState> PlayerInterpolation::sample(Clock::time_point now)
{
    if (samples_.empty()) return std::nullopt;
    const auto target = static_cast<double>(anchor_tick_) + tick_hz *
        (std::chrono::duration<double>(now - anchor_).count() - interpolation_ms / 1000.0);
    while (samples_.size() > 1 && static_cast<double>(samples_[1].tick) <= target) samples_.pop_front();
    const auto& first = samples_.front();
    if (samples_.size() == 1 || target <= static_cast<double>(first.tick)) return first.state;
    const auto& second = samples_[1];
    const auto amount = (target - static_cast<double>(first.tick)) / static_cast<double>(second.tick - first.tick);
    return interpolate(first.state, second.state, static_cast<float>(amount));
}

}
