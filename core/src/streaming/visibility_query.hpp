#pragma once

#include <mp/shared/types/player_id.hpp>
#include <mp/shared/types/player_state.hpp>

#include <utility>
#include <vector>

namespace mp {

class VisibilityQuery {
public:
    // The output is ordered by ID for linear set differences.
    void nearest(PlayerId self, const PlayerState& origin,
                 const std::vector<std::pair<PlayerId, PlayerState>>& candidates,
                 std::vector<PlayerId>& output);

private:
    struct Candidate {
        double distance_squared;
        PlayerId id;
    };

    std::vector<Candidate> scratch_;
};

}
