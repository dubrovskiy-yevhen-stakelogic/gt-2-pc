#include "game/physics/wheel_contact.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/math/raw.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }

constexpr uint32_t kEntries = 0x00620478u;
constexpr uint32_t kVfOnRoad = 0x0035fa48u;   // DynamicsConductor::vf48 (returns 1)
constexpr uint32_t kVfNotify = 0x003479f8u;   // DynamicsConductorSinglePlayer::vf49 (empty)
// time trial (DynamicsConductorFreeRun): vf48 0x003f5f60 returns 1; vf49 = DynamicsConductor::vf49 0x0035fa98
// (course-out rule) with vf46 0x003f5f50 = 1 (zone rule) and vf47 0x003f5f58 = 0 (off-track rule)
constexpr uint32_t kVfOnRoadFreeRun = 0x003f5f60u, kVfCourseOut = 0x0035fa98u;
constexpr uint32_t kVfZoneFreeRun = 0x003f5f50u, kVfOffTrackFreeRun = 0x003f5f58u;

uint32_t VirtualTarget(const GuestBytes& mem, uint32_t cond, uint32_t offset) {
    return mem.U32(mem.U32(cond + 0x10140u) + offset + 4);
}
uint32_t SurfaceActive(const GuestBytes& mem, const uint8_t* contact) {   // 0x003f4ea0
    return mem.U32(0x00622430u + 4u * contact[49]);
}
} // namespace

uint32_t PhysSurfaceWave(uint32_t a, uint32_t b, uint32_t k, int64_t mode) {
    const uint32_t s = Add(LibmSin(Mul(k, a)), LibmCos(Mul(k, b)));
    if (mode != 1) return s;
    const uint32_t sq = Mul(s, s);
    return FpuLt(s, 0) ? FpuNeg(sq) : sq;
}

uint32_t PhysContactSurface(const uint8_t* contact) {
    const uint32_t s = contact[49];
    if (!(contact[51] & 2)) return s;
    switch (s) {
    case 0: case 7: return 20;
    case 1: case 10: case 11: case 12: return 21;
    case 9: return 22;
    default: return s;
    }
}

bool PhysWheelContactsAccepts(const GuestBytes& mem, uint32_t car) {
    const uint8_t* c = mem.At(car, 0x10a0);
    if (mem.missing()) return false;
    const uint32_t cond = Ld(c, 4);
    const uint32_t onRoad = VirtualTarget(mem, cond, 0x180), notify = VirtualTarget(mem, cond, 0x188);
    const bool single = onRoad == kVfOnRoad && notify == kVfNotify;
    const bool freeRun = onRoad == kVfOnRoadFreeRun && notify == kVfCourseOut &&
                         VirtualTarget(mem, cond, 0x170) == kVfZoneFreeRun && VirtualTarget(mem, cond, 0x178) == kVfOffTrackFreeRun;
    const bool license = onRoad == 0x003f6930u && notify == kVfCourseOut &&
        VirtualTarget(mem, cond, 0x170) == 0x003f6908u && VirtualTarget(mem, cond, 0x178) == 0x003f6910u;
    return (single || freeRun || license) && !mem.missing();
}

bool PhysWheelContacts(const GuestBytes& mem, uint32_t car) {
    if (!PhysWheelContactsAccepts(mem, car)) return false;
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* entry = mem.At(kEntries + 84u * spec[0x30], 84);
    uint32_t active = 0, flagged = 0;
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* cp = c + 1976 + 52 * i;
        if (cp[48] != 0) continue;
        flagged += cp[51] & 1u;
        if (SurfaceActive(mem, cp) != 0) ++active;
    }
    const bool allActive = entry[1] == active;
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* cp = c + 1976 + 52 * i;
        uint8_t* w = c + 356 + 236 * i;
        if (cp[48] != 0) {
            St(w, 144, 0);
            continue;
        }
        St(w, 140, Ld(cp, 16));
        w[137] = static_cast<uint8_t>(PhysContactSurface(cp));
        w[138] = cp[50];
        w[139] = cp[51];
        const uint32_t cls = w[137];
        const uint32_t amp = mem.U32(0x006209e4u + 4u * cls);
        if (FpuEq(amp, 0)) {
            St(w, 144, 0);
            continue;
        }
        const int64_t mode = static_cast<int8_t>(mem.U8(0x00620abcu + cls));
        uint32_t g = PhysSurfaceWave(Ld(cp, 0), Ld(cp, 8), mem.U32(0x00620a44u + 4u * cls), mode);
        if (SurfaceActive(mem, cp) != 0 && !allActive) g = Mul(g, 0x3f000000u);
        if (static_cast<int8_t>(mem.U8(0x00620aa4u + w[137])) != 0) g = Mul(g, Ld(w, 64));
        St(w, 144, Mul(g, amp));
    }
    St(c, 0x5ac, Ld(c, 0x7c4));
    c[0x730] = static_cast<uint8_t>(active);
    c[0x731] = static_cast<uint8_t>(flagged);
    if (c[0x56b] == 0) {
        const uint8_t f = c[0x734];
        if ((f & 1) == 0) {
            if (active == entry[1]) {
                c[0x734] = static_cast<uint8_t>(f | 1);
                if (c[0x733] < 100) c[0x733] = static_cast<uint8_t>(c[0x733] + 1);
            }
        } else if (active == 0) {
            c[0x734] = static_cast<uint8_t>(f ^ 1);
        }
    }
    c[0x5b5] = static_cast<uint8_t>(c[0x5b5] & 0xef);
    const bool license = VirtualTarget(mem, Ld(c, 4), 0x180) == 0x003f6930u;
    if (flagged != 0 && !license) c[0x5b5] = static_cast<uint8_t>(c[0x5b5] | 0x10);
    if (VirtualTarget(mem, Ld(c, 4), 0x188) == kVfCourseOut && c[0x5b7] == 0 && c[0x56a] == 0) {
        // vf49 0x0035fa98(cond, car, flagged, active) (row session_course_out ports it as race::CourseOutRule): penalty =
        // max(flagged == wheels ? zone rule 1 : 0, active == wheels ? off-track rule 0 : 0)
        const uint32_t wheels = entry[1];
        int32_t penalty = 0;
        const bool zone = flagged == wheels;
        if (zone) penalty = 1;
        // License vf47 = !FUN_0034c998: modes 2/3 disable the off-track penalty.
        const uint8_t mode = mem.U8(Ld(c, 4) + 0xcbdd);
        const int32_t offTrack = license && mode != 2 && mode != 3 ? 1 : 0;
        if (active == wheels && penalty < offTrack) penalty = offTrack;
        if (penalty == 1) c[0x5ba] = static_cast<uint8_t>(c[0x5ba] + 1);
        else if (penalty == 2) c[0x5ba] = 0xff;
        else c[0x5ba] = 0;
        if (c[0x5ba] != 0) c[0x5b7] = zone ? 4 : 2;
    }
    return !mem.missing();
}

} // namespace gt4::game
