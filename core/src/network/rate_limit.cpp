#include <mp/shared/time/rate_limit.hpp>

#include <algorithm>

namespace mp {

bool RateLimit::take(Clock::time_point now)
{
    if (last_ != Clock::time_point{}) {
        tokens_ = std::min(burst_, tokens_ + std::chrono::duration<double>(now - last_).count() * rate_);
    }
    last_ = now;
    if (tokens_ < 1) return false;
    tokens_ -= 1;
    return true;
}

}
