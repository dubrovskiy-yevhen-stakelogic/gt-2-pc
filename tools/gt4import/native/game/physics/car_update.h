#pragma once
// Native port of the per-car physics update 0x00344530 of CORE.GT4 US 1.01, called for every car by FUN_0034db30
// (docs/research/frame_trace.md). It runs the already-ported steps in the original order:
//   0x0036a490 contact normals, 0x0036a758 wheel ground, 0x0036b0c8 suspension, 0x0036ba88 ground contact,
//   0x0036cee8 rumble, 0x00353ee8 controller feedback, 0x00367148 tyre sound, 0x00350080 engine sound,
//   0x00366718 sound idle, 0x00345658 view lag, 0x00345a20 wheel mounts, 0x0036c9f8 rows, 0x0035d350 attitude,
//   0x0035de20 speed bookkeeping, 0x00344040 pose history, 0x003668f0 surface effects, 0x0034a668 / 0x0034a788
//   view springs.
// Verified by gt4verify row cap_phys_car_update (whole-memory comparison against oracle captures).
#include <cstdint>

#include "game/guest/bytes.h"
#include "game/physics/surface_effects.h"

namespace gt4::game {

// Checks, without writing anything, every input on which a step of the update would refuse (undefined-stack
// layouts, unknown virtual targets, endless wrap loops). The update itself must only run when this is true.
bool PhysCarUpdateAccepts(const GuestBytes& mem, uint32_t car);
// 0x00344530(car). Returns false (and writes nothing) when PhysCarUpdateAccepts is false, or when `mem` could not
// resolve an access (a capture without the page; the caller discards the result).
bool PhysCarUpdate(const GuestBytes& mem, uint32_t car, Vu0Random& rnd);

} // namespace gt4::game
