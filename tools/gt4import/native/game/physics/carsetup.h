#pragma once
// In-race car setup of CORE.GT4 US 1.01: 0x00363b10, called per car by the race start (DynamicsConductor vf28,
// 0x0034d490), with its car-physics parts ported (CPRM switches 0x003f1700..0x003f1750, assist flags, the physics
// initialisation 0x00361908, reset 0x00363560, ...). Routines of other subsystems that the setup calls (AI line,
// course grid / lap bookkeeping, conductor virtuals) go through RaceHost by their original address until they have
// native ports; the gt4verify row "carsetup_race" implements RaceHost with the original code in the oracle and
// compares the whole RAM after each car against the original run.
#include <cstdint>
#include <initializer_list>

#include "game/physics/carparams_init.h"

namespace gt4::game::carparams {

struct HostResult {
    uint64_t v0 = 0, v0hi = 0;   // v0 (128-bit: lower / upper 64 bits)
    uint32_t f0 = 0;             // $f0
};

class RaceHost {
public:
    virtual ~RaceHost() = default;
    // Runs the original routine `fn` (EE ABI: integer args a0..t3, float args $f12..; stack frame below
    // `frame`, the caller's frame base).
    virtual HostResult Call(uint32_t fn, std::initializer_list<uint64_t> args, std::initializer_list<uint32_t> fargs,
                            uint32_t frame) = 0;
};

struct RaceCarArgs {
    uint32_t dyn = 0;        // a0: car dynamics object (0x10a0 bytes)
    uint32_t cprm = 0;       // a1: car parameter block (0x003f3b68 output)
    uint32_t a2 = 0;         // passed to 0x003630c0
    uint32_t mode = 0;       // a3: -> dyn+0x56a
    uint32_t t0 = 0;         // -> 0x00362e10
    uint32_t t1 = 0;         // -> dyn+0x545
    uint32_t index = 0;      // t2: car index
    uint32_t start = 0;      // t3: start kind (grid / rolling ...)
    uint32_t pose[4] = {};   // $f12..$f15: x, z, y, yaw (raw floats)
    uint32_t sp = 0;         // caller's sp: stack args at sp+0 (lap offset), sp+8 (speed km/h), sp+16 (option record)
};

// 0x00363b10. Returns its v0 (the result of 0x00361908, 0). The original's own frame (0x100 bytes below a.sp) is
// used for the out-parameters it passes to host routines.
uint32_t RaceCarSetup(Guest g, const RaceCarArgs& a, RaceHost& host);

// 0x00363560: car reset (motion state, wheels, gear / clutch / tachometer state).
void RaceCarReset(Guest g, uint32_t dyn);

// 0x003630c0 and 0x003455f0, also used when the license finish scene relocates the car.
// `frame` is the 003630c0 scratch frame; pose is x, z, y, yaw in EE float bits.
void RaceCarPlaceAt(Guest g, const uint32_t pose[4], uint32_t dyn, uint32_t mode, uint32_t frame, RaceHost& host);
void RaceCarHistoryReset(Guest g, uint32_t dyn);

} // namespace gt4::game::carparams
