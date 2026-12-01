#include "game/physics/ev_drive.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/raw.h"
#include "game/physics/engine.h"
#include "game/physics/engine_speed.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t Abs(uint32_t a) { return FpuLt(a, 0) ? FpuNeg(a) : a; }

constexpr uint32_t kOne = 0x3f800000u, k60 = 0x42700000u, kTwoPi = 0x40c90fdau, kKw = 0x38dbc307u,
                   kRad = 0x3dd6774eu, k35 = 0x40600000u;

// rad/s -> rpm as the code computes it (* 60 / 2pi).
inline uint32_t ToRpm(uint32_t w) { return Div(Mul(w, k60), kTwoPi); }
// torque * rpm * 2pi / 60000 (kW).
inline uint32_t Power(uint32_t t, uint32_t w) { return Mul(Mul(t, ToRpm(w)), kKw); }

uint32_t CurveBinaryAt(const GuestBytes& mem, uint32_t header, uint32_t x) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurveBinary(GeoCurve{n, xs, ys}, x);
}

uint32_t CurveA(uint32_t x) {   // 0x00367eb8
    if (FpuLt(x, 0x44960000u)) return 0x43c7eb83u;
    if (FpuLt(x, 0x44bb8000u)) return Div(0x48e90b72u, x);
    if (FpuLt(x, 0x45b86000u))
        return Div(Mul(Mul(Sub(0x42880000u, Mul(Sub(x, 0x44bb8000u), 0x3aca90dfu)), 0x44330cccu), 0x411ccccc), x);
    if (FpuLt(x, 0x45cb2000u)) return Mul(Div(Sub(0x45cb2000u, x), 0x44160000u), 0x42919c07u);
    return 0;
}

uint32_t CurveB(uint32_t x) {   // 0x00367dd0
    if (FpuLt(x, 0x43c80000u)) return 0x43aeee12u;
    if (FpuLt(x, 0x44820000u)) return Sub(0x43aeee12u, Mul(Sub(x, 0x43c80000u), 0x3d93b49bu));
    if (FpuLt(x, 0x45af0000u)) return Div(0x489a3884u, x);
    if (FpuLt(x, 0x45bb8000u)) return Mul(Div(Sub(0x45bb8000u, x), 0x43c80000u), 0x42619a5au);
    return 0;
}
} // namespace

uint32_t PhysMotorLimit(const uint8_t* spec, uint32_t w) {
    const uint32_t rpm = Abs(ToRpm(w));
    return spec[583] == 3 ? CurveA(rpm) : CurveB(rpm);
}

uint32_t PhysEvDrive(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint32_t dt = Ld(c, 0x54c);
    const uint32_t idle = Mul(FpuCvtSW(raw::Ld16(spec, 514)), kRad);   // f28
    const bool clutchOpen = FpuEq(Ld(c, 0x618), 0);                    // sp12
    bool motorOn = false;                                              // sp4
    bool slowMotor = false;                                            // sp8
    uint32_t shaft = Mul(Ld(c, 0x630 + 4 * drive[3]), Ld(drive, 64 + 4 * c[0x624]));   // f25
    if (c[0x624] == 0) shaft = FpuNeg(shaft);
    const bool braking = clutchOpen && FpuLt(0x3f4ccccc, Ld(c, 0x590)) && FpuLt(0, Ld(c, 0x58c));   // s4
    {
        const uint32_t level = Add(Mul(Ld(c, 0x78c), 0x41000000u), 0x3f000000u);
        const uint8_t s = c[0x791];
        if (s == 1) {
            if (FpuLe(0x40d99999u, level)) c[0x791] = 0;
            else if (FpuLt(level, 0x3fc00000u)) c[0x791] = 2;
        } else if (s == 0) {
            if (FpuLt(level, 0x40c66666u)) c[0x791] = 1;
        } else if (s == 2) {
            if (FpuLe(0x40200000u, level)) c[0x791] = 1;
        }
    }
    const uint8_t state = c[0x791];
    const bool limited = state != 0, empty = state == 2;   // s7, s5
    const uint32_t v = Ld(c, 0x640);
    const bool hybrid = drive[19] == 3 && FpuLe(0x3ce38e37u, v) && c[0x624] != 0;   // s3
    uint32_t engine = 0, assist = 0;                                                 // f30, f23
    if (hybrid) {
        const uint32_t pedal = Ld(c, 0x598), cut = 0x3dccccccu;
        const bool up = FpuLe(cut, pedal);
        const uint32_t g = CurveBinaryAt(mem, up ? 0x00620c80u : 0x00620c90u, v);
        engine = Div(Mul(g, Sub(pedal, cut)), Sub(up ? kOne : 0, cut));
        if (!FpuLe(engine, 0)) {
            const uint32_t p = Mul(Mul(Ld(c, 0x5ec), ToRpm(Ld(c, 0x600))), kKw);
            if (FpuLt(p, engine)) {
                uint32_t sub = 0;
                if (!FpuLt(v, 0)) sub = FpuLt(v, 0x40b1c71bu) ? Mul(v, 0x40900001u) : 0x41c80000u;
                assist = Sub(engine, sub);
                if (FpuLt(assist, 0)) assist = 0;
            } else {
                assist = engine;
            }
        }
    }
    const uint32_t blend = PhysLowSpeedBlend(c + 260, Ld(c, 0x598), v);   // f31
    uint32_t demand;                                                       // f20
    if (FpuLt(0, Ld(c, 0x590)) && !clutchOpen) {
        uint32_t s = Mul(Abs(shaft), 0x3cc391d3u);
        if (FpuLt(kOne, s)) s = kOne;
        demand = Mul(Mul(FpuNeg(Ld(c, 0x590)), 0x40800000u), s);
        if (FpuLt(demand, 0xbf800000u)) demand = 0xbf800000u;
    } else {
        demand = blend;
        if (FpuLt(shaft, 0)) {
            uint32_t s = Mul(Sub(kOne, Div(shaft, 0xc3517082u)), 0x40800000u);
            if (FpuLt(kOne, s)) s = kOne;
            else if (FpuLt(s, 0)) s = 0;
            demand = Mul(blend, s);
        }
    }
    uint32_t motor;   // f26
    if (FpuLt(demand, 0) && FpuLt(shaft, kRad) && FpuLt(0xbdd6774eu, shaft)) motor = 0;
    else motor = Mul(PhysMotorLimit(spec, shaft), demand);
    if (braking || c[0x5c0] != 0 || hybrid) motor = 0;
    uint32_t motorPower = Mul(Mul(motor, ToRpm(shaft)), kKw);   // f24
    if (FpuLt(shaft, 0)) motorPower = FpuNeg(motorPower);
    bool flagCharge = !braking && FpuLt(0, motor);              // sp16
    bool flagRegen = FpuLt(motor, 0) && !clutchOpen;            // s8
    bool flagUse = false;                                       // sp20
    const uint32_t maxW = drive[19] == 3 ? 0x4402e651u : drive[19] == 2 ? 0x43eb9e92u : 0x43d17082u;   // f21
    const uint32_t pedalGear = c[0x624] == 1 ? Ld(c, 0x598) : 0;
    uint32_t floor = 0xc2d17082u, slope = 0;   // f27, f29
    bool coast = false;                        // s6
    uint32_t target;                           // f20
    if (braking) {
        target = maxW;
        coast = true;
    } else if (FpuLt(v, 0)) {
        target = 0;
    } else {
        const bool fast = !FpuLt(v, 0x419b8e38u);
        if (!fast && !hybrid && FpuLt(motorPower, 0x41200000u)) {
            target = 0;
        } else if (hybrid) {
            target = CurveBinaryAt(mem, 0x00620ca0u, assist);
            if (FpuLt(maxW, target)) target = maxW;
        } else {
            target = Mul(maxW, pedalGear);
        }
    }
    if (FpuLe(0x419b8e38u, v) && FpuLt(target, 0x42d17082u)) {
        target = 0x42d17082u;
        if (limited) {
            coast = true;
            slope = target;
        } else {
            floor = 0x42d388acu;
        }
    }
    if (FpuLt(target, idle) && !empty) {
        target = 0;
        if (FpuEq(Ld(c, 0x58c), 0)) floor = 0x42d388acu;
    }
    if (FpuLt(Ld(c, 0x600), floor)) slowMotor = true;
    if (limited && !braking) {
        slope = empty ? 0x43517082u : 0x42d17082u;
        const uint32_t old = target;
        if (FpuLt(target, idle)) coast = true;
        target = Add(target, slope);
        if (FpuLt(maxW, target)) {
            target = maxW;
            if (!empty) slope = Sub(target, old);
        }
        slowMotor = false;
    }
    uint32_t want = Add(target, Mul(Sub(target, shaft), 0x40200000u));   // f21
    uint32_t store = Ld(c, 0x788);                                        // f22
    {
        const uint32_t hi = drive[19] == 3 ? 0x4482e651u : 0x442a2b69u;
        const uint32_t lo = drive[19] == 3 ? 0xc482e651u : 0xc42a2b69u;
        bool clipped = false;
        if (FpuLt(hi, want)) {
            want = hi;
            clipped = true;
        } else if (FpuLt(want, lo)) {
            want = lo;
            clipped = true;
        }
        if (clipped) {
            target = Add(shaft, Div(Sub(want, shaft), k35));
            if (FpuLt(target, idle)) target = 0;
        }
    }
    uint32_t rate = 0;
    {
        const uint32_t w = Ld(c, 0x600);
        if ((FpuLt(w, idle) && FpuLe(idle, target)) || (FpuLe(w, idle) && FpuEq(target, 0))) rate = 0x45a39fe5u;
    }
    if (FpuLt(store, want)) {
        if (FpuEq(rate, 0)) rate = 0x4482e651u;
        store = Add(store, Mul(rate, dt));
        if (FpuLt(want, store)) store = want;
    } else if (FpuLt(want, store)) {
        if (FpuEq(rate, 0)) rate = 0x4402e651u;
        store = Sub(store, Mul(rate, dt));
        if (FpuLt(store, want)) store = want;
    }
    St(c, 0x788, store);
    St(c, 0x600, Add(shaft, Div(Sub(store, shaft), k35)));
    if (FpuLe(idle, Ld(c, 0x600))) motorOn = true;
    uint32_t torque, power;   // f21, f20
    if (motorOn && !slowMotor) {
        uint32_t x = kOne;
        if (!hybrid) {
            x = Add(Div(target, 0x43d17082u), 0);
            if (FpuLt(kOne, x)) x = kOne;
        }
        torque = PhysEngineTorque(c, spec, x);
        if (!hybrid && FpuLt(Mul(blend, torque), 0)) torque = 0;
        power = Power(torque, Ld(c, 0x600));
    } else {
        torque = 0;
        power = 0;
    }
    if (hybrid) motorPower = Sub(engine, power);
    {
        // 0x00368128(car, w, p): energy use for power p at shaft speed w.
        const uint32_t w = Ld(c, 0x600);
        uint32_t use = 0;
        if (!FpuLt(w, idle) && !FpuLe(power, 0))
            use = Mul(power, CurveBinaryAt(mem, spec[583] == 1 ? 0x00620ba8u : 0x00620bf8u, ToRpm(w)));
        St(c, 0x5c4, Add(Ld(c, 0x5c4), Mul(use, dt)));
    }
    uint32_t net = 0, spare = 0;   // f22, f4
    if (FpuLt(0, power)) {
        if (coast) {
            if (hybrid) {
                net = power;
                torque = 0;
                power = 0;
            } else {
                spare = torque;
                torque = 0;
            }
        } else if (hybrid) {
            net = Div(Mul(power, slope), Ld(c, 0x600));
            if (FpuLt(power, net)) net = power;
            else if (FpuLt(net, 0)) net = 0;
            power = Sub(power, net);
        } else {
            spare = Div(Mul(torque, slope), Ld(c, 0x600));
            if (FpuLt(torque, spare)) spare = torque;
            else if (FpuLt(spare, 0)) spare = 0;
            torque = Sub(torque, spare);
            spare = Add(spare, Div(torque, k35));
        }
        if (hybrid) motorPower = Add(motorPower, net);
        else if (FpuLt(0, spare)) net = Power(spare, Ld(c, 0x600));
    }
    if (motorOn && !coast) {
        if (hybrid) {
            const uint32_t rpm = ToRpm(shaft);
            torque = FpuLt(rpm, 0x42c80000u) ? 0 : Div(power, Mul(rpm, kKw));
        } else {
            torque = Div(Mul(torque, 0x40200000u), k35);
        }
    }
    if (hybrid) {
        if (FpuLt(0, net)) flagUse = true;
        if (FpuLt(0, engine) && FpuLt(0, power)) flagUse = true;
    } else if (FpuLt(0, spare)) {
        flagUse = true;
    }
    if (empty && FpuLt(net, motorPower)) {
        motor = Mul(motor, Abs(Div(net, motorPower)));
        motorPower = net;
    }
    if (hybrid) {
        const uint32_t lim = PhysMotorLimit(spec, shaft);
        const uint32_t rpm = ToRpm(shaft);
        const uint32_t k = Mul(rpm, kKw);
        const uint32_t cap = Abs(Mul(lim, k));
        if (FpuLt(cap, motorPower)) {
            motorPower = cap;
            motor = lim;
        } else if (FpuLt(motorPower, FpuNeg(cap))) {
            motorPower = FpuNeg(cap);
            motor = FpuNeg(lim);
        } else if (FpuLt(0xbdd6774eu, rpm) && FpuLt(rpm, kRad)) {
            motor = FpuLe(0, motorPower) ? lim : FpuNeg(lim);
        } else {
            motor = Div(motorPower, k);
        }
    }
    net = Sub(net, motorPower);
    {
        const uint32_t cap = drive[19] == 3 ? 0x43fa0000u : 0x43890000u;
        net = Div(Mul(dt, Div(Mul(net, 0x447a0000u), cap)), 0x46b6d000u);   // charge delta (also drives the flags)
        const uint32_t ch = Add(Ld(c, 0x78c), net);
        St(c, 0x78c, ch);
        if (FpuLt(kOne, ch)) St(c, 0x78c, kOne);
        else if (FpuLt(ch, 0)) St(c, 0x78c, 0);
    }
    if (hybrid) {
        if (!braking && FpuLt(0, motorPower)) flagCharge = true;
        if (FpuLt(motorPower, 0) && !clutchOpen) flagRegen = true;
    }
    motorOn = motorOn && !slowMotor;
    c[0x790] = 0;
    if (braking) {
        c[0x790] = 1;
    } else if (motorOn && !coast && FpuLt(0, torque) && FpuLt(0, engine)) {
        flagCharge = true;
        c[0x790] = 1;
    }
    if (braking || flagCharge) c[0x790] |= 4;
    else if (flagRegen && FpuLt(engine, 0)) c[0x790] |= 2;
    if (flagUse || c[0x791] != 0) c[0x790] |= 8;
    if (FpuLt(0, net)) c[0x790] |= 0x10;
    else if (FpuLt(net, 0)) c[0x790] |= 0x20;
    return Add(torque, motor);
}

} // namespace gt4::game
