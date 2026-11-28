#pragma once

#include <mp/shared/types/entity.hpp>

#include <chrono>
#include <deque>
#include <optional>

namespace mp {

class SnapshotClock {
public:
    using Clock = std::chrono::steady_clock;
    std::uint64_t observe(std::uint32_t tick, Clock::time_point now);
    double render_tick(Clock::time_point now, unsigned snapshots_per_second);

private:
    std::uint64_t latest_{};
    std::uint64_t anchor_tick_{};
    Clock::time_point anchor_{};
    double rendered_{};
    bool started_{};
};

class EntityInterpolation {
public:
    void push(std::uint64_t tick, const EntityState& state);
    std::optional<EntityState> sample(double target);

private:
    struct Sample { std::uint64_t tick; EntityState state; };
    std::deque<Sample> samples_;
};

}
