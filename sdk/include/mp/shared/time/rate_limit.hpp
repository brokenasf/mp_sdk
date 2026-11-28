#pragma once

#include <chrono>

namespace mp {

class RateLimit {
public:
    using Clock = std::chrono::steady_clock;

    RateLimit(double rate, double burst) : rate_(rate), burst_(burst), tokens_(burst) {}

    bool take(Clock::time_point now);

private:
    double rate_, burst_, tokens_;
    Clock::time_point last_{};
};

}
