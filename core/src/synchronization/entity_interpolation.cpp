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

void EntityInterpolation::push(std::uint32_t tick, const EntityState& state, Clock::time_point now)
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

std::optional<EntityState> EntityInterpolation::sample(Clock::time_point now)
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
