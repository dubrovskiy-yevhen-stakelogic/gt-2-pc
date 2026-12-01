#include "game/physics/drivetrain_step.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain_split.h"
#include "game/physics/engine.h"
#include "game/physics/engine_speed.h"
#include "game/physics/gearbox.h"
#include "game/physics/motion.h"
#include "game/physics/tyre_forces.h"
#include "game/physics/wheel_forces.h"
#include "game/race/dynamics.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;
}

bool PhysDrivetrainAccepts(const GuestBytes& mem, uint32_t car) {
    const uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const int n = entry[1], axles = entry[2];
    if (axles > 4 || axles < 2 || drive[0] >= 11 || n > 4) return false;
    for (int i = 0; i < n; ++i)
        if (entry[20 + i] >= axles) return false;
    if (drive[1] != 0 && drive[3] > 1) return false;
    for (int a = 0; a < axles; ++a) {
        const int k = entry[16 + a];
        if (drive[16 + k] != 0 && k > 1) return false;
        if (entry[8 + a] > 2 && drive[16 + k] == 0) return false;
    }
    return !mem.missing();
}

bool PhysDrivetrainStep(const GuestBytes& mem, uint32_t car) {
    if (!PhysDrivetrainAccepts(mem, car)) return false;
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const uint8_t* gears = mem.At(0x00622118u, 4);
    PhysDrivetrainPrep(c, spec, entry);                                                   // 0x003511a0
    {
        const int16_t cnt = static_cast<int16_t>(mem.U16(0x00620938u));
        const uint32_t span = 4u * static_cast<uint32_t>(cnt > 0 ? cnt : 1) + 8u;
        const uint8_t* xs = mem.At(mem.U32(0x0062093cu) - 4, span) + 4;
        const uint8_t* ys = mem.At(mem.U32(0x00620940u) - 4, span) + 4;
        PhysSpeedDrag(c, entry, mem.At(0x00620984u, 0x400), GeoCurve{cnt, xs, ys});       // 0x003534a0
    }
    PhysTyreCurves(mem, car);                                                             // 0x00351850
    {
        const int8_t mode = static_cast<int8_t>(c[0x56a]);
        if (mode == 1 || mode == 2 || c[0x56b] != 0) {
            const int8_t v = static_cast<int8_t>(mem.U8(Ld(c, 4) + spec[49] + 0xf830u));
            if (v != 0) {
                const uint32_t k = FpuAdd(FpuMul(FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(v))), 0x3c23d70au, nullptr),
                                          0x3f800000u, nullptr);
                for (int i = 0; i < entry[1]; ++i) {
                    uint8_t* w = c + 356 + 236 * i;
                    const uint32_t a = FpuMul(Ld(w, 96), k, nullptr), b = FpuMul(Ld(w, 88), k, nullptr);
                    St(w, 96, a);
                    St(w, 88, b);
                }
            }
        }
    }
    PhysWheelSplit(c, entry, mem.At(0x00620cd8u, 0xdc));                                  // 0x003518e8
    PhysTyreSlip(mem, car);                                                               // 0x00352408
    PhysForwardSpeed(c, spec, entry);                                                     // 0x00351fa8
    PhysWheelDriveTorque(c, spec, entry);                                                 // 0x0036d230
    PhysLsdTransfer(mem, car);                                                            // 0x0036d2f8
    PhysDifferential(mem, car);                                                           // 0x0036d818
    PhysAxleCoupling(c, spec, entry);                                                     // 0x0036e4b8
    const EngineGlobals eg{mem.At(EngineGlobals::kBase, EngineGlobals::kSize)};
    if (DynKindIs(drive, 3)) {
        PhysRpmFromAngularSpeed(c);                                                       // 0x003694d0
        PhysGearSelectSimple(c, spec);
    } else if (DynKindIs(drive, 1)) {
        PhysEngineSpeed(c, spec, entry, eg);
        PhysGearSelectSimple(c, spec);
    } else if (DynKindIs(drive, 2)) {
        PhysEngineSpeed(c, spec, entry, eg);
        PhysGearChange(c, spec, entry, gears);
    } else if (spec[50] == 2) {
        PhysEngineSpeed(c, spec, entry, eg);
        PhysGearSelectSimple(c, spec);
    } else {
        PhysEngineSpeed(c, spec, entry, eg);
        PhysGearChange(c, spec, entry, gears);
    }
    DynTachFilter(c);                                                                     // 0x00350ed0
    uint32_t load = 0;
    for (int i = 0; i < entry[1]; ++i) load = FpuAdd(load, Ld(c, 428 + 236 * i), nullptr);
    const uint64_t stopped = FpuEq(load, 0) ? 1 : 0;
    PhysBodyForces(mem, car, static_cast<int64_t>(stopped));                              // 0x00352848
    PhysPlanarVelocity(c, entry, stopped);                                                // 0x00352c90
    return !mem.missing();
}

} // namespace gt4::game
