#include "entity_interpolation.hpp"

#include <mp/shared/types/limits.hpp>

#include "protocol/validation.hpp"
#include <cmath>
#include <numeric>

namespace mp {
namespace {

float lerp(float a, float b, float amount)
{
    return static_cast<float>(a + (static_cast<double>(b) - a) * amount);
}

EntityState interpolate(const EntityState& a, const EntityState& b, float amount)
{
    EntityState result;
    for (std::size_t axis = 0; axis < result.position.size(); ++axis) {
        result.position[axis] = lerp(a.position[axis], b.position[axis], amount);
        result.velocity[axis] = lerp(a.velocity[axis], b.velocity[axis], amount);
    }
    const auto dot = std::inner_product(a.rotation.begin(), a.rotation.end(), b.rotation.begin(), 0.0f);
    for (std::size_t axis = 0; axis < result.rotation.size(); ++axis) {
        result.rotation[axis] = lerp(a.rotation[axis], dot < 0 ? -b.rotation[axis] : b.rotation[axis], amount);
    }
    const auto length = std::sqrt(std::inner_product(result.rotation.begin(), result.rotation.end(),
                                                     result.rotation.begin(), 0.0f));
    for (auto& axis : result.rotation) axis /= length;
    result.animation = a.animation;
    return result;
}

}

std::uint64_t SnapshotClock::observe(std::uint32_t tick, Clock::time_point now)
{
    if (!started_) {
        started_ = true;
        latest_ = anchor_tick_ = (std::uint64_t{1} << 32) + tick;
        anchor_ = now;
        return latest_;
    }

    const auto last = static_cast<std::uint32_t>(latest_);
    if (!wire::newer(tick, last)) return latest_ - static_cast<std::uint32_t>(last - tick);
    latest_ += static_cast<std::uint32_t>(tick - last);
    const auto expected = static_cast<double>(anchor_tick_) +
        std::chrono::duration<double>(now - anchor_).count() * tick_hz;
    if (static_cast<double>(latest_) > expected + 1 || expected > static_cast<double>(latest_) + tick_hz) {
        anchor_tick_ = latest_;
        anchor_ = now;
    }
    return latest_;
}

double SnapshotClock::render_tick(Clock::time_point now, unsigned snapshots_per_second)
{
    if (!started_) return 0;
    const auto delay = std::max(interpolation_ms / 1000.0, 1.5 / snapshots_per_second);
    const auto estimate = static_cast<double>(anchor_tick_) + tick_hz *
        (std::chrono::duration<double>(now - anchor_).count() - delay);
    rendered_ = std::max(rendered_, std::min(estimate, static_cast<double>(latest_)));
    return rendered_;
}

void EntityInterpolation::push(std::uint64_t tick, const EntityState& state)
{
    if (!samples_.empty() && tick <= samples_.back().tick) return;
    samples_.push_back({tick, state});
    while (samples_.size() > 16) samples_.pop_front();
}

std::optional<EntityState> EntityInterpolation::sample(double target)
{
    if (samples_.empty()) return std::nullopt;
    while (samples_.size() > 1 && static_cast<double>(samples_[1].tick) <= target) samples_.pop_front();
    const auto& first = samples_.front();
    if (samples_.size() == 1 || target <= static_cast<double>(first.tick)) return first.state;
    const auto& second = samples_[1];
    const auto amount = (target - static_cast<double>(first.tick)) / static_cast<double>(second.tick - first.tick);
    return interpolate(first.state, second.state, static_cast<float>(amount));
}

}
