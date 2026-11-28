#pragma once

#include "synchronization/entity_interpolation.hpp"

namespace mp {

struct RemoteEntity {
    Entity entity;
    EntityInterpolation history;
};

}
