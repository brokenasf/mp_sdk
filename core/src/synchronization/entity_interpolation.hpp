#pragma once

#include <mp/shared/types/entity.hpp>

#include <chrono>
#include <deque>
#include <optional>

namespace mp {

class EntityInterpolation {
public:
    using Clock = std::chrono::steady_clock;
    explicit EntityInterpolation(std::uint32_t visible_since) : visible_since_(visible_since) {}
    void push(std::uint32_t tick, const EntityState& state, Clock::time_point now);
    std::optional<EntityState> sample(Clock::time_point now);

private:
    struct Sample { std::uint64_t tick; EntityState state; };
    std::uint32_t visible_since_;
    std::deque<Sample> samples_;
    Clock::time_point anchor_{};
    std::uint64_t anchor_tick_{};
};

}
