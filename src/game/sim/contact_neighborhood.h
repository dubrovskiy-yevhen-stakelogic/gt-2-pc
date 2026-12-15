#pragma once
#include "game/sim/ground.h"

namespace gt2::sim {

// Scoped to one car pose. Preserve the search order for overlapping decks.
struct ContactNeighborhood {
    struct List {
        uint32_t hint = UINT32_MAX;
        uint16_t indices[65];
        unsigned count;
    };
    List route, surfaces[4];
    int64_t x = INT64_MIN, z = INT64_MIN;
    void Query(const CourseSurface& course, ContactQuery& query);
};

}
