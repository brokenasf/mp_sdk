#include "visibility_query.hpp"

#include <algorithm>

namespace mp {

void VisibilityQuery::nearest(EntityId self, const Position& origin, const Candidates& candidates,
                              std::size_t limit, std::vector<EntityId>& output, double max_distance_squared)
{
    scratch_.clear();
    scratch_.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        if (candidate.first == self) continue;
        double squared = 0;
        for (std::size_t axis = 0; axis < origin.size(); ++axis) {
            const auto delta = static_cast<double>(candidate.second[axis]) - origin[axis];
            squared += delta * delta;
        }
        if (squared <= max_distance_squared) scratch_.push_back({squared, candidate.first});
    }
    const auto count = std::min(scratch_.size(), limit);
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
