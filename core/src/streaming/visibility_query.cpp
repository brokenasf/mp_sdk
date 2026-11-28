#include "visibility_query.hpp"

#include <mp/shared/types/limits.hpp>

#include <algorithm>

namespace mp {

void VisibilityQuery::nearest(PlayerId self, const PlayerState& origin,
                              const std::vector<std::pair<PlayerId, PlayerState>>& candidates,
                              std::vector<PlayerId>& output)
{
    scratch_.clear();
    scratch_.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        if (candidate.first == self) continue;
        double squared = 0;
        for (std::size_t axis = 0; axis < origin.position.size(); ++axis) {
            const auto delta = static_cast<double>(candidate.second.position[axis]) - origin.position[axis];
            squared += delta * delta;
        }
        scratch_.push_back({squared, candidate.first});
    }
    const auto count = std::min(scratch_.size(), max_visible_players);
    if (count < scratch_.size()) {
        std::nth_element(scratch_.begin(), scratch_.begin() + count, scratch_.end(),
            [](const Candidate& lhs, const Candidate& rhs) {
                if (lhs.distance_squared == rhs.distance_squared) return lhs.id < rhs.id;
                return lhs.distance_squared < rhs.distance_squared;
            });
    }

    output.clear();
    output.reserve(count);
    for (std::size_t i = 0; i < count; ++i) output.push_back(scratch_[i].id);
    std::sort(output.begin(), output.end());
}

}
