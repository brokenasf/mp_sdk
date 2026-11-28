#pragma once

#include "synchronization/entity_interpolation.hpp"

namespace mp {

struct RemoteEntity {
    PlayerId player;
    EntityInterpolation history;
};

}
