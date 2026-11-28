#pragma once

#include "synchronization/player_interpolation.hpp"

namespace mp {

struct RemotePlayer {
    PlayerInterpolation history;
};

}
