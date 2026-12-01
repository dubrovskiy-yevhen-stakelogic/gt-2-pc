#include "game/physics/speed_update.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"
#include "game/physics/motion.h"
#include "game/race/dynamics.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

// 0x003507a8 / 0x003507d0 / 0x00350808: 0x00350678 then one constant of the block.
uint32_t Const(const DistanceBlocks& b, int offset) {
    PhysLoadByteConstants(b.consts, b.bytes);
    return Ld(b.consts, offset);
}
} // namespace

void PhysDistanceCounterA(uint8_t* p, uint32_t d, const DistanceBlocks& b) {
    if (p[20] != 0) return;
    St(p, 4, Add(Ld(p, 4), d));
    if (FpuLt(Const(b, 12), Ld(p, 4))) St(p, 4, Const(b, 12));
}

void PhysDistanceCounterB(uint8_t* p, uint32_t d, const DistanceBlocks& b) {
    if (p[20] != 0) return;
    const uint32_t old = Ld(p, 8);
    const uint32_t v = Add(old, d);
    if (FpuLt(old, 0)) {
        St(p, 8, v);
        if (FpuLe(0, v)) St(p, 8, FpuNeg(Mul(Const(b, 20), 0x40400000u)));
    } else {
        St(p, 8, v);
    }
    if (FpuLt(Const(b, 28), Ld(p, 8))) St(p, 8, Const(b, 28));
}

void PhysDistanceCounterC(uint8_t* p, uint32_t d, const DistanceBlocks& b) {
    if (p[20] != 0) return;
    St(p, 16, Add(Ld(p, 16), d));
    if (FpuLt(b.limit, Ld(p, 16))) St(p, 16, b.limit);
}

bool PhysAxleRimSpeeds(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    const int axles = entry[2], wheels = entry[1];
    if (axles > 4) return false;
    for (int i = 0; i < wheels; ++i)
        if (entry[44 + i] > 3) return false;
    const uint8_t* drive = spec + 564;
    if (drive[0] == 3 && !FpuEq(Ld(car, 0x594), 0)) {
        const uint32_t v = Ld(car, 0x640);
        if (FpuLt(0xbe8e38e3u, v) && FpuLt(v, 0x3e8e38e3u)) return true;
    }
    uint32_t free[4] = {0, 0, 0, 0};
    for (int i = 0; i < wheels; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        if (w[70] != 0) continue;
        const uint32_t a = Ld(w, 0);
        const uint32_t c = Mul(LibmCos(a), Ld(w, 40));
        const uint32_t s = Mul(LibmSin(a), Ld(w, 44));
        St(w, 32, Sub(c, s));
        free[entry[44 + i]] = 1;
    }
    for (int i = 0; i < axles; ++i) {
        const uint8_t ratio = entry[16 + i];
        if (free[i] == 0 && drive[16 + ratio] != 0) continue;
        const uint8_t wheel = entry[12 + i];
        const uint8_t pair = entry[36 + wheel] == 127 ? wheel : entry[36 + wheel];
        const uint32_t rim = Mul(Add(Ld(car, 388 + 236 * wheel), Ld(car, 388 + 236 * pair)), 0x3f000000u);
        uint32_t k = Ld(drive, 152 + 4 * ratio);
        if (drive[1] != 0) k = Ld(drive, 152 + 4 * drive[3]);
        St(car, 0x630 + 4 * i, Mul(k, rim));
    }
    return true;
}

bool PhysSpeedUpdate(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                     uint32_t g788, const DistanceBlocks& b) {
    if (entry[2] > 4) return false;
    for (int i = 0; i < entry[1]; ++i)
        if (entry[44 + i] > 3) return false;
    PhysBodyVelocity(car, spec, entry, table, g784, g788);
    St(car, 0x6c8, Ld(car, 0x640));
    DynOdometer(car);
    if (FpuLt(Ld(car, 0x6c8), 0)) St(car, 0x6c8, FpuNeg(Ld(car, 0x6c8)));
    uint8_t* p = car + 0x6dc;
    if (p[20] == 0) {
        const uint32_t d = PhysDistanceStep(car);
        PhysDistanceCounterA(p, d, b);
        PhysDistanceCounterB(p, d, b);
        PhysDistanceCounterC(p, d, b);
    }
    if (car[0x5b6] == 0 && FpuLt(Ld(car, 0x6cc), Ld(car, 0x6c8))) St(car, 0x6cc, Ld(car, 0x6c8));
    PhysSpeedFilters(car);
    return PhysAxleRimSpeeds(car, spec, entry);
}

} // namespace gt4::game
