// Pit rules 0x0035b060 and callees (CORE.GT4 US 1.01), transliterated from the R5900 code (labels = original PCs).
#include "game/physics/pit_rules.h"

#include "ee/fpu.h"
#include "game/physics/ai_driver.h"
#include "game/physics/ai_line.h"
#include "game/physics/carsetup.h"
#include "game/physics/step_misc.h"
#include "game/race/car_setup_host.h"
#include "game/race/dynamics.h"
#include "game/race/session_events.h"
#include "game/race/session_finish.h"
#include "game/race/session_ram.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;

inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return FpuLe(a, b); }

constexpr uint32_t kHalf = 0x3f000000u;

// Virtual slot `off` of `vtable` is {s16 0, fn}.
bool VirtualIs(const GuestRam& g, uint32_t vtable, uint32_t off, uint32_t fn) {
    return g.S16(vtable + off) == 0 && g.U32(vtable + off + 4) == fn;
}

uint32_t Entry(uint32_t cond, uint32_t i) { return cond + 0x6698u + 0x10a0u * i; }   // 0x0034c190

// 0x0034c230(cond): course length.
uint32_t CourseLength(const GuestRam& g, uint32_t cond) {
    return g.U32(g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220) + 20);
}

// 0x0035acd8(car, k): pit message slot (table 0x006207e4).
void Message(const GuestRam& g, uint32_t car, uint32_t k) {
    const uint32_t v = g.U32(0x006207e4u + 8u * k), p = car + 260;
    if (v != 0 || g.U8(p + 1531) == 0) {
        g.SetU8(p + 1531, static_cast<uint8_t>(v));
        g.SetU8(p + 1530, static_cast<uint8_t>(k));
    }
}

// Calls of the session layer that 0x00343d78 makes (bound to the native car state machine, as 0x00359008 does).
struct PitExternals : gt4::game::race::SessionExternals {
    explicit PitExternals(const GuestRam& g) : g_(g) {}
    const GuestRam& g_;
    void CarStateRetire(uint32_t e) override { (void)physics::CarStateRetire(g_, e); }
    void CarStateMode2(uint32_t e) override { (void)physics::CarStateStop(g_, e); }
    void CarStateFinish(uint32_t e) override { (void)physics::CarStateFinish(g_, e); }
    void CarStateDefault(uint32_t e) override { (void)physics::CarStateDefault(g_, e); }
    void CarControlReset(uint32_t) override {}   // 0x004673d0: jr ra
    void CarControlSelect(uint32_t e, uint32_t v) override { gt4::game::setup::AiGridSkill(g_, e + 0x14, v); }
    void CarStartLine(uint32_t e) override { (void)physics::CarStartLine(g_, e); }
    // EventListLock / Unlock: only reached when the list is full, which PhysPitRulesAccepts excludes.
};

gt4::game::race::GuestRam SessionView(const GuestRam& g) { return gt4::game::race::GuestRam{g.ram, 0}; }

// 0x0035e000(race, entry, info): RaceDisplayInformationEvent {entry, vtable 0x0067e6b8, info} pushed with vf01
// 0x003a3808 (type 20) and vf02 0x003a3810 (payload from the caller's a1 = race: (race & ~0xff) | (info & 15) << 4 |
// clamp(entry, 0, 15)), mode 2, unless the entry has +0x736 or race +0xdc (replay) is set.
void InformationEvent(const GuestRam& g, uint32_t race, uint32_t entry, uint32_t info) {
    const uint32_t ent = Entry(g.U32(g.U32(race + 0x84) + 0x70), entry);
    if (g.U8(ent + 0x736) != 0 || g.U32(race + 0xdc) != 0) return;
    const int32_t e = static_cast<int32_t>(entry);
    const uint32_t id = e < 0 ? 0u : e > 15 ? 15u : static_cast<uint32_t>(e);
    uint32_t payload = (race & 0xfffffff0u) | (id & 0xfu);
    payload = (payload & 0xffffff0fu) | ((info & 0xfu) << 4);
    PitExternals ext(g);
    gt4::game::race::PushEvent(SessionView(g), race + gt4::game::race::kEventListOffset, 20, payload, 2, ext);
}

// 0x00343b50(car): lap number for the pit history (conductor vf +0x128 = 0x003577f0 is called, result unused).
uint32_t LapNumber(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    const int32_t lap = g.S16(p + 1196);
    if (lap <= 0) return 1;
    return g.U8(p + 1202) != 0 ? static_cast<uint32_t>(lap - 1) : static_cast<uint32_t>(lap);
}

// 0x0035adf0(cond, i): pit-out information event 6 unless the car kind (+0x56a) is 1 or 2.
void PitOutEvent(const GuestRam& g, uint32_t cond, uint32_t i) {
    const int32_t kind = static_cast<int8_t>(g.U8(Entry(cond, i) + 0x56a));
    if (static_cast<uint32_t>(kind - 1) < 2) return;
    InformationEvent(g, g.U32(cond), i, 6);
}
} // namespace

uint32_t PitLineDistance(const GuestRam& g, uint32_t cond, int32_t index) {
    const uint32_t set = cond + 0xda50u;
    if (g.S16(set + 12) == 0) return 0;
    const AiLineDesc d = AiLineDescribe(g, set, 4);
    const int32_t i = index + (index < 0 ? static_cast<int32_t>(d.count) : 0);
    return g.U32(AiLinePoint(d, i) + 20);
}

uint32_t PitBoxDistance(const GuestRam& g, uint32_t cond, int32_t index) {
    const uint32_t set = cond + 0xda50u;
    if (g.S16(set + 12) == 0) return 0;
    return g.U32(AiLinePoint(AiLineDescribe(g, set, 4), index) + 20);
}

uint32_t PitBoxHeading(const GuestRam& g, uint32_t cond, int32_t index) {
    const uint32_t set = cond + 0xda50u;
    if (g.S16(set + 12) == 0) return 0;
    return g.U32(AiLinePoint(AiLineDescribe(g, set, 4), index) + 36);
}

uint32_t PitWorkFlags(const GuestRam& g, uint32_t car) {
    const uint32_t cond = g.U32(car + 4), p = car + 260;
    if (g.U8(cond + 0xcbe0u) != 1) return 0;
    if (g.U8(p + 1582) != 0) return 0;
    if (CarLapState(g, car) == 1) return 0;
    if (g.U8(g.U32(car + 16) + 50) == 4) return 0;
    uint32_t s0 = Lt(0, g.U32(car + 0x5d0)) ? 12u : 4u;   // 0x00354e38: fuel capacity > 0
    // conductor vf +0x198 = 0x0035af10 returns 0 (accepted): no bit 2
    if (static_cast<int8_t>(g.U8(p + 1126)) != 2) {
        const uint32_t race = g.U32(g.U32(car) + 0x84);
        if (g.U32(race + 0xe408u) != 0) {   // race vf +0x120 = 0x0038b980
            if ((s0 & 0xc) == 0) return s0;
            return (s0 | 1u) & 0xffffu;
        }
    }
    if (s0 & 4) s0 = (s0 | 0xc0u) & 0xfffbu;
    if (s0 & 8) s0 = (s0 | 0x100u) & 0xfff7u;
    return s0;
}

void PitCountUp(const GuestRam& g, uint32_t cond, uint32_t i) {
    InformationEvent(g, g.U32(cond), i, 1);
    const uint32_t count = cond + 0xd9e4u + 2u * i;
    g.SetU16(count, static_cast<uint16_t>(g.U16(count) + 1));
    const uint32_t laps = cond + 0xd9f0u + 8u * i, tyres = cond + 0xda20u + 8u * i;
    for (uint32_t k = 3; k > 0; --k) {
        const uint16_t h = g.U16(laps + 2 * (k - 1));
        const uint8_t b0 = g.U8(tyres + 2 * (k - 1)), b1 = g.U8(tyres + 2 * (k - 1) + 1);
        g.SetU16(laps + 2 * k, h);
        g.SetU8(tyres + 2 * k, b0);
        g.SetU8(tyres + 2 * k + 1, b1);
    }
    g.SetU16(laps, static_cast<uint16_t>(LapNumber(g, Entry(cond, i))));
    g.SetU8(tyres, 0xff);
    g.SetU8(tyres + 1, 0xff);
}

void PitRefuel(const GuestRam& g, uint32_t car, uint32_t f12) {
    const uint32_t p = car + 260;
    if (!(g.U16(p + 1208) & 0x100)) return;
    if (FpuEq(f12, 0)) f12 = Mul(FpuCvtSW(g.U8(0x00620e25u)), 0x3dccccccu);
    const uint32_t cap = g.U32(p + 1228);
    const uint32_t fuel = Add(g.U32(car + 1492), Mul(f12, g.U32(car + 1356)));
    g.SetU32(car + 1492, fuel);
    if (!Le(cap, fuel)) return;
    g.SetU32(car + 1492, cap);
    const uint16_t flags = static_cast<uint16_t>(g.U16(p + 1208) ^ 0x100);
    g.SetU16(p + 1208, flags);
    if ((flags & 0xc0) == 0) g.SetU16(p + 1210, 90);
}

bool StartDelayEndAccepts(const GuestRam& g, uint32_t cond) {
    const uint32_t list = g.U32(cond) + gt4::game::race::kEventListOffset;
    return static_cast<int32_t>(g.U32(list + 0x824)) < 0x100;
}

void StartDelayEnd(const GuestRam& g, uint32_t cond, uint32_t car, uint32_t counter) {
    g.SetU32(counter, 0);
    PitExternals ext(g);
    gt4::game::race::PushTyped(SessionView(g), g.U32(cond), 4, g.U8(car + 0x544), 0, ext);
}

bool PhysPitRulesAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t cond = g.U32(car + 4);
    if (g.U16(cond + 0xda5cu) == 0) return true;   // 0x0034c750: no pit rules on this course
    const uint32_t cvt = g.U32(cond + 0x10140u);
    // vf +0x128: SinglePlayer 0x003577f0 or FreeRun 0x003f56f8 (0 laps, time trial); both handled by CarLapState
    if ((!VirtualIs(g, cvt, 0x128, 0x003577f0u) && !VirtualIs(g, cvt, 0x128, 0x003f56f8u) &&
         !VirtualIs(g, cvt, 0x128, 0x003f60d0u)) ||
        !VirtualIs(g, cvt, 0x198, 0x0035af10u)) return false;
    const uint32_t race = g.U32(g.U32(car) + 0x84);
    if (!VirtualIs(g, g.U32(race + 100), 0x120, 0x0038b980u)) return false;
    // 0x0035e000 pushes into the event list of *(cond) (the race object of the conductor)
    const uint32_t list = g.U32(cond) + gt4::game::race::kEventListOffset;
    return static_cast<int32_t>(g.U32(list + 0x824)) < 0x100;
}

bool PhysPitRules(const GuestRam& g, uint32_t car, uint32_t f12, uint32_t f13) {
    if (!PhysPitRulesAccepts(g, car)) return false;
    const uint32_t p = car + 260, cond = g.U32(car + 4);
    g.SetU8(p + 1475, 0);
    if (g.U16(cond + 0xda5cu) == 0) return true;
    const uint32_t f22 = CourseLength(g, cond);
    const uint32_t half = Mul(f22, kHalf);
    uint32_t f21 = f12, f23 = f13;
    if (Lt(f21, half)) f21 = Add(f21, f22);
    if (Lt(f23, half)) f23 = Add(f23, f22);
    const auto line = [&](int32_t i) { return PitLineDistance(g, cond, i); };
    const uint32_t idx = g.U8(p + 1088);

    bool main = false;
    if (g.U16(p + 1210) != 0) {
        Message(g, car, 11);
        main = g.U16(p + 1210) != 0;
    }
    if (!main) {
        const uint8_t v1 = g.U8(p + 1201);
        if ((v1 & 1) == 0) {
            main = true;
        } else {
            // 0x0035b11c: line jump
            if (static_cast<uint32_t>(g.U8(p + 1126)) - 1u < 2u) return true;
            if (g.U8(p + 1127) != 0) return true;
            if (!(v1 & 0x10)) return true;
            if (!Lt(line(3), f21)) return true;
            if (!Lt(f21, line(-2))) return true;
            const uint32_t v = g.U32(p + 1340);
            if (Lt(0x4131c71bu, v)) g.SetU8(p + 1475, 2);          // 11.11111 m/s
            else if (Lt(0x4031c71bu, v)) g.SetU8(p + 1475, 1);     // 2.7777774 m/s
            const uint32_t back = line(-3);
            if (Lt(back, f23) && Le(f21, back)) {
                CarPitBox(g, car);
                Message(g, car, 12);
                return true;
            }
            const uint32_t lim = 0x3fb1c71bu, nlim = 0xbfb1c71bu;   // +-1.3888887 m/s
            const uint32_t vx = g.U32(p + 1340), vz = g.U32(p + 1344);
            const bool moving = Lt(lim, vx) || Lt(vx, nlim) || Lt(lim, vz) || Lt(vz, nlim);
            if (!moving) return true;
            const uint32_t pit = cond + idx * 0x4f0u + 0xda78u;   // 0x0045cc08
            if (g.U32(pit + 0x43c) != 0 || g.U32(pit + 0x440) != 0) return true;
            Message(g, car, 2);
            return true;
        }
    }

    // 0x0035b2d0
    const uint16_t s5 = g.U16(p + 1208);
    uint32_t s3 = CarLapState(g, car);
    if (s3 == 2) s3 = 0;
    const uint8_t state = g.U8(p + 1127);
    if (state == 2) {   // 0x0035b320: pit entry
        const uint32_t f0 = line(1);
        if (Le(f0, f21) && Lt(f0, f22) && !(g.U8(p + 1201) & 0x10)) {
            CarStartLine(g, car);
            Message(g, car, 0);
            g.SetU16(p + 1208, 0);
            const uint8_t flags = g.U8(p + 1201), v1 = g.U8(p + 1582);
            g.SetU8(p + 1201, static_cast<uint8_t>(flags & 0xf7));
            if (v1 == 2) g.SetU8(p + 1582, 1);
            return true;
        }
        if (Lt(f23, f0) && Le(f0, f21)) {
            PitCountUp(g, cond, idx);
            g.SetU16(p + 1208, static_cast<uint16_t>(PitWorkFlags(g, car)));
        }
        const uint32_t box = Sub(PitBoxDistance(g, cond, static_cast<int8_t>(g.U8(p + 1207))), 0x41c80000u);   // - 25
        if (Lt(f23, box) && Le(box, f21)) {
            if (s3 != 0) {
                CarPitBox(g, car);
                Message(g, car, 8);
                return true;
            }
            if (s5 != 0) {
                if (Le(0x41de38e2u, g.U32(p + 1340))) {   // 27.777775 m/s (100 km/h)
                    CarPitBox(g, car);
                    Message(g, car, 7);
                    return true;
                }
                CarPitLane(g, car);
                return true;
            }
            CarPitBox(g, car);
            Message(g, car, 9);
            return true;
        }
        if (!Le(line(2), f21)) return true;
        Message(g, car, 10);
        return true;
    }
    if (state == 3) {   // 0x0035b570: in the lane / box
        const uint16_t timer = g.U16(p + 1210);
        if (timer == 0) {
            const uint32_t f1 = PitBoxDistance(g, cond, static_cast<int8_t>(g.U8(p + 1207)));
            if (s5 != 0 && Lt(f23, f1) && Le(f1, f21)) {
                gt4::game::carparams::RaceCarReset(gt4::game::carparams::Guest{g.ram}, car);   // 0x00363560
                g.SetU16(p + 1210, 721);
                if (static_cast<int8_t>(g.U8(p + 1126)) == 1 && g.S16(p + 1612) != -1) g.SetU16(p + 1612, 300);
                else g.SetU16(p + 1612, 0);
            } else if (Le(Add(f1, kHalf), f21)) {
                CarPitBox(g, car);
            }
        } else if (timer == 720) {
            g.SetU16(p + 1612, 0);
            const uint32_t yaw = PitBoxHeading(g, cond, static_cast<int8_t>(g.U8(p + 1207)));
            g.SetU32(p + 1392, yaw);
            gt4::game::DynEulerToRows(g.At(p + 12), g.At(p + 24), g.At(p + 36), g.U32(p + 1384), g.U32(p + 1388), yaw);
            Message(g, car, 11);
        } else if (timer == 1) {
            const uint8_t flags = g.U8(p + 1201);
            g.SetU16(p + 1208, 0);
            g.SetU8(p + 1201, static_cast<uint8_t>(flags & 0xfb));
        }
        // 0x0035b678
        const uint16_t work = g.U16(p + 1208);
        if (!(work & 0x100)) return true;
        const uint16_t t = g.U16(p + 1210);
        if (t == 645) {
            g.SetU16(p + 1208, static_cast<uint16_t>(work | 0x20));
            return true;
        }
        if (static_cast<uint16_t>(t - 1) < 554) PitRefuel(g, car, 0);
        return true;
    }
    if (state == 4) {   // 0x0035b6f0: leaving the box
        {
            const uint32_t f0 = line(1);
            if (Le(f0, f21) && Lt(f21, f22) && !(g.U8(p + 1201) & 0x10)) {
                CarStartLine(g, car);
                Message(g, car, 0);
                if (g.U8(p + 1582) == 2) g.SetU8(p + 1582, 1);
            }
        }
        uint32_t f20, f1;
        if (static_cast<int8_t>(g.U8(p + 1126)) != 0 || g.U8(p + 1202) != 0) {
            f20 = line(-1);
            f1 = line(-2);
        } else {
            f20 = line(-2);
            f1 = line(-3);
        }
        if (Le(Add(f22, Mul(f22, kHalf)), f20)) f20 = Sub(f20, f22);
        if (Lt(f23, f20) && Le(f20, f21)) {
            if (g.U8(p + 1202) == 0) {
                CarStartLine(g, car);
                if (s3 == 0) PitOutEvent(g, cond, idx);
            } else {
                PitExternals ext(g);
                gt4::game::race::FinishCar(SessionView(g), car, 3, ext);   // 0x00343d78
            }
            const uint8_t flags = g.U8(p + 1201), v1 = g.U8(p + 1582);
            g.SetU8(p + 1201, static_cast<uint8_t>(flags & 0xf7));
            if (v1 == 2) g.SetU8(p + 1582, 0);
            return true;
        }
        if (Le(f1, f21)) {
            if (s3 != 0) return true;
            const int8_t kind = static_cast<int8_t>(g.U8(p + 1126));
            if (kind != 0 && kind != 3) return true;
            Message(g, car, g.U8(p + 1121) != 0 ? 5u : 4u);
            return true;
        }
        if (g.U8(p + 1202) != 0) return true;
        Message(g, car, 10);
        return true;
    }

    // 0x0035b910: racing (0, 1) and the end states (5..)
    uint8_t v1;
    bool tail = static_cast<int8_t>(g.U8(p + 1126)) != 0 || state == 1;
    if (!tail) {
        if (g.U8(p + 1582) != 0) {
            const uint32_t f0 = line(0);
            if (Lt(f23, f0) && Le(f0, f21)) {
                CarPitEnter(g, car);
                if (g.U8(p + 1582) == 0 && Lt(0, g.U32(p + 1340))) PitCountUp(g, cond, idx);
                g.SetU16(p + 1208, static_cast<uint16_t>(PitWorkFlags(g, car)));
                if (g.U8(p + 1582) != 0) g.SetU8(p + 1582, 2);
                return true;
            }
        }
        // 0x0035b9a8
        if (!(g.U8(p + 1201) & 0x10)) return true;
        const uint32_t f0 = line(1);
        if (Lt(f23, f0) && Le(f0, f21)) {
            if (Lt(g.U32(p + 1340), 0)) {
                CarPitBox(g, car);
            } else {
                CarPitEnter(g, car);
                PitCountUp(g, cond, idx);
                g.SetU16(p + 1208, static_cast<uint16_t>(PitWorkFlags(g, car)));
            }
            if (g.U8(p + 1582) != 0) g.SetU8(p + 1582, 2);
            return true;
        }
        const uint32_t f2 = line(2);
        if (!(Lt(f23, f2) && Le(f2, f21))) return true;
        CarPitBox(g, car);
        g.SetU16(p + 1208, 0);
        Message(g, car, 9);
        return true;
    }
    // 0x0035baa0
    v1 = g.U8(p + 1201);
    if (v1 & 0x10) {
        const uint32_t pit = cond + 0x4f0u * idx + 0xda78u;   // 0x0045cc30: word +0x43c
        if (g.U32(pit + 0x43c) != 0 && Lt(f21, f22)) {
            CarPitEnter(g, car);
            g.SetU8(car + 20 + 0x1b, 2);   // 0x00463e80(car + 20)
            return true;
        }
        v1 = g.U8(p + 1201);
    }
    if (!(v1 & 8)) return true;
    if (s3 != 0) return true;
    const uint32_t f0 = line(0);
    if (!Lt(f23, f0)) return true;
    if (!Le(f0, f21)) return true;
    CarPitEnter(g, car);
    return true;
}

} // namespace gt4::game::physics
