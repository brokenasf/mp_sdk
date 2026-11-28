#pragma once

#include <mp/shared/types/entity.hpp>

#include <limits>
#include <utility>
#include <vector>

namespace mp {

class VisibilityQuery {
public:
    // The output is ordered by ID for linear set differences.
    using Position = decltype(EntityState::position);
    using Candidates = std::vector<std::pair<EntityId, Position>>;
    void nearest(EntityId self, const Position& origin, const Candidates& candidates,
                 std::size_t limit, std::vector<EntityId>& output,
                 double max_distance_squared = std::numeric_limits<double>::infinity());

private:
    struct Candidate {
        double distance_squared;
        EntityId id;
    };

    std::vector<Candidate> scratch_;
};

}
