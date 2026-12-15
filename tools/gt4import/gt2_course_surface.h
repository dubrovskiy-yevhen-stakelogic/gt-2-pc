#pragma once
#include <cstdint>
#include <vector>
#include "game/sim/ground.h"

namespace gt4::host {
// Build the native GT4 query format from GT2's collision polygons, not its render mesh.
// The returned block owns its data and uses section-relative RNW4 pointers.
std::vector<uint8_t> BuildGt2Runway(const gt2::sim::CourseSurface& course, float length);
}
