// 0x003f28b8(car) of CORE.GT4 US 1.01, transliterated from the R5900 code (jump table 0x006a3ff0, cases 1..6).
#include "game/physics/active_aero.h"

#include "ee/fpu.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kTenth = 0x3dccccccu;

// 0x003f2798($f12 v, car): 0 at or below spec +4216, 1 at or above spec +4220, linear in between.
uint32_t WingRamp(const GuestRam& g, uint32_t v, uint32_t car) {
    const uint32_t spec = g.U32(car + 16);
    const uint32_t lo = g.U32(spec + 4216);
    if (FpuLe(v, lo)) return 0;
    const uint32_t hi = g.U32(spec + 4220);
    if (FpuLe(hi, v)) return kOne;
    return Div(Sub(v, lo), Sub(hi, lo));
}

// Cases 4 / 5: state byte p +1426 with the speed band (spec +4216 / +4220) and the throttle p +1164.
uint8_t ThrottleHysteresis(const GuestRam& g, uint32_t p, uint32_t lo, uint32_t hi) {
    uint8_t s = g.U8(p + 1426);
    const uint32_t v = g.U32(p + 1340);
    if (s == 0) {
        if (FpuLe(hi, v) && FpuLe(kHalf, g.U32(p + 1164))) {
            s = 1;
            g.SetU8(p + 1426, 1);
        }
    } else if (FpuLt(v, lo) || FpuLt(g.U32(p + 1164), kTenth)) {
        g.SetU8(p + 1426, 0);
        s = 0;
    }
    return s;
}
} // namespace

void PhysActiveAero(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16);
    const uint8_t type = g.U8(spec + 4215);
    if (type == 0) return;
    const uint32_t p = car + 260;
    uint32_t target[2] = {0, 0};   // the 8 zeroed stack bytes (0x005a48d8)
    uint32_t channels = 1;
    const uint32_t lo = g.U32(spec + 4216), hi = g.U32(spec + 4220);
    switch (type) {
    case 1: {
        uint8_t s = g.U8(p + 1426);
        const uint32_t v = g.U32(p + 1340);
        if (s == 0) {
            if (FpuLe(hi, v)) {
                s = 1;
                g.SetU8(p + 1426, 1);
            }
        } else if (FpuLt(v, lo)) {
            g.SetU8(p + 1426, 0);
            s = 0;
        }
        if (s == 1) target[0] = kOne;
        break;
    }
    case 2:
        target[0] = WingRamp(g, g.U32(p + 1340), car);
        break;
    case 4: {
        channels = 2;
        if (ThrottleHysteresis(g, p, lo, hi) == 1) target[0] = kOne;
        uint8_t s = g.U8(p + 1427);
        const uint32_t a = Div(g.U32(p + 1364), 0x411cccccu);   // / 9.8
        if (s == 0) {
            if (FpuLe(kHalf, a)) {
                g.SetU8(p + 1427, 1);
                s = 1;
            } else if (FpuLe(a, 0xbf000000u)) {
                g.SetU8(p + 1427, 2);
                s = 2;
            }
        } else {
            const bool drop = s == 1 ? FpuLt(a, 0x3e4cccccu) : FpuLt(0xbe4cccccu, a);
            if (drop) {
                g.SetU8(p + 1427, 0);
                s = 0;
            }
        }
        if (s == 1) target[1] = kOne;
        else if (s == 2) target[1] = 0xbf800000u;
        break;
    }
    case 5:
        if (ThrottleHysteresis(g, p, lo, hi) == 1) target[0] = kOne;
        break;
    case 6: {
        const uint32_t v = g.U32(p + 1340), thr = g.U32(p + 1164);
        constexpr uint32_t kFast = 0x4031c71bu;   // 10 km/h in m/s
        const uint8_t s = g.U8(p + 1426);
        if (s == 1) {
            if (FpuLe(kFast, v) && FpuLe(kHalf, thr)) g.SetU8(p + 1426, 2);
            else if (FpuLt(v, lo)) g.SetU8(p + 1426, 0);
        } else if (s == 0) {
            if (FpuLe(kFast, v) && FpuLe(kHalf, thr)) g.SetU8(p + 1426, 2);
            else if (FpuLe(hi, v)) g.SetU8(p + 1426, 1);
        } else if (s == 2) {
            if (FpuLt(thr, kTenth)) g.SetU8(p + 1426, FpuLe(lo, v) ? 1 : 0);
            else if (FpuLt(v, 0x3f0e38e3u)) g.SetU8(p + 1426, 0);
        }
        const uint8_t now = g.U8(p + 1426);
        if (now == 2) target[0] = kOne;
        else if (now == 1) target[0] = 0x3e1d89d8u;
        break;
    }
    default:   // 3 and > 6: target 0 on channel 0
        break;
    }
    const uint32_t dt = g.U32(car + 1356);
    for (uint32_t k = 0; k < channels; ++k) {
        uint32_t rate = g.U32(g.U32(car + 16) + 4224);
        if (k == 1) rate = Add(rate, rate);
        const uint32_t at = p + 1428 + 4 * k;
        const uint32_t cur = g.U32(at), t = target[k];
        if (FpuLt(cur, t)) {
            const uint32_t x = Add(cur, Mul(rate, dt));
            g.SetU32(at, x);
            if (FpuLt(t, x)) g.SetU32(at, t);
        } else if (FpuLt(t, cur)) {
            const uint32_t x = Sub(cur, Mul(rate, dt));
            g.SetU32(at, x);
            if (FpuLt(x, t)) g.SetU32(at, t);
        }
    }
}

} // namespace gt4::game::physics
