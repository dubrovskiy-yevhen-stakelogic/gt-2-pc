#include "game/physics/pit_stop.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/raw.h"
#include "game/physics/pit_rebuild.h"
#include "game/physics/tyre_state.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kEntries = 0x00620478u;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

GeoCurve CurveAt(const GuestBytes& mem, uint32_t header) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurve{n, xs, ys};
}

// Timer value of the tyre model rebuild frame and the compound bytes car[+0x752] / [+0x753] (254 = keep, 255 = none).
constexpr uint16_t kRebuild = 645;

struct PitView {
    uint16_t flags, timer;  // timer after the decrement
    uint32_t mode;          // bit 0: front tyres (flag 0x40), bit 1: rear tyres (flag 0x80)
    bool fresh;             // a new compound is pending
};

// Mirrors the head of 0x0035c0b8: 0 = counter branch, 1 = refuel wait (no-op), 2 = timer branch.
int Classify(const uint8_t* c) {
    const uint32_t w = Ld(c, 0x5bc);
    if ((w & 0xffff0010u) == 0x02d10010u) return 0;
    if ((w & 0xffff0100u) == 0x005a0100u) return 1;
    return 2;
}

PitView View(const uint8_t* c) {
    PitView v{};
    v.flags = raw::Ld16(c, 0x5bc);
    v.timer = static_cast<uint16_t>(raw::Ld16(c, 0x5be) - 1);
    v.mode = (v.flags & 0x40) ? 1u : 0u;
    if (v.flags & 0x80) v.mode |= 2u;
    v.fresh = c[0x752] < 254 || c[0x753] < 254;
    return v;
}
} // namespace

void PhysPitRequest(const GuestBytes& mem, uint32_t car, uint8_t a, uint8_t b, uint8_t c3, uint8_t mode) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t cond = Ld(c, 4);
    const uint8_t idx = c[0x544];
    raw::St16(c, 0x750, 0);
    uint8_t* slot = mem.At(cond + 0xf910u + 4u * idx, 4);
    if (slot[0] == 1 && a == 254) return;
    slot[3] = c3;
    slot[1] = a;
    slot[2] = b;
    slot[0] = 1;
    const int8_t kind = static_cast<int8_t>(c[0x56a]);
    if (!((kind == 0 && mode == 1) || (kind == 1 && mode == 0))) return;
    // 0x003f1bd8(conductor, 10, idx, mode): request 10 into the per-car slot when idx is below the car count.
    if (static_cast<int32_t>(idx) >= static_cast<int32_t>(mem.U32(cond + 0xf8a0u))) return;
    uint8_t* req = mem.At(cond + 0xf8f8u + 4u * idx, 2);
    req[0] = 10;
    req[1] = mode;
}

void PhysWheelTyreReset(const GuestBytes& mem, uint32_t car, int64_t i) {
    uint8_t* c = mem.At(car, 0x10a0);
    uint8_t* w = c + 356 + 236 * static_cast<int32_t>(i);
    const uint8_t* t = mem.At(Ld(c, 4) + 4, 108);
    St(w, 80, kOne);
    St(w, 172, 0);
    w[177] = 0;
    w[176] = 0;
    St(w, 164, 0);
    St(w, 168, 0);
    if (t[104] != 0) {
        St(w, 172, Ld(t, 0));
        if (t[105] == 0) w[177] = FpuLt(Ld(w, 172), 0) ? 0xc1 : 0;
        St(w, 80, Sub(kOne, Ld(t, 4)));
    }
    if (t[105] != 0) {
        St(w, 168, Ld(t, 80));
        w[177] = FpuLt(Ld(t, 80), 0) ? 0xc1 : 0;
        St(w, 80, Mul(Ld(w, 80), Sub(kOne, Ld(t, 84))));
    }
    if (mem.U8(Ld(c, 0x10) + 50) == 4) {
        St(w, 168, 0);
        St(w, 80, kOne);
        St(w, 172, 0);
        w[177] = 0;
    }
}

void PhysTyreGripRescale(const GuestBytes& mem, uint32_t specAddress, uint64_t axles) {
    uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(kEntries + 84u * spec[0x30], 84);
    int first = 0, end = 6;
    if (axles == 1) end = 3;
    else if (axles == 2) first = 3;
    for (int s = first; s < end; ++s) {
        uint8_t* rec = spec + 1040 + 492 * s;
        if (FpuEq(Ld(rec, 0), 0)) continue;
        const int q = s / 3;
        const uint32_t x = Add(Mul(Ld(spec, 4160 + 4 * q), kHalf), Ld(spec, 836 + 88 * q));
        const uint32_t ratio = PhysLoadRatio(spec, entry, entry[12 + q], x);
        St(rec, 0, Mul(Ld(rec, 0), GeoCurveLinear(CurveAt(mem, specAddress + 1040u + 492u * s + 428u), ratio)));
    }
    spec[4170] = FpuEq(Ld(spec, 1048), Ld(spec, 2524)) ? 0 : 1;
}

bool PhysPitStopAccepts(const GuestBytes& mem, uint32_t car) { return PhysPitStopAccepts(mem, car, nullptr); }

bool PhysPitStop(const GuestBytes& mem, uint32_t car) { return PhysPitStop(mem, car, nullptr); }

bool PhysPitStopAccepts(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild) {
    const uint8_t* c = mem.At(car, 0x10a0);
    if (mem.missing()) return false;
    if (Classify(c) != 2) return true;
    const PitView v = View(c);
    if (!(v.mode != 0 && v.timer == kRebuild && v.fresh)) return true;
    return rebuild != nullptr && rebuild->Accepts(car);
}

bool PhysPitStop(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild) {
    if (!PhysPitStopAccepts(mem, car, rebuild)) return false;
    uint8_t* c = mem.At(car, 0x10a0);
    const int kind = Classify(c);
    if (kind == 0) {
        const int16_t n = static_cast<int16_t>(raw::Ld16(c, 0x750));
        if (n <= 0) return true;
        raw::St16(c, 0x750, static_cast<uint16_t>(n - 1));
        if (n - 1 == 0) PhysPitRequest(mem, car, 254, 254, 254, 255);
        return !mem.missing();
    }
    if (kind == 1) return true;
    const PitView v = View(c);
    raw::St16(c, 0x5be, v.timer);
    if (v.mode != 0) {
        const uint32_t cond = Ld(c, 4);
        const uint8_t idx = c[0x544];
        if (v.timer == kRebuild) {
            // Keep the current compound of an axle that is not being changed (byte 254).
            uint8_t* cur = mem.At(cond + 0xda20u + 8u * idx, 2);
            const uint8_t* fit = mem.At(cond + 0xfb20u + 2u * idx, 2);
            if (c[0x752] == 254) cur[0] = fit[0];
            if (c[0x753] == 254) cur[1] = fit[1];
            if (v.fresh) rebuild->Run(car, v.mode);   // 0x0035c244..0x0035c37c (pit_rebuild.h)
        }
        if (v.timer == 644 && v.fresh) {
            PhysTyreGripRescale(mem, Ld(c, 0x10), v.mode);
            c[0x753] = 0xff;
            c[0x752] = 0xff;
        }
        if (v.timer == 60) {
            const uint8_t* entry = mem.At(kEntries + 84u * mem.U8(Ld(c, 0x10) + 0x30), 84);
            for (int i = 0; i < entry[1]; ++i) {
                const uint16_t f = raw::Ld16(c, 0x5bc);
                const int8_t axle = static_cast<int8_t>(entry[60 + i]);
                bool hit;
                if (axle > 0) hit = (f & 0x40) != 0;
                else if (axle < 0) hit = (f & 0x80) != 0;
                else hit = (f & 0xc0) != 0;
                if (hit) PhysWheelTyreReset(mem, car, i);
            }
            raw::St16(c, 0x5bc, static_cast<uint16_t>(raw::Ld16(c, 0x5bc) & 0xff3f));
        }
    }
    if (v.timer == 59) raw::St16(c, 0x5bc, static_cast<uint16_t>(raw::Ld16(c, 0x5bc) | 0x200));
    return !mem.missing();
}

} // namespace gt4::game
