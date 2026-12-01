#include "game/physics/gearbox.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/engine.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kRpmToRad = 0x3dd6774eu, kWalk = 0x3e8e38e3u;   // 2pi/60, 0.2778 (1 km/h)

inline int8_t S8(uint8_t b) { return static_cast<int8_t>(b); }

// Manual gearbox request shared by 0x0036c690 / 0x0036c780 / 0x0036c850 once the shift timer is idle.
int64_t ShiftByInput(uint8_t* car, const uint8_t* spec, uint8_t gear, bool downToZeroAllowed) {
    const int8_t v = S8(car[0x567]);
    if (v > 0) {
        if (gear < spec[566]) {
            car[0x62a] = 1;
            return gear + 1;
        }
        return -1;
    }
    if (v == 0) return -1;
    if (downToZeroAllowed ? gear <= 0 : gear < 2) return -1;
    car[0x62a] = 1;
    return gear - 1;
}
} // namespace

uint32_t PhysScaleByte(const uint8_t* p, uint32_t x) { return (x * p[131]) >> 7; }

int32_t PhysUpshiftRpm(const uint8_t* car, const uint8_t* spec) {
    uint32_t rpm = raw::Ld16(spec, 610);
    if ((Ld(car, 0x568) & 0xffff0000u) == 0x10000u) rpm = PhysScaleByte(car, rpm);
    return static_cast<int32_t>(rpm);
}

int32_t PhysDownshiftRpm(const uint8_t* car, const uint8_t* spec, int64_t g) {
    uint32_t rpm = raw::Ld16(spec, static_cast<int>(608 + 2 * g));
    if (S8(car[0x56a]) == 1) rpm = PhysScaleByte(car, rpm);
    return static_cast<int32_t>(rpm);
}

int64_t PhysGearForSpeed(const uint8_t* car, const uint8_t* spec, uint32_t v) {
    if (FpuLt(v, 0)) return 0;
    const uint8_t* drive = spec + 564;
    if (DynKindIs(drive, 3)) return 1;
    if (DynKindIs(drive, 1)) return 1;
    const int gears = drive[2];
    for (int g = 1; g < gears; ++g) {
        const int32_t up = PhysUpshiftRpm(car, spec) - (g == 1 ? 2000 : 500);
        const uint32_t limit = Div(Mul(FpuCvtSW(static_cast<uint32_t>(up)), kRpmToRad), Ld(spec, 672 + 4 * (g - 1)));
        if (FpuLt(v, limit)) return g;
    }
    return gears;
}

void PhysGearTiming(uint8_t* car) {
    const uint32_t throttle = Ld(car, 0x58c);
    int32_t target = -1;
    if (!FpuLe(throttle, 0)) target = static_cast<int32_t>(FpuCvtWS(Mul(Sub(kOne, throttle), 0x40400000u)));
    if (FpuEq(Ld(car, 0x590), kOne)) target = 0;
    if (car[0x62c] != 0) car[0x62c] = static_cast<uint8_t>(car[0x62c] - 1);
    const uint8_t cur = car[0x62b];
    if (target == cur || target == -1) {
        car[0x62d] = 0;
        return;
    }
    const uint8_t n = static_cast<uint8_t>(car[0x62d] + 1);
    car[0x62d] = n;
    uint8_t next;
    if (target < cur) {
        if (n < 13) return;
        next = static_cast<uint8_t>(cur - 1);
    } else {
        if (n < 61) return;
        next = static_cast<uint8_t>(cur + 1);
    }
    car[0x62c] = 60;
    car[0x62b] = next;
    car[0x62d] = 0;
}

int64_t PhysAutoGear(uint8_t* car, const uint8_t* spec, const uint8_t* entry, int64_t automatic, const uint8_t* g) {
    const uint8_t* drive = spec + 564;
    const uint8_t gear = car[0x624];
    if (raw::Ld16(car, 0x62e) != 0) raw::St16(car, 0x62e, static_cast<uint16_t>(raw::Ld16(car, 0x62e) + 0xffff));
    if (automatic != 0) PhysGearTiming(car);
    if (car[0x62a] != 0) {
        const uint8_t t = static_cast<uint8_t>(car[0x62a] - 1);
        car[0x62a] = t;
        if (g[0] != 2) return -1;
        if (t != 0) return -1;
        if (S8(car[0x567]) != 0) car[0x62a] = 1;
        return -1;
    }
    if (S8(car[0x566]) != 0) return gear != 0 ? 0 : -1;
    const uint32_t v = Ld(car, 0x640);
    if (FpuLt(kWalk, v) && gear == 0) return 1;
    bool upCheck = true;
    if (FpuLt(0, Ld(car, 0x598))) {
        if (FpuLt(v, kWalk)) return gear == 1 ? -1 : 1;
    } else if (FpuLt(v, FpuNeg(kWalk))) {
        if (gear != 0) return 0;
        upCheck = false;
    }
    if (upCheck && gear > 0 && gear < drive[2]) {
        const uint32_t limit = Div(Mul(FpuCvtSW(static_cast<uint32_t>(raw::Ld16(spec, 512) + 500)), kRpmToRad),
                                   Ld(drive, 104 + 4 * gear));
        if (FpuLt(limit, v)) return gear + 1;
    }
    const uint8_t mode = g[0];
    if (mode == 1) {
        if (S8(car[0x567]) != 0) return -1;
    } else if (mode == 2) {
        const int8_t in = S8(car[0x567]);
        if (in > 0 && gear < spec[566]) {
            car[0x62a] = 1;
            raw::St16(car, 0x62e, 240);
            return gear + 1;
        }
        if (in < 0 && !(gear < 2)) {
            raw::St16(car, 0x62e, 240);
            car[0x62a] = 1;
            return gear - 1;
        }
        if (raw::Ld16(car, 0x62e) != 0) return -1;
    }
    if (car[0x626] != 1) return -1;
    if (automatic != 0) {
        if (gear == 0) return -1;
        int64_t t = PhysGearForSpeed(car, spec, v) + car[0x62b];
        if (spec[566] < t) t = spec[566];
        return gear == t ? -1 : t;
    }
    if (gear == 0) return -1;
    int32_t up, down;
    if (gear == 1) {
        if (drive[2] == 1) return -1;
        up = PhysUpshiftRpm(car, spec);
        down = -20000;
    } else {
        up = gear < drive[2] ? PhysUpshiftRpm(car, spec) : 20000;
        down = PhysDownshiftRpm(car, spec, gear);
        const uint32_t throttle = Ld(car, 0x58c);
        if (FpuLt(throttle, 0x3d4ccccc)) down += 100 * g[2];
        if (FpuLt(0x3f4ccccc, Ld(car, 0x590))) down += 100 * g[3];
        if (FpuLt(0x3e800000u, throttle)) down -= 100 * g[1];
    }
    bool front = false, rear = false;
    switch (drive[0]) {
    case 0: case 4: case 5: case 6: case 7: rear = true; break;
    case 1: case 2: case 9: front = true; break;
    case 3: case 8: case 10: front = rear = true; break;
    default: break;
    }
    const int32_t rpm = static_cast<int16_t>(raw::Ld16(car, 0x5fe));
    if (rpm < down) return car[0x624] - 1;
    if (!(up < rpm)) return -1;
    for (int i = 0; i < entry[1]; ++i) {
        const int8_t side = S8(entry[60 + i]);
        if (!((front && side > 0) || (rear && side < 0))) continue;
        const uint8_t* w = car + 356 + 236 * i;
        if (FpuEq(Ld(w, 72), 0)) return -1;
        // 0x00360f80 record of the wheel's tyre slot: grip limit at +0x164.
        const uint32_t k = static_cast<uint32_t>(entry[20 + i]);
        const uint8_t slot = spec[3992 + w[137] + 24 * k];
        const uint32_t grip = Ld(spec, static_cast<int>(1040 + 492 * slot + 356));
        if (FpuLt(Ld(w, 56), Mul(grip, Ld(w, 60)))) return -1;
    }
    return car[0x624] + 1;
}

int64_t PhysGearRequest(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g) {
    if (raw::Ld16(car, 0x5be) != 0) return car[0x624] == 1 ? -1 : 1;
    uint8_t mode = 0;
    if (S8(car[0x56a]) != 1 && car[0x56b] == 0) mode = car[0x546];
    const uint8_t gear = car[0x624];
    switch (mode) {
    case 0: return PhysAutoGear(car, spec, entry, 0, g);
    case 2: return PhysAutoGear(car, spec, entry, 1, g);
    case 1: {   // 0x0036c690
        if (S8(car[0x566]) != 0) return gear != 0 ? 0 : -1;
        if (gear == 0 && FpuLt(0, Ld(car, 0x58c))) {
            const int64_t r = PhysGearForSpeed(car, spec, Ld(car, 0x640));
            return r == 0 ? 1 : r;
        }
        if (car[0x62a] != 0) {
            const uint8_t t = static_cast<uint8_t>(car[0x62a] - 1);
            car[0x62a] = t;
            if (t == 0 && S8(car[0x567]) != 0) car[0x62a] = 1;
            return -1;
        }
        return ShiftByInput(car, spec, gear, false);
    }
    case 3: case 4: case 6: {   // 0x0036c780
        if (car[0x62a] != 0) {
            const uint8_t t = static_cast<uint8_t>(car[0x62a] - 1);
            car[0x62a] = t;
            if (t == 0 && (Ld(car, 0x564) & 0xffff0000u) != 0) car[0x62a] = 1;
            return -1;
        }
        if (S8(car[0x566]) != 0) {
            if (gear == 0) return -1;
            car[0x62a] = 1;
            return 0;
        }
        return ShiftByInput(car, spec, gear, false);
    }
    case 5: {   // 0x0036c850
        if (car[0x62a] != 0) {
            const uint8_t t = static_cast<uint8_t>(car[0x62a] - 1);
            car[0x62a] = t;
            if (t == 0 && S8(car[0x567]) != 0) car[0x62a] = 1;
            return -1;
        }
        return ShiftByInput(car, spec, gear, true);
    }
    default: return -1;
    }
}

void PhysSetGear(uint8_t* car, const uint8_t* spec, int64_t g) {
    if (spec[50] == 4 && g == 0) return;
    car[0x624] = static_cast<uint8_t>(g);
}

void PhysGearChange(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g) {
    const int64_t target = PhysGearRequest(car, spec, entry, g);
    if (target == -1) return;
    if (car[0x626] != 0) {
        if (target == 0 || car[0x624] == 0) {
            car[0x626] = 2;
        } else {
            if (!DynKindIs(spec + 564, 2)) car[0x626] = 3;
            const uint8_t gear = car[0x624];
            if (gear < target) DynSetSlotByte(car, 0, 1);
            else if (target < gear) DynSetSlotByte(car, 0, static_cast<uint64_t>(-1));
        }
    }
    PhysSetGear(car, spec, target);
}

void PhysGearSelectSimple(uint8_t* car, const uint8_t* spec) {
    int64_t target = -1;
    const uint8_t gear = car[0x624];
    if (raw::Ld16(car, 0x5be) != 0) {
        if (gear != 1) target = 1;
    } else if (S8(car[0x566]) != 0) {
        if (gear != 0) target = 0;
    } else {
        const uint32_t v = Ld(car, 0x640);
        if (FpuLt(kWalk, v) || FpuLt(0, Ld(car, 0x598))) {
            if (gear == 0) target = 1;
        } else if (FpuLt(v, FpuNeg(kWalk))) {
            if (gear != 0) target = 0;
        }
    }
    if (target == -1) return;
    PhysSetGear(car, spec, target);
    if (DynKindIs1or2(spec + 564)) car[0x626] = 2;
}

void PhysClutchUpdate(uint8_t* car, const uint8_t* spec) {
    const uint8_t* drive = spec + 564;
    const uint8_t state = car[0x626];
    if (state == 0) {
        if (!FpuEq(Ld(car, 0x618), 0)) {
            const uint32_t v = Ld(car, 0x640);
            bool byRpm = true, byThrottle = false;
            if (FpuLt(0x4031c71bu, v) && car[0x624] != 0) {
                byRpm = false;
                byThrottle = true;
            } else if (FpuLt(v, 0xc031c71bu) && car[0x624] == 0) {
                byRpm = false;
                byThrottle = true;
            }
            if (byThrottle) {
                if (FpuLt(0x3e800000u, Ld(car, 0x598))) car[0x626] = 2;
            } else if (byRpm) {
                if (static_cast<int32_t>(raw::Ld16(drive, 44)) < static_cast<int16_t>(raw::Ld16(car, 0x5fe))) car[0x626] = 2;
                else St(car, 0x618, 0);
            }
        }
    } else if (state == 1) {
        if (FpuEq(Ld(car, 0x618), 0)) car[0x626] = 0;
        else if (DynKindIs1or2(drive)) St(car, 0x614, PhysGearScaledDrive(car, spec));
    }
    if (static_cast<uint8_t>(car[0x626] - 2) >= 2) return;
    uint8_t mode = 0;
    if (S8(car[0x56a]) != 1 && car[0x56b] == 0) mode = car[0x546];
    St(car, 0x610, Ld(car, 0x600));
    const uint32_t drv = PhysGearScaledDrive(car, spec);
    St(car, 0x614, drv);
    if (mode == 3 || mode == 6) return;
    if (car[0x626] != 3) return;
    St(car, 0x598, FpuLt(drv, Ld(car, 0x610)) ? 0 : kOne);
}

void PhysDrivetrainPrep(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    St(car, 0x610, 0);
    St(car, 0x614, 0);
    if (DynKindIs(spec + 564, 3)) PhysUpdateStandstillLatch(car + 260);
    else PhysClutchUpdate(car, spec);
    if (spec[582] == 4) car[0x626] = 1;
    const int n = entry[1];
    for (int i = 0; i < n; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        St(w, 120, Mul(Ld(w, 100), Ld(spec, 4112 + 4 * entry[20 + i])));
    }
    const uint32_t hand = Mul(Ld(car, 0x594), Ld(spec, 4120));
    for (int i = 0; i < n; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        if (S8(entry[60 + i]) < 0) St(w, 120, FpuAdd(Ld(w, 120), hand, nullptr));
    }
    for (int i = 0; i < n; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        uint8_t flags = FpuEq(Ld(w, 120), 0) ? 0 : 2;
        if (FpuEq(Ld(w, 72), 0)) flags |= 1;
        w[70] = flags;
    }
}

} // namespace gt4::game
