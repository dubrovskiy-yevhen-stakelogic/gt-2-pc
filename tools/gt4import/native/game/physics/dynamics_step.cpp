#include "game/physics/dynamics_step.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "ee/fpu.h"
#include "game/course/progress.h"
#include "game/course/runway.h"
#include "game/guest/bytes.h"
#include "game/physics/active_aero.h"
#include "game/physics/spec_pulse.h"
#include "game/physics/ai_driver.h"
#include "game/physics/ai_line.h"
#include "game/physics/car_driver.h"
#include "game/physics/car_input.h"
#include "game/physics/car_pairs.h"
#include "game/physics/car_update.h"
#include "game/physics/collision_solver.h"
#include "game/physics/drivetrain_step.h"
#include "game/physics/pit_rules.h"
#include "game/physics/pit_rebuild.h"
#include "game/physics/race_gaps.h"
#include "game/physics/solver.h"
#include "game/physics/steering.h"
#include "game/physics/step_misc.h"
#include "game/physics/surface_effects.h"
#include "game/physics/throttle_limits.h"
#include "game/physics/tyre_state.h"
#include "game/physics/wheel_contact.h"
#include "game/physics/wheel_probe.h"
#include "game/race/car_setup_host.h"
#include "game/race/replay_bindings.h"
#include "game/race/session_freerun.h"
#include "game/race/session_host.h"
#include "game/race/license_judge.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
thread_local const char* gStepRefusal = "";
bool Refuse(const char* where) { gStepRefusal = where; return false; }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
constexpr uint32_t kOne = 0x3f800000u;

uint32_t Car(uint32_t cond, uint32_t i) { return cond + 26264u + 0x10a0u * i; }   // 0x0034c190
uint32_t Count(const GuestRam& g, uint32_t cond) { return g.U32(cond + 0xf8a0u); }
uint32_t Entry(const GuestRam& g, uint32_t spec) { return 0x00620478u + 84u * g.U8(spec + 48); }   // 0x00359510
int8_t S8(const GuestRam& g, uint32_t a) { return static_cast<int8_t>(g.U8(a)); }
// 0x0034c230(cond): course length (0x00395400 on cond +0xcbd8).
uint32_t CourseLength(const GuestRam& g, uint32_t cond) {
    return g.U32(g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220) + 20);
}
// 0x0034c780(cond, 1) -> 0x0046bdc0(cond +0xda50, 1): distance (+20) of point 1 of line 4, 0 without lines.
uint32_t LineValue(const GuestRam& g, uint32_t lineSet) {
    if (g.S16(lineSet + 12) == 0) return 0;
    const AiLineDesc d = AiLineDescribe(g, lineSet, 4);
    return g.U32(AiLinePoint(d, 1) + 20);
}
// Interpolated pair cur * t' + prev * (1 - t'), t' = t + car +1364 (0x003447c8 family).
uint32_t Lerp(const GuestRam& g, uint32_t car, uint32_t cur, uint32_t prev, uint32_t t) {
    const uint32_t tt = Add(t, g.U32(car + 1364));
    return Add(Mul(g.U32(car + cur), tt), Mul(g.U32(car + prev), Sub(kOne, tt)));
}

uint8_t* RamResolve(const void* ctx, uint32_t a, uint32_t length) {
    const GuestRam& g = *static_cast<const GuestRam*>(ctx);
    if ((a >> 28) == 7) return (a & 0x3fffu) + length <= 0x4000u ? g.spr + (a & 0x3fffu) : nullptr;
    const uint32_t p = a & 0x1fffffffu;
    return p < 0x02000000u && length <= 0x02000000u - p ? g.ram + p : nullptr;
}

// 0x00386950 selector 0x0035a458 -> 0x0035a080: 1 for spec entry kind 1 or spec +50 == 6 (0x004013e8 path).
bool AltController(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16);
    return g.U8(Entry(g, spec)) == 1 || g.U8(spec + 50) == 6;
}

// 0x00386c70(obj, car): number of controller objects to run (0 / 1 / 2); false = the car geometry data is unknown.
bool ControllerCount(const GuestRam& g, const GuestBytes& mem, uint32_t car, uint32_t* count) {
    bool known = true;
    const uint32_t geo = CarGeometryDataOf(mem, car, &known);
    if (!known || mem.missing()) return false;
    if (geo == 0 || (g.U16(geo) & 2) != 0) { *count = 0; return true; }
    const uint32_t cond = g.U32(car + 4);
    if (cond != 0 && static_cast<int32_t>(Count(g, cond)) >= 3) { *count = 1; return true; }
    // fewer than 3 cars (or no conductor): CarGeometry vf01 0x0038dcd8 through the object 0x0038dc30 selected:
    // kind 10 -> SpecialCarGeometry (vtable 0x0067dae0) vf01 0x0038c840 = 1; otherwise NormalCarGeometry
    // (vtable 0x0067d950) vf01 0x0038d0d8: geo[2] == 0 -> 0, geo[3] == 0 -> 1, geo[3] == 1 -> 2, else 0.
    const uint8_t kind = g.U8(geo + 2), sub = g.U8(geo + 3);
    if (kind == 10) *count = 1;
    else if (kind == 0) *count = 0;
    else *count = sub == 0 ? 1u : sub == 1 ? 2u : 0u;
    return true;
}

// 0x0035acd8(car, k): pit message slot.
void PitMessage(const GuestRam& g, uint32_t car, uint32_t k) {
    const uint32_t v = g.U32(0x006207e4u + 8u * k), p = car + 260;
    if (v != 0 || g.U8(p + 1531) == 0) {
        g.SetU8(p + 1531, static_cast<uint8_t>(v));
        g.SetU8(p + 1530, static_cast<uint8_t>(k));
    }
}

// 0x00358608 through the session natives. The car state machine is bound to its natives (ai_driver.h, rows syn_car_*;
// entry = car dynamics object); 0x004673d0 is empty in US 1.01; 0x00467148 = AiGridSkill (row cap_setup_ai_grid_skill).
// Other externals are not bound (a call reaching one is rolled back and refused).
// Time trial (DynamicsConductorFreeRun 0x00685890, session_freerun.h): the handlers of the progress evaluation and the
// ghost; the ghost catch-up step 0x0034db30(cond, 1) runs this step natively with the nested call's stack pointer.
struct StepContext {
    uint32_t sp = 0;        // entry sp of the running step
    DynVu0* vu = nullptr;
    int depth = 0;
};
thread_local StepContext gStep;

struct ProgressExternals : gt4::game::race::SessionHostExternals, gt4::game::race::FreeRunExternals {
    explicit ProgressExternals(const GuestRam& g, uint32_t sp = 0) : g_(g), sp_(sp) {}
    const GuestRam& g_;
    uint32_t sp_;   // sp of the handler (vf20 / vf21) whose ghost start may run the catch-up step
    bool hit = false;
    const char* why = nullptr;
    void CarStateRetire(uint32_t e) override { (void)physics::CarStateRetire(g_, e); }
    void CarStateMode2(uint32_t e) override { (void)physics::CarStateStop(g_, e); }
    void CarStateFinish(uint32_t e) override { (void)physics::CarStateFinish(g_, e); }
    void CarStateDefault(uint32_t e) override { (void)physics::CarStateDefault(g_, e); }
    void CarControlReset(uint32_t) override {}   // 0x004673d0: jr ra
    void CarControlSelect(uint32_t e, uint32_t v) override { gt4::game::setup::AiGridSkill(g_, e + 0x14, v); }
    void CarStartLine(uint32_t e) override { (void)physics::CarStartLine(g_, e); }
    void EventListLock() override { hit = true; }
    void EventListUnlock() override { hit = true; }
    void CarStateFinishRace(uint32_t e) override { (void)physics::CarStateFinish(g_, e); }
    void Unsupported(const char* what) override {
        hit = true;
        whyText = what;
        why = whyText.c_str();
    }
    std::string whyText;
    gt4::game::race::ReplayBindings replay_{g_.ram};
    gt4::game::race::ReplayExternals& Replay() override { return replay_; }
    bool GhostCatchUpStep(uint32_t cond) override;
    void GhostSnapshot(uint32_t cond, uint32_t rec, uint32_t idx) override {
        gt4::game::race::GhostSnapshot(gt4::game::race::GuestRam{g_.ram, 0}, cond, rec, idx);
    }
    // sp_ = entry sp of the handler (the progress evaluation 0x00358608 calls it); 0x003f59f8 / 0x003f5b80 take 80 / 112
    // bytes, then 0x003f58b0 (64) calls the step.
    void FreeRunFirstCrossing(int32_t entry, int32_t time, int32_t rest, uint32_t frac) override {
        handlerSp_ = sp_ - 80;
        if (!gt4::game::race::FreeRunFirstCrossing(gt4::game::race::GuestRam{g_.ram, 0}, cond_, entry, time, rest, frac, *this))
            hit = true;
    }
    void FreeRunLap(int32_t entry, int32_t lap, int32_t sum, int32_t time, int32_t delta, int32_t rest, uint32_t frac) override {
        handlerSp_ = sp_ - 112;
        if (!gt4::game::race::FreeRunLap(gt4::game::race::GuestRam{g_.ram, 0}, cond_, entry, lap, sum, time, delta, rest, frac, *this))
            hit = true;
    }
    uint32_t cond_ = 0, handlerSp_ = 0;
};
} // namespace

// ---- small callees ----

bool StepCountdownAccepts(const GuestRam& g, uint32_t cond) { return g.U16(cond + 0xcbf4u) != 1; }
void StepCountdown(const GuestRam& g, uint32_t cond) {
    const uint16_t h = g.U16(cond + 0xcbf4u);
    if (h != 0) g.SetU16(cond + 0xcbf4u, static_cast<uint16_t>(h - 1));
}

uint32_t StepReplayActive(const GuestRam& g, uint32_t cond) {
    return static_cast<int32_t>(g.U32(g.U32(cond) + 188)) > 0 ? 1u : 0u;
}

bool PhysStepFramePrepare(const GuestRam& g, uint32_t cond) {
    const uint32_t n = Count(g, cond), mode = g.U8(cond + 0xcbdcu);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t c = Car(cond, i);
        if ((mode != 2 && g.U8(c + 1349) == 0) || S8(g, c + 1386) == 2) continue;
        uint16_t flags = g.U16(c + 1468);
        if (flags & 1u) flags = static_cast<uint16_t>((flags ^ 1u) | 0x10u); // 0x0035bc70
        g.SetU16(c + 1468, static_cast<uint16_t>(flags & ~0x20u));           // 0x0035be10
    }
    if (mode == 0) return true;
    bool advance = false;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t c = Car(cond, i), dt = g.U32(cond + 0xcbf8u);
        uint32_t fraction = Sub(g.U32(c + 1364), dt);
        if (Lt(fraction, Mul(FpuNeg(dt), 0x3f000000u))) {
            fraction = Sub(kOne, dt);
            advance = true;
        }
        g.SetU32(c + 1364, fraction);
    }
    return advance;
}

void PhysClearCounter1544(const GuestRam& g, uint32_t car) {
    if (S8(g, car + 260 + 1548) != 2) g.SetU32(car + 260 + 1544, 0);
}

void PhysClearFlag1933(const GuestRam& g, uint32_t car) {
    if (g.U8(g.U32(car + 16) + 564) == 7) g.SetU8(car + 1933, 0);
}

bool PhysSpecType1Absent(const GuestRam& g, uint32_t car) { return g.U8(g.U32(car + 16) + 50) != 1; }

uint32_t DynOrderEntry(const GuestRam& g, uint32_t cond, uint32_t i) { return g.U32(cond + 0xf8a4u + 4 * i); }

bool RaceStartIdle(const GuestRam& g, uint32_t cond) { return g.U32(g.U32(cond) + 196) == 0; }

bool ShellQueryAccepts(const GuestRam& g, uint32_t shell) {
    const uint32_t a = g.U32(shell + 132);
    return a == 0 || g.U32(g.U32(a + 100) + 664 + 4) == 0x00389df8u;
}

bool PhysSpec4215Absent(const GuestRam& g, uint32_t car) { return g.U8(g.U32(car + 16) + 4215) == 0; }

void PhysHighSpeedFlag(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    const bool on = Lt(0x3f666666u, g.U32(p + 1172)) && g.U8(p + 1318) == 11;
    g.SetU8(car + 1732, on ? 1 : 0);
}

void PhysTyreTemp(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16), e = Entry(g, spec), dt = g.U32(car + 1356);   // f24 = car +0x54c
    if (g.U8(spec + 50) == 4) return;
    const uint32_t t = g.U32(car + 4) + 4;   // s0: tyre parameter block of the conductor (cond +4)
    if (g.U8(t + 0x69) != 0) {   // 0x00367d30: temperature model
        for (uint32_t i = 0; i < g.U8(e + 1); ++i) {
            const uint32_t w = car + 356 + 236 * i, k = g.U8(e + 20 + i);
            const bool heat = g.U8(w + 137) == 0;
            uint32_t f1 = Mul(g.U32(w + 112), g.U32(t + 52));
            const uint32_t f2 = Mul(g.U32(w + 116), g.U32(t + 56));
            uint32_t f0 = Mul(g.U32(w + 104), g.U32(t + 60));
            f1 = Add(f1, f2);
            const uint32_t f3 = Div(g.U32(t + 76), g.U32(spec + 4 + 720 + 4 * k));
            f0 = Mul(f0, f0);
            f1 = Mul(f1, f1);
            uint32_t f7 = Mul(FpuSqrt(Add(f0, f1), nullptr), f3);
            if (heat) f7 = Add(f7, Mul(g.U32(w + 180), g.U32(t + 64)));
            const uint32_t f6 = g.U32(w + 168), f4 = g.U32(t + 72), lo = g.U32(t + 80);
            uint32_t r = Sub(g.U32(t + 68), f4);
            r = Mul(r, Sub(f6, lo));
            r = Div(r, Sub(g.U32(t + 96), lo));
            r = Add(r, f4);
            f7 = Sub(f7, r);
            uint32_t v = Mul(f7, dt);
            v = Mul(v, g.U32(t + 48));
            v = Add(f6, v);
            g.SetU32(w + 168, v);
            if (Lt(v, g.U32(t + 80))) g.SetU32(w + 168, g.U32(t + 80));
            else if (Lt(g.U32(t + 96), v)) g.SetU32(w + 168, g.U32(t + 96));
        }
    }
    if (g.U8(t + 0x68) == 0) return;   // 0x00367d20: wear model
    for (uint32_t i = 0; i < g.U8(e + 1); ++i) g.SetU8(car + 532 + 236 * i, 0);
    if ((g.U8(car + 260 + 1201) & 0x10) != 0) return;
    for (uint32_t i = 0; i < g.U8(e + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i, k = g.U8(e + 20 + i), sel = g.U8(w + 137);
        if (sel == 1) continue;
        uint32_t load = g.U32(w + 72);
        if (FpuEq(load, 0)) continue;
        load = Add(g.U32(spec + 4232 + 4 * k), Mul(load, g.U32(spec + 4240 + 4 * k)));
        if (Lt(load, 0)) load = 0;
        // 0x00360f80(spec, i, sel): wheel record spec + 1040 + 492 * spec[3992 + sel + 24 k]
        const uint32_t rec = spec + 1040 + 492 * g.U8(spec + 3992 + sel + 24 * k);
        uint32_t f3 = g.U32(w + 180), f0 = g.U32(t + 40);
        if (Lt(0, f0)) {
            if ((g.U8(w + 70) & 0xc) != 0) {
                const uint32_t f1 = g.U32(w + 56), f2 = g.U32(t + 44);
                if (FpuLe(f1, f2)) f3 = Mul(f3, Add(f0, kOne));
                else if (Lt(f1, 0)) f3 = Mul(f3, Div(Mul(Add(f0, kOne), f1), f2));
            }
        }
        f0 = g.U32(t + 36);
        if (Lt(f0, f3)) f3 = f0;
        f3 = Mul(f3, g.U32(rec + 4));
        const uint32_t f1 = Mul(Mul(f3, load), dt);
        f3 = Mul(f3, 0x437f0000u);   // 255
        g.SetU32(w + 172, Add(g.U32(w + 172), f1));
        if (Lt(0x437f0000u, f3)) f3 = 0x437f0000u;
        g.SetU8(w + 176, static_cast<uint8_t>(FpuCvtWS(f3)));
    }
}

bool CondVirtualIs(const GuestRam& g, uint32_t cond, uint32_t off, uint32_t target) {
    const uint32_t vt = g.U32(cond + 0x10140u);
    return g.U32(vt + off + 4) == target && g.S16(vt + off) == 0;
}

bool PhysPenaltyFlagsAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, cond = g.U32(car + 4);
    if (CondVirtualIs(g, cond, 384, 0x003f6930u)) return true; // license: vf48 returns 0
    // FreeRun (time trial): vf384 0x003f5f60 returns 1, vf296 0x003f56f8 returns 0 laps, vf352 0x003f5f40 returns 0
    if (!CondVirtualIs(g, cond, 384, 0x0035fa48u) && !CondVirtualIs(g, cond, 384, 0x003f5f60u)) return false;   // returns 1
    if ((g.U8(p + 1201) & 8) != 0 || g.U8(p + 1202) != 0) return true;
    if (!CondVirtualIs(g, cond, 296, 0x003577f0u) && !CondVirtualIs(g, cond, 296, 0x003f56f8u)) return false;   // CarLapState
    if (CarLapState(g, car) != 0) return true;
    if (S8(g, car + 1386) == 0 && !CondVirtualIs(g, cond, 352, 0x003479f0u) && !CondVirtualIs(g, cond, 352, 0x003f5f40u))
        return false;   // returns 0
    return true;
}

void PhysPenaltyFlags(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, cond = g.U32(car + 4);
    g.SetU8(p + 1474, 0);
    if (CondVirtualIs(g, cond, 384, 0x003f6930u)) return;
    if ((g.U8(p + 1201) & 8) != 0 || g.U8(p + 1202) != 0 || CarLapState(g, car) != 0) return;
    bool s3 = false;
    if (Lt(0, g.U32(car + 1488)) && Lt(0x43fa0000u, g.U32(p + 1224))) {   // 0x00354e38, 500
        const uint32_t f21 = LineValue(g, cond + 0xda50u);
        if (Lt(g.U32(p + 1188), f21)) {
            const uint32_t len = CourseLength(g, cond);
            uint32_t f20 = Sub(f21, g.U32(p + 1188));
            const uint32_t f1 = Div(g.U32(p + 1224), g.U32(p + 1220));
            f20 = Add(f20, len);
            f20 = Div(f20, f1);
            f20 = Mul(f20, 0x3f866666u);
            if (Lt(g.U32(car + 1492), f20)) s3 = true;               // 0x00354e60
        }
    }
    if (g.U8(cond + 4 + 104) != 0) {   // 0x00367d20 wear model: worn-out tyre (grip +0x50 below cond +0x24)
        const uint32_t e = Entry(g, g.U32(car + 16));
        for (uint32_t i = 0; i < g.U8(e + 1); ++i) {
            const uint32_t w = car + 356 + 236 * i;
            if (Lt(g.U32(w + 172), 0)) { g.SetU8(p + 1474, 1); continue; }
            if (Lt(g.U32(w + 80), g.U32(cond + 4 + 32))) { s3 = true; g.SetU8(p + 1474, 1); break; }
        }
    }
    // 0x0035fa50 returns 0 (car +1386 set, or vf352 = 0x003479f0): never 4.
    if (!s3) return;
    const uint8_t a0 = static_cast<uint8_t>(g.U8(p + 1201) | 4);
    g.SetU8(p + 1201, a0);
    const int8_t a1 = S8(g, p + 1126);
    if (a1 == 2 || (a1 == 1 && g.U8(p + 1473) == 0)) g.SetU8(p + 1201, static_cast<uint8_t>(a0 | 8));
}

bool PhysControllerReportAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t obj = g.U32(car + 12), vt = g.U32(obj + 208);
    if (g.U32(vt + 48 + 4) != 0x00426ea0u) return false;
    const uint32_t s0 = obj + static_cast<uint32_t>(static_cast<int32_t>(g.S16(vt + 48)));
    if (g.U32(s0 + 456) != 0 || g.U32(s0 + 460) == 0) return true;
    const uint32_t a2 = g.U32(s0 + 404);
    if (a2 == 0) return true;
    const uint32_t vt2 = g.U32(a2);
    if (g.U32(vt2 + 56 + 4) != 0x0043d520u) return false;
    const uint32_t o = a2 + static_cast<uint32_t>(static_cast<int32_t>(g.S16(vt2 + 56)));
    const uint32_t k = g.U32(o + 4) & 0xfu;
    return k != 1 && k != 2;   // 0x0043c5e0 / 0x0043c8c8
}

void PhysControllerReport(const GuestRam& g, uint32_t car) {
    const uint32_t rec = g.U32(car + 4) + 16u * g.U8(car + 1348) + 0xca58u;   // 0x00353eb8
    const uint32_t obj = g.U32(car + 12), vt = g.U32(obj + 208);
    const uint32_t s0 = obj + static_cast<uint32_t>(static_cast<int32_t>(g.S16(vt + 48)));
    if (g.U32(s0 + 456) != 0 || g.U32(s0 + 460) == 0) return;   // 0x00426ea0
    const uint32_t a2 = g.U32(s0 + 404);
    if (a2 == 0) return;
    const uint32_t vt2 = g.U32(a2);
    const uint32_t o = a2 + static_cast<uint32_t>(static_cast<int32_t>(g.S16(vt2 + 56)));
    // 0x0043d520(o, rec)
    g.SetU16(o + 8, 14);
    if (S8(g, o + 24 + 45) != 0) {   // 0x0043c148
        g.SetU8(o + 10, g.U8(rec + 0));
        g.SetU8(o + 11, g.U8(rec + 1));
    } else {
        g.SetU8(o + 10, 0);
        g.SetU8(o + 11, 0);
    }
    const uint32_t k = g.U32(o + 4) & 0xfu;
    const bool full = k == 3 && S8(g, o + 140 + 38) != 0;   // 0x0043cbd8(o + 140, 0)
    if (full) {
        g.SetU8(o + 12, g.U8(rec + 2));
        g.SetU8(o + 13, 0);
        g.SetU8(o + 14, g.U8(rec + 8));
        g.SetU8(o + 15, g.U8(rec + 9));
        g.SetU8(o + 16, g.U8(rec + 10));
        g.SetU8(o + 17, g.U8(rec + 11));
        g.SetU8(o + 18, g.U8(rec + 13));
        g.SetU8(o + 19, g.U8(rec + 14));
        g.SetU8(o + 20, g.U8(rec + 15));
    } else {
        for (uint32_t b = 12; b <= 20; ++b) g.SetU8(o + b, 0);
    }
    g.SetU32(s0 + 204, o + 8);
}

void FfbLimit(const GuestRam& g, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    for (uint32_t k = 0; k < 6; ++k) {
        const uint32_t lim = g.U32(0x006208b8u + 4 * k), x = g.U32(a + 4 * k), v = g.U32(b + 4 * k);
        const uint32_t nl = FpuNeg(lim), s = Add(x, v);
        const uint32_t ck = c + 4 * k, dk = d + 4 * k;
        if (Lt(s, nl)) {
            uint32_t f1 = Sub(nl, x), f2 = x;
            if (Lt(Mul(v, f1), 0)) { f2 = nl; f1 = 0; }
            g.SetU32(a + 4 * k, f2);
            g.SetU32(b + 4 * k, f1);
            if (Lt(g.U32(ck), 0)) g.SetU32(ck, 0);
            if (Lt(g.U32(dk), 0)) g.SetU32(dk, 0);
        } else if (Lt(lim, s)) {
            uint32_t f1 = Sub(lim, x), f2 = x;
            if (Lt(Mul(v, f1), 0)) { f2 = lim; f1 = 0; }
            g.SetU32(a + 4 * k, f2);
            g.SetU32(b + 4 * k, f1);
            if (Lt(0, g.U32(ck))) g.SetU32(ck, 0);
            if (Lt(0, g.U32(dk))) g.SetU32(dk, 0);
        }
    }
}

namespace {
// 0x0035f420's branch: the player car finished (+0x5b6) or (+0x56a == 2 and +0x736) -> 0x0035f090 mode 2 and the
// 0x0035ee50 clamps instead of the 0x0035eeb8 limit
bool FfbFinished(const GuestRam& g, uint32_t cond) {
    const uint32_t p = Car(cond, 0) + 260;
    return g.U8(p + 1202) != 0 || (S8(g, p + 1126) == 2 && g.U8(p + 1586) != 0);
}
// 0x0035ee50(a, a): an element beyond +-limit 0x006208b8[k] is clamped and then zeroed (the flag pointer is a itself)
void FfbClampZero(const GuestRam& g, uint32_t a) {
    for (uint32_t k = 0; k < 6; ++k) {
        const uint32_t lim = g.U32(0x006208b8u + 4 * k), x = g.U32(a + 4 * k);
        if (Lt(x, FpuNeg(lim)) || Lt(lim, x)) g.SetU32(a + 4 * k, 0);
    }
}
}  // namespace

bool PhysForceFeedbackFrameTaskAccepts(const GuestRam& g) {
    // 0x0035f090 with ffb state 0x00620934 == 0: the mode argument (0 / 1 / 2) and the stack targets only matter in the
    // states 1..4 (LAN battle, 0x0035f3d8 from 0x0010d080: refused); the one-time blocks have run (boot image)
    if (g.U32(0x00620930u) == 0 || g.U8(0x00620935u) == 0 || g.U8(0x00620934u) != 0) return false;
    const uint32_t dev = g.U32(0x0064d210u);                               // 0x00556ca0
    return dev != 0 && g.U32(dev + 644) == 0;                              // 0x00557090: no device
}

bool PhysForceFeedbackAccepts(const GuestRam& g, uint32_t cond) {
    if (g.U32(0x006208b0u) != 0) return true;
    const uint32_t a1 = g.U32(g.U32(cond) + 132);
    if (g.U32(g.U32(a1 + 100) + 784 + 4) != 0x0038a3a8u) return false;   // player car index 0
    return PhysForceFeedbackFrameTaskAccepts(g);
}

namespace {
// 0x0035f090 state 0 (a3 = 0x006208e8 / 0x00620900): velocity element 2 of each set clamped to >= 0, then the spring
// toward the rest tables with dt 0x3c888888.
void FfbSprings(const GuestRam& g) {
    for (uint32_t t = 0; t < 2; ++t) {
        const uint32_t target = t == 0 ? 0x006208e8u : 0x00620900u, base = 24 * t;
        const uint32_t v2 = 0x008439f0u + base;
        if (Lt(g.U32(v2), 0)) g.SetU32(v2, 0);
        for (uint32_t k = 0; k < 6; ++k) {
            const uint32_t pos = 0x008439b8u + base + 4 * k, vel = 0x008439e8u + base + 4 * k;
            const uint32_t x = g.U32(target + 4 * k);
            uint32_t f4 = g.U32(pos), f1 = g.U32(vel);
            const uint32_t f3 = Sub(x, f4);
            uint32_t f2 = Mul(g.U32(0x008439a0u + 4 * k), f1);
            uint32_t f0 = Mul(g.U32(0x00843988u + 4 * k), f3);
            f0 = Sub(f0, f2);
            f0 = Mul(f0, 0x3c888888u);
            f1 = Add(f1, f0);
            f2 = Mul(f1, 0x3c888888u);
            g.SetU32(vel, f1);
            f4 = Add(f4, f2);
            g.SetU32(pos, f4);
        }
    }
}
}  // namespace

void PhysForceFeedbackFrameTask(const GuestRam& g) {
    FfbSprings(g);
    FfbClampZero(g, 0x008439b8u);
    FfbClampZero(g, 0x008439d0u);
    g.SetU32(0x00843a18u, 0);   // 0x0035edd8 without a device
}

void PhysForceFeedback(const GuestRam& g, uint32_t cond) {
    if (g.U32(0x006208b0u) != 0) return;
    // 0x0035f420 builds its targets on the stack; in state 0 0x0035f090 springs toward the rest tables.
    FfbSprings(g);
    if (FfbFinished(g, cond)) {
        FfbClampZero(g, 0x008439b8u);
        FfbClampZero(g, 0x008439d0u);
    } else {
        FfbLimit(g, 0x008439b8u, 0x008439d0u, 0x008439e8u, 0x00843a00u);
    }
    g.SetU32(0x00843a18u, 0);   // 0x0035edd8 without a device
}

bool PhysRaceProgress(const GuestRam& g, uint32_t cond, uint32_t i) {
    namespace race = gt4::game::race;
    if (g.U8(cond + 0xcbdeu) == 2) return true;
    const uint32_t car = Car(cond, i), p = car + 260;
    const uint32_t f20 = g.U32(car + 2460);
    if (StepReplayActive(g, cond)) return true;
    const uint32_t vptr = g.U32(cond + 0x10140u);
    if (vptr != 0x00679ce8u && vptr != 0x00685890u && vptr != race::kVtConductorLicense)
        return Refuse("0x00359008 conductor kind");
    std::vector<std::pair<uint32_t, uint8_t>> journal;
    race::GuestRam ram{g.ram, 0};
    ram.journal = &journal;
    const race::ConductorKind kind = vptr == 0x00679ce8u ? race::ConductorKind::SinglePlayer :
        vptr == race::kVtConductorLicense ? race::ConductorKind::License : race::ConductorKind::FreeRun;
    // handler entry sp: step callee sp (gStep.sp - 128), 0x00359008 (48), 0x00358608 (144)
    ProgressExternals ext(g, gStep.sp - 128 - 48 - 144);
    ext.cond_ = cond;
    race::SessionHost host(ram, cond, kind, ext);
    const uint32_t ent = race::ConductorEntry(cond, static_cast<int32_t>(i));
    gt4::game::course::RaceProgress prog = race::LoadProgress(ram, ent);
    host.Bind(&prog, static_cast<int>(i));
    const uint32_t v0 = gt4::game::course::EvaluateProgress(f20, static_cast<int>(i), &prog, host);
    race::StoreProgress(ram, ent, prog);
    if (ext.hit) {
        ram.Rollback();
        if (ext.why) return Refuse(ext.why);
        return Refuse("0x00359008 progress externals");
    }
    const uint8_t old1201 = g.U8(p + 1201), old1530 = g.U8(p + 1530), old1531 = g.U8(p + 1531);
    if (v0 == 1) {   // 0x00359080: line wrapped / big jump
        g.SetU8(p + 1201, static_cast<uint8_t>(old1201 | 1));
        const uint32_t vx = g.U32(p + 1340), vz = g.U32(p + 1344);
        const uint32_t s = FpuSqrt(Add(Mul(vx, vx), Mul(vz, vz)), nullptr);
        if (Lt(0x3fb1c71bu, s)) {   // 1.3888887 m/s (5 km/h)
            const uint32_t pit = cond + i * 0x4f0u + 0xda78u;   // 0x0045cc08
            const bool busy = g.U32(pit + 0x43c) != 0 || g.U32(pit + 0x440) != 0;
            if (!busy && static_cast<uint8_t>(g.U8(p + 1126) - 1) >= 2 && g.U8(p + 1127) == 0) PitMessage(g, car, 1);
        } else if (Lt(s, 0x3f555554u)) {   // 0.83333325 m/s (3 km/h)
            PitMessage(g, car, 0);
        }
    } else {
        g.SetU8(p + 1201, static_cast<uint8_t>(old1201 & 0xfe));
        PitMessage(g, car, 0);
    }
    // 0x00359174: car +0x56b == 1 (e.g. on the grid before the start) with +0x56a 0 / 3 and +0x5b6 == 0: message 4,
    // or 5 when +0x565 is set (0x0035acd8).
    if (g.U8(p + 1127) == 1 && (g.U8(p + 1126) == 0 || g.U8(p + 1126) == 3) && g.U8(p + 1202) == 0)
        PitMessage(g, car, g.U8(p + 1121) != 0 ? 5u : 4u);
    if (!PhysPitRulesAccepts(g, car)) {
        const uint8_t seen1201 = g.U8(p + 1201);
        const uint32_t lapState = CarLapState(g, car);
        g.SetU8(p + 1201, old1201);
        g.SetU8(p + 1530, old1530);
        g.SetU8(p + 1531, old1531);
        ram.Rollback();
        static thread_local char why[128];
        std::snprintf(why, sizeof why, "0x00359008 pit rules 0x0035b060 (car %u: +0x56b %u +0x56a %d +0x5b5 %02x +0x5be %u +0x5e6 %u lap state %u)", i,
                      g.U8(p + 1127), static_cast<int8_t>(g.U8(p + 1126)), seen1201, g.U16(p + 1210), g.U8(p + 1582), lapState);
        return Refuse(why);
    }
    PhysPitRules(g, car, g.U32(p + 1188), f20);   // $f12 = distance after the progress, $f13 = before
    return true;
}

// ---- conductor virtual targets ----

namespace {
// 0x003955e8(course, rec): rec = {x, y, z, state} on the stack (the state copy is discarded). With no cached cell
// (state >> 16 <= 0) a drop from y + 1000 (0x003e5a30) supplies the state word (hit record +44); a miss returns
// with $f0 left from the drop (not modelled: refused).
bool CarDistanceState(const GuestRam& g, uint32_t cond, uint32_t car, course::Runway* r, uint32_t point[3], uint16_t state[2]) {
    const uint32_t p = car + 260;
    point[0] = g.U32(p + 0);
    point[1] = g.U32(p + 8);
    point[2] = FpuNeg(g.U32(p + 4));
    uint32_t w = g.U32(p + 1192);
    const uint32_t runway = g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220);
    if (runway >= 0x02000000u || !r->Attach(g.At(runway), 0x02000000u - runway)) return false;
    if ((static_cast<int32_t>(w) >> 16) <= 0) {
        const uint32_t q[3] = {point[0], Add(point[1], 0x447a0000u), point[2]};   // + 1000.0
        course::HitRecord hit;
        hit.w[11] = 0xffffffffu;   // iStack_44 = -1
        if (!course::RaycastDown(*r, &hit, q)) return false;
        w = hit.w[11];
    }
    state[0] = static_cast<uint16_t>(w);
    state[1] = static_cast<uint16_t>(w >> 16);
    return true;
}
}  // namespace

bool CondCarDistanceAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    if (S8(g, p + 1126) == 4) return false;   // grid table 0x00622020 path
    course::Runway r;
    uint32_t point[3];
    uint16_t state[2];
    return CarDistanceState(g, g.U32(car + 4), car, &r, point, state);
}

uint32_t CondCarDistance(const GuestRam& g, uint32_t cond, uint32_t car) {
    course::Runway r;
    uint32_t point[3];
    uint16_t state[2];
    if (!CarDistanceState(g, cond, car, &r, point, state)) return 0;
    return course::CourseDistance(r, point, state);
}

namespace {
// vf42 0x0034c250: 0x00395420(course, 0) + 1, at most 16. Layout < 0: 0x003e6bf0 on the runway (+0x38 count,
// +0x58 table); layout >= 0 (0x00395468): 0x003e6db8 on the event layout record runway +0x9c + 0x20 * layout
// (+8 count, +0x14 table). An empty list gives 0 (one sector). False when the runway is outside RAM.
bool CondSectorCountOf(const GuestRam& g, uint32_t cond, int32_t* n) {
    const uint32_t obj = g.U32(cond + 0xcbd8u);
    const uint32_t runway = g.U32(g.U32(obj + 4) + 220);
    if (runway >= 0x02000000u) return false;
    course::Runway r;
    if (!r.Attach(g.At(runway), 0x02000000u - runway)) return false;
    *n = course::CourseSectorCount(r, static_cast<int32_t>(g.U32(obj + 176)));
    return true;
}
}  // namespace

bool CondFlagPairsIdle(const GuestRam& g, uint32_t cond) {
    if (!CondVirtualIs(g, cond, 336, 0x0034c250u)) return false;
    int32_t n = 0;
    if (!CondSectorCountOf(g, cond, &n)) return false;
    for (int32_t k = 0; k < n; ++k)
        if (g.U8(cond + 0xd40cu + static_cast<uint32_t>(k)) != g.U8(cond + 0xd44cu + static_cast<uint32_t>(k))) return false;
    return true;
}

bool CondLapReportAccepts(const GuestRam& g, uint32_t cond) {
    if (!CondVirtualIs(g, cond, 336, 0x0034c250u)) return false;
    int32_t n = 0;
    return CondSectorCountOf(g, cond, &n);
}

bool CondLapReport(const GuestRam& g, uint32_t cond) {
    if (CondFlagPairsIdle(g, cond)) return true;
    if (g.U32(cond + 0x10140u) != 0x00679ce8u) return false;   // SinglePlayer only (vf01 0x003479d0 -> 0x00359238)
    namespace race = gt4::game::race;
    std::vector<std::pair<uint32_t, uint8_t>> journal;
    race::GuestRam ram{g.ram, 0};
    ram.journal = &journal;
    ProgressExternals ext(g);
    race::SessionHost host(ram, cond, race::ConductorKind::SinglePlayer, ext);
    race::LapReport(ram, cond, host);
    if (ext.hit) { ram.Rollback(); return false; }
    return true;
}

// countdown 1 (last start frame): the per-car start records (0x00359af0 / 0x00359b60) run only when the conductor
// vtable (+0x10140) entry +0x38 returns nonzero; DynamicsConductor's 0x00358250 returns 0.
bool CondClockAccepts(const GuestRam& g, uint32_t cond) {
    if (g.U32(g.U32(cond) + 188) != 1 || CondVirtualIs(g, cond, 0x38, 0x00358250u)) return true;
    if (!CondVirtualIs(g, cond, 0x38, 0x003f60f8u)) return false;
    if (!gt4::game::race::LicenseQuery3c({g.ram}, cond) || !g.U32(g.U32(cond) + 0xe4) ||
        static_cast<int32_t>(Count(g, cond)) <= 0) return true;
    // 00359af0 calls vf06 for each entry before testing its ghost mask.
    return CondVirtualIs(g, cond, 0x30, 0x003f5fa0u);
}

void CondClock(const GuestRam& g, uint32_t cond) {
    namespace race = gt4::game::race;
    // 00357e80: write each eligible car's initial ghost snapshot on the final
    // countdown tick, before the replay check and before either clock advances.
    if (g.U32(g.U32(cond) + 188) == 1 && CondVirtualIs(g, cond, 0x38, 0x003f60f8u) &&
        race::LicenseQuery3c({g.ram}, cond) && g.U32(g.U32(cond) + 0xe4)) {
        race::GuestRam ram{g.ram};
        ProgressExternals ext(g);
        race::SessionHost host(ram, cond, race::ConductorKind::License, ext);
        for (int32_t i = 0; i < static_cast<int32_t>(Count(g, cond)); ++i) {
            const uint32_t car = Car(cond, static_cast<uint32_t>(i));
            if ((g.U32(car + 0x568) & 0xffff0000u) == 0)
                host.GhostRecord(kOne, 0, g.U32(car + 0x5a8), i, 0, 0);
        }
    }
    if (StepReplayActive(g, cond)) return;
    constexpr uint32_t kMax = 0x405f7dfdu;
    uint32_t v = g.U32(cond + 0xf89cu) + 50;
    g.SetU32(cond + 0xf89cu, v > kMax ? kMax : v);
    if (S8(g, cond + 0xcbe4u) != 0) return;
    v = g.U32(cond + 0xf898u) + 50;
    g.SetU32(cond + 0xf898u, v > kMax ? kMax : v);
}

int32_t CondCompareCars(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb) {
    const uint8_t a0 = g.U8(pa + 1089);
    if (a0 != 0) {
        if (static_cast<uint8_t>(g.U8(pa + 1126) - 1) < 2 || g.U8(pa + 1127) != 0) return -1;
    }
    const uint8_t v1 = g.U8(pb + 1089);
    if (v1 != 0) {
        if (static_cast<uint8_t>(g.U8(pb + 1126) - 1) < 2 || g.U8(pb + 1127) != 0) return 1;
    }
    uint32_t f20 = g.U32(pa + 1188), f21 = g.U32(pb + 1188);
    if (a0 == 2) f20 = Lerp(g, Car(cond, g.U8(pa + 1088)), 2460, 1448, 0);
    if (v1 == 2) f21 = Lerp(g, Car(cond, g.U8(pb + 1088)), 2460, 1448, 0);
    const auto laps = [&](uint32_t p) {   // 0x003658f0
        const int32_t l = g.S16(p + 1196);
        return g.U8(p + 1202) != 0 ? l : l - static_cast<int32_t>(g.U8(p + 1200));
    };
    const int32_t la = laps(pa), lb = laps(pb);
    if (lb < la) return 1;
    if (la < lb) return -1;
    const uint8_t fb = g.U8(pb + 1202), fa = g.U8(pa + 1202);
    if ((fb | fa) == 0) {
        if (Lt(f21, f20)) return 1;
        if (Lt(f20, f21)) return -1;
        return 0;
    }
    if (fb != 0 && fa != 0) {
        const int32_t d = static_cast<int32_t>(g.U32(pb + 1556) - g.U32(pa + 1556));
        return d < 0 ? -1 : (d == 0 ? 0 : 1);
    }
    if (g.U8(cond + 0xf81au) == 2 || g.U8(cond + 0xcbdeu) == 1) return fb != 0 ? -1 : 1;
    return fb != 0 ? 1 : -1;
}

// the comparator 0x003659e8 does not read the total laps (vf296: SinglePlayer 0x003577f0, FreeRun 0x003f56f8)
bool CondSortAccepts(const GuestRam& g, uint32_t cond) {
    return CondVirtualIs(g, cond, 296, 0x003577f0u) || CondVirtualIs(g, cond, 296, 0x003f56f8u) ||
        CondVirtualIs(g, cond, 296, 0x003f60d0u);
}

void CondSort(const GuestRam& g, uint32_t cond) {
    const uint32_t order = cond + 0xf8a4u;
    for (int32_t s7 = 1; s7 < static_cast<int32_t>(Count(g, cond)); ++s7) {
        const uint32_t key = g.U32(order + 4u * static_cast<uint32_t>(s7));
        int32_t s4 = s7 - 1;
        while (s4 >= 0) {
            const uint32_t pa = Car(cond, g.U32(order + 4u * static_cast<uint32_t>(s4))) + 260, pb = Car(cond, key) + 260;
            if (CondCompareCars(g, cond, pa, pb) >= 0) break;
            g.SetU32(order + 4u * static_cast<uint32_t>(s4 + 1), g.U32(order + 4u * static_cast<uint32_t>(s4)));
            --s4;
        }
        g.SetU32(order + 4u * static_cast<uint32_t>(s4 + 1), key);
    }
    for (uint32_t k = 0; k < Count(g, cond); ++k) g.SetU8(Car(cond, g.U32(order + 4 * k)) + 1459, static_cast<uint8_t>(k + 1));
}

bool CondDraftAccepts(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb) {
    if (g.U8(pb + 1202) != 0) return true;
    int32_t laps = 0;
    uint32_t dist = 0;
    RaceCarGap(g, cond, pa, pb, &laps, &dist);
    const bool ahead = laps > 0 || (laps == 0 && Lt(0, dist));
    return FpuEq(g.U32(cond + (ahead ? 136u : 124u)), 0);   // 0x00365688 / 0x00365718 otherwise
}

uint32_t CondDraft(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb, uint32_t f12) {
    (void)pa;
    uint32_t f = Mul(kOne, f12);
    if (Lt(0x3fa66666u, f)) f = 0x3fa66666u;
    g.SetU32(pb + 1092, Mul(f, g.U32(cond + 148)));
    return f;
}

// ---- controller dispatch, collision pass ----

const char* gDispatchRefusal = "";

bool CarControllerDispatchAccepts(const GuestRam& g, uint32_t car) {
    const GuestBytes mem(&g, &RamResolve);
    uint32_t n = 0;
    gDispatchRefusal = "0x003f71c8 accepts: controller count 0x00386c70";
    if (!ControllerCount(g, mem, car, &n)) return false;
    if (n == 0) return true;
    gDispatchRefusal = "0x003f71c8 accepts: alternative controller 0x0035a080";
    if (AltController(g, car)) return false;
    gDispatchRefusal = "0x003f71c8 accepts: car controller 0x00403260";
    for (uint32_t k = 0; k < n; ++k)
        if (!CarControllerAccepts(mem, car + 2464 + 880 * k, car)) return false;
    return !mem.missing();
}

bool CarControllerDispatch(const GuestRam& g, uint32_t car, uint32_t sp, DynVu0* vu) {
    const GuestBytes mem(&g, &RamResolve);
    const uint32_t obj = car + 2464, spCtrl = sp - 16 - 48;   // 0x003f71c8 -> 0x00386bf8 -> 0x00386950 -> j 0x00403260
    for (uint32_t k = 0;; ++k) {
        uint32_t n = 0;
        if (!ControllerCount(g, mem, car, &n)) return false;
        if (k >= n) break;
        if (AltController(g, car)) return false;
        DriverVu0 dv;
        if (!CarController(mem, obj + 880 * k, car, spCtrl, &dv)) return false;
        if (dv.set) {
            std::memcpy(vu->vf1, dv.vf1, sizeof dv.vf1);
            std::memcpy(vu->vf2, dv.vf2, sizeof dv.vf2);
            std::memcpy(vu->acc, dv.acc, sizeof dv.acc);
        }
    }
    return !mem.missing();
}

bool CondCollisionPass(const GuestRam& g, uint32_t cond) {
    SolverGatherCars(g.At(cond));          // 0x003f4b20
    SolverTakeUnsupported();
    SolverStep(g, cond + 0xda6cu);         // 0x0045bb60
    if (SolverTakeUnsupported()) return false;
    RacePoseSync(g, cond);                 // 0x003f4c18
    return true;
}


// ---- the step 0x0034db30 ----

bool PhysDynamicsStepAccepts(const GuestRam& g, uint32_t cond, uint32_t skipFirst) {
    gStepRefusal = "";
    const uint32_t n = Count(g, cond);
    if (n < 1 || n > 8) return Refuse("car count");
    if (!ShellQueryAccepts(g, g.U32(cond))) return Refuse("shell query");   // 0x003f1148 / 0x003f12b0 / 0x003f1368 otherwise
    // DynamicsConductorSinglePlayer (arcade race) and DynamicsConductorFreeRun (time trial): vf104 collision pass
    // (0x0034da70 / 0x0034db10 -> 0x0034daa8), vf112 (empty / start trigger 0x003f5eb0), vf8 lap report (0x00359238 /
    // empty 0x00359230), vf120 clock (both 0x00357e80), vf320 draft order (cond +0xf83a / 0xff 0x00365478).
    static const uint32_t kSingle[][2] = {{104, 0x003478c8u}, {112, 0x00347908u}, {264, 0x003585f0u}, {8, 0x003479d0u},
                                          {120, 0x00347910u}, {24, 0x00365bc0u}, {192, 0x0034e968u}, {320, 0x003478b8u},
                                          {32, 0x00365790u}};
    static const uint32_t kFreeRun[][2] = {{104, 0x0034db10u}, {112, 0x003f5eb0u}, {264, 0x003585f0u}, {8, 0x00359230u},
                                           {120, 0x003f5f28u}, {24, 0x00365bc0u}, {192, 0x0034e968u}, {320, 0x00365478u},
                                           {32, 0x00365790u}};
    static const uint32_t kLicense[][2] = {{104, 0x0034db10u}, {112, 0x003f6878u}, {264, 0x003585f0u}, {8, 0x00359230u},
                                           {120, 0x003f6880u}, {24, 0x00365bc0u}, {192, 0x0034e968u}, {320, 0x00365478u},
                                           {32, 0x00365790u}};
    const bool freeRun = g.U32(cond + 0x10140u) == gt4::game::race::kVtConductorFreeRun;
    const bool license = g.U32(cond + 0x10140u) == gt4::game::race::kVtConductorLicense;
    if (skipFirst != 0 && !freeRun) return Refuse("skipFirst");   // a1 != 0: only the time-trial ghost (0x003f58b0)
    for (const auto& v : license ? kLicense : freeRun ? kFreeRun : kSingle)
        if (!CondVirtualIs(g, cond, v[0], v[1])) return Refuse("conductor virtual");
    if (license)
        for (uint32_t i = 0; i < n; ++i)
            if (!gt4::game::race::LicenseJudgeAccepts(gt4::game::race::GuestRam{g.ram, 0}, cond, Car(cond, i)))
                return Refuse("license judge inputs");
    return true;
}


const char* PhysDynamicsStepLastRefusal() { return gStepRefusal; }

// 0x0034daa8(cond, first) (FreeRun vf104 0x0034db10 with first 0, the ghost catch-up with 1): no car-car contacts.
static void FreeRunCollisionPass(const GuestRam& g, uint32_t cond, uint32_t first) {
    SolverGatherCars(g.At(cond));          // 0x003f4b20
    for (uint32_t i = first; i < Count(g, cond); ++i) SolverStepSingle(g, cond + 0xda6cu, static_cast<int32_t>(i));   // 0x0045bf20
    RacePoseSync(g, cond);                 // 0x003f4c18
}

bool PhysDynamicsStep(const GuestRam& g, uint32_t cond, uint32_t skipFirst, uint32_t sp, DynVu0* vu) {
    gStepRefusal = "";
    if (!PhysDynamicsStepAccepts(g, cond, skipFirst)) return false;
    const GuestBytes mem(&g, &RamResolve);
    const uint32_t n = Count(g, cond), csp = sp - 128;   // callee entry sp
    const uint32_t first = skipFirst != 0 ? 1u : 0u;      // a1 != 0: the per-car loops start at car 1
    const bool freeRun = g.U32(cond + 0x10140u) == gt4::game::race::kVtConductorFreeRun;
    const bool license = g.U32(cond + 0x10140u) == gt4::game::race::kVtConductorLicense;
    const auto car = [&](uint32_t i) { return Car(cond, i); };
    // the handlers of the progress evaluation may run this step again (ghost catch-up) with their own sp
    const StepContext saved = gStep;
    gStep.sp = sp;
    gStep.vu = vu;
    ++gStep.depth;
    struct Restore { const StepContext& s; ~Restore() { gStep = s; } } restore{saved};
    if (!PhysStepFramePrepare(g, cond)) {
        if (!StepCountdownAccepts(g, cond)) return Refuse("0x0034c0e0");
        StepCountdown(g, cond);
        PhysPairStates(mem, cond + 0xcd7cu);
        return !mem.missing();
    }
    for (uint32_t i = first; i < n; ++i) PhysStepSnapshot(g, car(i));          // 0x00343ed0
    for (uint32_t i = first; i < n; ++i) PhysClearFlag1933(g, car(i));         // 0x00355e10
    for (uint32_t i = first; i < n; ++i)
        if (!PhysSpecType1Absent(g, car(i))) return Refuse("0x0035ca60");                 // 0x0035ca60
    const bool replay = StepReplayActive(g, cond) != 0;                    // 0x0034c210
    for (uint32_t i = first; i < n; ++i) {
        const uint32_t p = car(i) + 260, cnt = cond + 0xcbfcu + 4 * i;
        if (replay) { g.SetU8(p + 1212, 1); continue; }
        const uint32_t v = g.U32(cnt);
        if (v == 0) { g.SetU8(p + 1212, 0); continue; }
        if (v == 1) {   // start delay over: typed display event 4 via 0x0035df80 (pit_rules.h); +0x5c0 keeps its value
            if (!StartDelayEndAccepts(g, cond)) return Refuse("0x0035df80 (event list full)");
            StartDelayEnd(g, cond, car(i), cnt);
            continue;
        }
        g.SetU32(cnt, v - 1);
        g.SetU8(p + 1212, 1);
    }
    // pit tyre rebuild of 0x0035c0b8 (pit_rebuild.h), entry sp = csp - 48 (frame of 0x00357700)
    const physics::GuestPitRebuild rebuild(g, csp - 48);
    for (uint32_t i = first; i < n; ++i)
        if (!PhysTyreStep(mem, car(i), &rebuild) || mem.missing()) return Refuse("0x00357700");     // 0x00357700
    for (uint32_t i = first; i < n; ++i)
        if (!CarInput(g, car(i), csp)) return Refuse("0x00349fd0");                       // 0x00349fd0
    for (uint32_t i = first; i < n; ++i)
        if (!PhysSpecType1Absent(g, car(i))) return Refuse("0x0035d1d0");                 // 0x0035d1d0
    for (uint32_t i = first; i < n; ++i) PhysSteering(mem, car(i));            // 0x003f7ea8
    for (uint32_t i = first; i < n; ++i) PhysWheelSlips(g, car(i));            // 0x00351778
    for (uint32_t i = first; i < n; ++i)
        if (!PhysThrottleLimits(g, car(i))) return Refuse("0x003f79a0");                  // 0x003f79a0
    for (uint32_t i = first; i < n; ++i)
        if (!PhysDrivetrainStep(mem, car(i)) || mem.missing()) return Refuse("0x003535b0");   // 0x003535b0
    for (uint32_t i = first; i < n; ++i) PhysWheelHeat(g, car(i));             // 0x003f38d8
    for (uint32_t i = first; i < n; ++i) PhysClearCounter1544(g, car(i));      // 0x00350308
    if (!ShellQueryAccepts(g, g.U32(cond))) return Refuse("0x003c0e78");                  // 0x003c0e78 (x2): 0
    for (uint32_t i = first; i < n; ++i) {
        const uint32_t p = car(i) + 260;
        const uint8_t v = g.U8(p + 1585);
        if (v == 0) continue;
        g.SetU8(p + 1585, static_cast<uint8_t>(v - 1));
        if (v == 1) g.SetU8(p + 1584, static_cast<uint8_t>(g.U8(p + 1584) ^ 2));
    }
    if (first != 0) {
        FreeRunCollisionPass(g, cond, 1);                                  // 0x0034daa8(cond, 1)
    } else {
        if (freeRun || license) FreeRunCollisionPass(g, cond, 0);          // vf104 0x0034db10 -> 0x0034daa8(cond, 0)
        else if (!CondCollisionPass(g, cond)) return Refuse("vf104");     // vf104 0x003478c8 -> 0x0034da70
        PhysCarPairs(mem, cond);                                           // 0x003f4638
    }
    for (uint32_t i = first; i < n; ++i) PhysActiveAero(g, car(i));        // 0x003f28b8
    for (uint32_t i = first; i < n; ++i) PhysWheelProbeSetup(g, car(i));       // 0x00344420
    for (uint32_t i = first; i < n; ++i) PhysWheelProbeDrops(g, car(i));       // 0x00344458
    for (uint32_t i = first; i < n; ++i)
        if (!PhysWheelContacts(mem, car(i)) || mem.missing()) return Refuse("0x00369888");   // 0x00369888
    Vu0Random rnd;
    rnd.r = vu->r;
    rnd.vf1x = vu->vf1[0];
    for (uint32_t i = first; i < n; ++i)
        if (!PhysCarUpdate(mem, car(i), rnd) || mem.missing()) return Refuse("0x00344530");   // 0x00344530
    vu->r = rnd.r;
    vu->vf1[0] = rnd.vf1x;
    for (uint32_t i = first; i < n; ++i)
        PhysTyreTemp(g, car(i));                                                          // 0x00352ea0
    for (uint32_t i = first; i < n; ++i) {
        if (!PhysPenaltyFlagsAccepts(g, car(i))) return Refuse("0x00353218");             // 0x00353218
        PhysPenaltyFlags(g, car(i));
    }
    for (uint32_t i = first; i < n; ++i) PhysTyreWobble(g, car(i));            // 0x0035a678
    if (first == 0) {
        if (!RaceStartIdle(g, cond)) return Refuse("0x00366588");                         // 0x00366588
        if (freeRun) {                                                     // vf112 0x003f5eb0 (SinglePlayer: empty)
            ProgressExternals ext(g);
            gt4::game::race::FreeRunStartTrigger(gt4::game::race::GuestRam{g.ram, 0}, cond, ext);
            if (ext.hit) return Refuse("vf112 0x003f5eb0 event list lock");
        }
    }
    for (uint32_t i = first; i < n; ++i) {                                 // vf264 0x003585f0 -> 0x00358558
        if (!CondCarDistanceAccepts(g, car(i))) return Refuse("0x00358558");
        g.SetU32(car(i) + 1448, CondCarDistance(g, cond, car(i)));
    }
    if (first == 0) {
        for (uint32_t i = 0; i < n; ++i)
            if (!PhysRaceProgress(g, cond, DynOrderEntry(g, cond, i))) return false;   // 0x003658d8, 0x00359008 (reason set inside)
        if (!freeRun && !license && (!CondLapReportAccepts(g, cond) || !CondLapReport(g, cond))) return Refuse("vf8");
        if (license) { // 0x003f6880: judge all entries before advancing the common clock
            ProgressExternals ext(g);
            for (uint32_t i = 0; i < n; ++i)
                gt4::game::race::LicenseJudge(gt4::game::race::GuestRam{g.ram, 0}, cond, car(i),
                    static_cast<gt4::game::race::SessionHostExternals&>(ext));
            if (ext.hit) return Refuse("license judge external");
        }
        if (!CondClockAccepts(g, cond)) return Refuse("vf120");                      // vf120 -> 0x00357e80
        CondClock(g, cond);
        RaceGapTable(g, cond);                                             // 0x00365e80
        if (!CondSortAccepts(g, cond)) return Refuse("vf24");                       // vf24 0x00365bc0
        CondSort(g, cond);
        // vf192 0x0034e968: empty.
    } else if (!PhysRaceProgress(g, cond, first)) {                        // 0x00359008(cond, 1)
        return false;
    }
    int32_t lead0 = -1, last = -1;
    for (uint32_t k = 0; k < Count(g, cond); ++k) {
        const uint32_t idx = DynOrderEntry(g, cond, k);
        if (S8(g, car(idx) + 1386) == 2) continue;
        if (lead0 == -1) lead0 = static_cast<int32_t>(idx);
        last = static_cast<int32_t>(idx);
    }
    if (last == -1) lead0 = 0;
    const uint8_t mode = (freeRun || license) ? 0xffu : g.U8(cond + 0xf83au);
    if (mode == 1 || mode == 2) return Refuse("other");                              // other draft orders never ran
    if (mode == 0) {                                                       // vf32 0x00365790 chains
        const int32_t lead = S8(g, car(static_cast<uint32_t>(lead0)) + 1459) - 1;
        const auto p = [&](int32_t k) { return car(DynOrderEntry(g, cond, static_cast<uint32_t>(k))) + 260; };
        uint32_t f = kOne;
        for (int32_t s1 = lead; s1 > 0; --s1) {
            if (!CondDraftAccepts(g, cond, p(s1), p(s1 - 1))) return Refuse("draft-");
            f = CondDraft(g, cond, p(s1), p(s1 - 1), f);
        }
        f = kOne;
        for (int32_t s1 = lead; s1 < static_cast<int32_t>(Count(g, cond)) - 1; ++s1) {
            if (!CondDraftAccepts(g, cond, p(s1), p(s1 + 1))) return Refuse("draft+");
            f = CondDraft(g, cond, p(s1), p(s1 + 1), f);
        }
    }
    for (uint32_t i = first; i < n; ++i) {                                 // 0x00354a78
        if (!PhysControllerReportAccepts(g, car(i))) return Refuse("0x00354a78");
        PhysControllerReport(g, car(i));
    }
    for (uint32_t i = first; i < n; ++i) PhysHighSpeedFlag(g, car(i));         // 0x003f3368
    if (g.U32(g.U32(g.U32(cond) + 132) + 3272) == 0) {                     // 0x0035f658 (also in the ghost catch-up)
        if (!PhysForceFeedbackAccepts(g, cond)) return Refuse("forcefeedback");
        PhysForceFeedback(g, cond);
    }
    for (uint32_t i = first; i < n; ++i) {                                 // 0x003f71c8
        if (!CarControllerDispatchAccepts(g, car(i))) return Refuse(gDispatchRefusal);
        if (!CarControllerDispatch(g, car(i), csp, vu)) return Refuse("0x003f71c8");
    }
    for (uint32_t i = first; i < n; ++i) PhysSpecPulse(g, car(i));         // 0x00355868
    if (!StepCountdownAccepts(g, cond)) return Refuse("0x0034c0e0");                      // 0x0034c0e0
    StepCountdown(g, cond);
    PhysPairStates(mem, cond + 0xcd7cu);                                   // 0x004146e8
    return !mem.missing();
}

namespace {
bool ProgressExternals::GhostCatchUpStep(uint32_t cond) {
    // 0x003f58b0 -> 0x0034db30(cond, 1): entry sp = 0x003f58b0's entry sp (handlerSp_) - 64
    if (gStep.depth > 1 || gStep.vu == nullptr) { Unsupported("ghost catch-up step nested twice"); return false; }
    const char* outer = gStepRefusal;
    if (!PhysDynamicsStep(g_, cond, 1, handlerSp_ - 64, gStep.vu)) {
        why = gStepRefusal;
        hit = true;
        return false;
    }
    gStepRefusal = outer;
    return true;
}
} // namespace

} // namespace gt4::game::physics
