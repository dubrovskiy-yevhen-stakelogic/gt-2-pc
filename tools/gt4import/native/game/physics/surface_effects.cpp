#include "game/physics/surface_effects.h"

#include <cstring>
#include <utility>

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
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kFifth = 0x3e4ccccc, k128 = 0x43000000u,
                   k255 = 0x437f0000u, k256 = 0x43800000u;

inline int32_t Sext13(uint32_t w) { return static_cast<int32_t>(w << 19) >> 19; }
inline uint32_t Trunc(uint32_t f) { return FpuCvtWS(f); }

// cvt.s.w of an unsigned word as the compiler emits it (halve, convert, double for values >= 2^31).
uint32_t UnsignedToFloat(uint32_t v) {
    if (static_cast<int32_t>(v) >= 0) return FpuCvtSW(v);
    const uint32_t f = FpuCvtSW((v >> 1) | (v & 1));
    return Add(f, f);
}
} // namespace

uint32_t Vu0Random::Next() {
    const uint32_t bit = ((r >> 4) ^ (r >> 22)) & 1;   // VRNEXT (src/interp/vu0.cpp RandomNext)
    r = ((r << 1) | bit) & 0x7fffffu;
    vf1x = kOne | r;
    return Sub(vf1x, kOne);
}

uint32_t PackColor(uint32_t r, uint32_t g, uint32_t b, uint32_t a, uint32_t scale) {
    const uint32_t c[4] = {Mul(r, scale), Mul(g, scale), Mul(b, scale), Mul(a, k128)};
    uint32_t t[4];
    for (int k = 0; k < 4; ++k) t[k] = Trunc(FpuMin(Add(FpuMax(c[k], 0), kHalf), k255));
    return t[0] | (t[1] << 8) | (t[2] << 16) | (t[3] << 24);   // full words ORed, as 0x004aa0d0 does
}

int32_t EffectOldestParticle(const GuestBytes& mem, uint32_t mgr) {
    int32_t i = static_cast<int16_t>(mem.U16(mgr + 4));
    uint32_t best = 0x4b189680u;   // 9999999
    int32_t found = 0;
    for (int links = 0; i >= 0; ++links) {
        if (links > 65536) return -1;
        const uint32_t p = mem.U32(mgr) + 64u * static_cast<uint32_t>(i);
        const uint32_t key = Mul(mem.U32(p + 12), mem.U32(p + 16));
        const int32_t next = Sext13(mem.U32(p));
        if (FpuLt(key, best)) {
            best = key;
            found = i;
        }
        i = next;
    }
    return found;
}

bool EffectSpawnDust(const GuestBytes& mem, uint32_t mgr, const uint8_t* d, uint32_t slot, Vu0Random& rnd) {
    const uint32_t effect = mem.U32(0x006a3a00u + 4u * Ld(d, 4));   // class -> effect index
    const uint32_t env = mem.U32(mgr + 56);
    const uint32_t rec = env + 68u * effect;
    if (FpuLt(mem.U32(rec + 1244), 0x3c23d70au)) return true;
    {
        const uint32_t counter = mgr + 8 + 4u * effect;
        const uint32_t n = mem.U32(counter) + 1;
        mem.SetU32(counter, n);
        if (mem.U32(rec + 1296) < n) mem.SetU32(counter, 0);
    }
    uint32_t size = Ld(d, 44);
    if (FpuLe(size, 0x3a83126eu)) return true;
    int32_t index = static_cast<int16_t>(mem.U16(mgr + 6));
    if (index < 0) {
        index = EffectOldestParticle(mem, mgr);
        if (index < 0) return false;
    } else {
        const uint32_t p = mem.U32(mgr) + 64u * static_cast<uint32_t>(index);
        const uint32_t word = mem.U32(p);
        mem.SetU16(mgr + 6, static_cast<uint16_t>(Sext13(word)));
        mem.SetU32(p, (mem.U32(p) & 0xffffe000u) | (mem.U16(mgr + 4) & 0x1fffu));
        mem.SetU16(mgr + 4, static_cast<uint16_t>(index));
    }
    const uint32_t p = mem.U32(mgr) + 64u * static_cast<uint32_t>(index);
    {
        int32_t v = static_cast<int32_t>(Trunc(Mul(rnd.Next(), 0x41000000u)));
        if (!(v < 8)) v = 7;
        mem.SetU8(p + 2, static_cast<uint8_t>(v));
        const uint32_t k = mem.U32(0x006a3a60u + 4u * static_cast<uint32_t>(v));
        if (Ld(d, 0) & 1) mem.SetU8(p + 2, static_cast<uint8_t>(v | 0x20));
        size = Mul(size, k);
    }
    {
        const uint8_t b2 = mem.U8(p + 2);
        mem.SetU8(p + 3, static_cast<uint8_t>(effect));
        mem.SetU8(p + 2, static_cast<uint8_t>(b2 | ((static_cast<uint32_t>(index) & 3) << 6)));
    }
    {
        const uint32_t t = mem.U32(env + 2320);
        uint32_t f = Add(Mul(Ld(d, 24), Sub(kOne, t)), t);
        f = Mul(f, mem.U32(mgr + 64));
        const uint32_t col = rec + 1232;
        const uint32_t r = Mul(mem.U32(col), f), g = Mul(mem.U32(col + 4), f), b = Mul(mem.U32(col + 8), f);
        mem.SetU32(p + 4, PackColor(r, g, b, 0, k128));
    }
    mem.SetU32(p + 12, size);
    mem.SetU32(p + 8, Mul(mem.U32(rec + 1248), size));
    {
        const uint32_t f = Add(Mul(Sub(rnd.Next(), kFifth), 0x3e999999u), kOne);
        mem.SetU32(p + 24, Mul(mem.U32(rec + 1256), f));
    }
    const uint32_t rest = Sub(kOne, size);
    mem.SetU32(p + 20, Mul(rnd.Next(), 0x43b40000u));
    mem.SetU32(p + 16, Add(size, Mul(rest, mem.U32(rec + 1280))));
    {
        const uint32_t r = rnd.Next();
        const uint32_t limit = UnsignedToFloat(mem.U32(rec + 1296));
        uint32_t f = Add(Mul(r, Add(limit, kFifth)), kOne);
        if (FpuLe(k255, f)) f = k255;
        mem.SetU16(p + 28, static_cast<uint16_t>(Trunc(Mul(f, k256))));
    }
    mem.SetU8(p + 31, static_cast<uint8_t>(Trunc(Mul(rnd.Next(), 0x42800000u))));
    {
        const uint32_t r = rnd.Next();
        const uint32_t word = (mem.U32(p) & 0xffff1fffu) | ((slot & 7u) << 13);
        mem.SetU8(p + 30, static_cast<uint8_t>(Trunc(Mul(Add(Mul(Sub(r, kHalf), kFifth), kOne), k128))));
        mem.SetU32(p + 32, Ld(d, 8));
        mem.SetU32(p + 36, Ld(d, 12));
        mem.SetU32(p + 40, Ld(d, 16));
        mem.SetU32(p + 48, Ld(d, 28));
        mem.SetU32(p + 52, Ld(d, 32));
        mem.SetU32(p + 56, Ld(d, 36));
        mem.SetU32(p, word);
        mem.SetU32(p + 60, Ld(d, 40));
        const uint32_t dot = Add(Add(Mul(Ld(d, 28), Ld(d, 8)), Mul(Ld(d, 36), Ld(d, 16))), Ld(d, 40));
        mem.SetU32(p + 44, Div(FpuNeg(dot), Ld(d, 32)));
    }
    return true;
}

void EffectSpawnDebris(const GuestBytes& mem, uint32_t mgr, const uint8_t* d, const uint8_t* vel, Vu0Random& rnd) {
    const uint32_t slip = Mul(Sub(Ld(d, 56), Ld(d, 52)), Add(Mul(rnd.Next(), 0x3ee66666u), kHalf));
    const uint32_t speed = FpuLt(slip, 0) ? FpuNeg(slip) : slip;
    if (FpuLt(speed, 0x40000000u)) return;
    // 0x003c2710: pop a particle from the free list mgr[+8], set its vtable 0x006863a0, push it on mgr[+4].
    const uint32_t obj = mem.U32(mgr + 8);
    if (obj == 0) return;
    mem.SetU32(mgr + 8, mem.U32(obj));
    mem.SetU32(obj + 4, 0x006863a0u);
    mem.SetU32(obj, mem.U32(mgr + 4));
    mem.SetU32(mgr + 4, obj);

    const uint32_t heading = Add(Add(Ld(d, 20), Mul(rnd.Next(), 0x3f060a89u)), 0xbe860a89u);
    const uint32_t ch = LibmCos(heading), sh = LibmSin(heading);
    uint32_t nx = Add(Mul(Ld(d, 28), sh), Mul(Ld(d, 36), ch));
    uint32_t ny = Ld(d, 32);
    const uint32_t inv = FpuRsqrt(kOne, Add(Mul(nx, nx), Mul(ny, ny)), nullptr);
    ny = Mul(ny, inv);
    nx = Mul(nx, inv);
    uint32_t tilt = Add(Mul(rnd.Next(), 0x3e32b8b0u), 0xbfbde442u);
    if (FpuLt(slip, 0)) tilt = FpuNeg(tilt);
    const uint32_t ct = LibmCos(tilt), st = LibmSin(tilt);
    const uint32_t a = Sub(Mul(ct, nx), Mul(st, ny));
    const uint32_t b = Add(Mul(st, nx), Mul(ct, ny));
    const uint32_t keep = 0x3f599999u;
    uint8_t v[12], pos[12], spin[12];
    St(v, 4, Add(Mul(b, speed), Mul(Ld(vel, 4), keep)));
    St(v, 8, Add(Mul(Mul(a, ch), speed), Mul(Ld(vel, 8), keep)));
    St(v, 0, Add(Mul(Mul(a, sh), speed), Mul(Ld(vel, 0), keep)));
    for (int k = 0; k < 3; ++k) St(pos, 4 * k, Add(Ld(d, 8 + 4 * k), Mul(Sub(rnd.Next(), kHalf), kFifth)));
    St(spin, 0, Mul(Sub(rnd.Next(), kHalf), 0x41a00000u));
    St(spin, 4, Mul(Sub(rnd.Next(), kHalf), 0x41000000u));
    St(spin, 8, Mul(Sub(rnd.Next(), kHalf), 0x41a00000u));
    int32_t model = static_cast<int32_t>(Trunc(Mul(rnd.Next(), 0x41000000u)));
    if (!(model < 8)) model = 7;
    const uint32_t kind = mgr + 12 + 116u * static_cast<uint32_t>(model);
    // 0x0040aed0(obj, pos, vel, spin, normal4 = desc + 28, size = desc[24], kind)
    for (int k = 0; k < 3; ++k) mem.SetU32(obj + 20 + 4 * k, Ld(pos, 4 * k));
    for (int k = 0; k < 3; ++k) mem.SetU32(obj + 32 + 4 * k, Ld(v, 4 * k));
    for (int k = 0; k < 3; ++k) mem.SetU32(obj + 44 + 4 * k, Ld(spin, 4 * k));
    for (int k = 0; k < 3; ++k) mem.SetU32(obj + 56 + 4 * k, Ld(d, 28 + 4 * k));
    mem.SetU32(obj + 72, Ld(d, 24));
    mem.SetU32(obj + 76, kind);
    mem.SetU32(obj + 68, Ld(d, 40));
    mem.SetU32(obj + 68, Add(Ld(d, 40), mem.U32(kind + 20)));
    const uint32_t kTwoPi = 0x40c90fdau;
    mem.SetU32(obj + 8, Mul(rnd.Next(), kTwoPi));
    mem.SetU32(obj + 12, Mul(rnd.Next(), kTwoPi));
    mem.SetU32(obj + 16, Mul(rnd.Next(), kTwoPi));
}

bool EffectWheel(const GuestBytes& mem, uint32_t car, int32_t i, const uint8_t* pos, const uint8_t* vel, Vu0Random& rnd) {
    const uint8_t* w = mem.At(car + 356 + 236u * static_cast<uint32_t>(i), 236);
    const uint8_t* contact = mem.At(car + 0x7b8 + 52u * static_cast<uint32_t>(i), 52);
    uint8_t d[64] = {};
    St(d, 0, static_cast<uint32_t>(i));
    St(d, 4, w[137]);
    St(d, 24, Ld(contact, 20));
    St(d, 44, Ld(w, 188));
    St(d, 20, Add(mem.U32(car + 0x674), Ld(w, 0)));
    for (int k = 0; k < 3; ++k) St(d, 8 + 4 * k, Ld(pos, 4 * k));
    for (int k = 0; k < 4; ++k) St(d, 28 + 4 * k, Ld(contact, 28 + 4 * k));
    St(d, 48, Ld(w, 56));
    St(d, 52, Ld(w, 40));
    St(d, 56, Ld(w, 32));
    St(d, 40, Sub(Ld(d, 40), Mul(Ld(d, 32), 0x3d4ccccc)));
    const uint32_t owner = mem.U32(car + 8);
    const uint32_t dust = mem.U32(owner + 8);
    if (dust != 0 && !EffectSpawnDust(mem, dust, d, mem.U8(car + 0x544), rnd)) return false;
    if (contact[51] & 0x20) {
        const uint32_t debris = mem.U32(owner + 16);
        if (debris != 0) EffectSpawnDebris(mem, debris, d, vel, rnd);
    }
    return true;
}

bool PhysSurfaceEffects(const GuestBytes& mem, uint32_t car, Vu0Random& rnd) {
    const uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x40);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    uint8_t vel[12];
    St(vel, 0, Ld(c, 0x648));
    St(vel, 4, Ld(c, 0x650));
    St(vel, 8, FpuNeg(Ld(c, 0x64c)));
    uint8_t pos[12];
    if (spec[50] == 6) {
        for (int a = 0; a < 2; ++a) {
            int w0 = entry[12 + a];
            int w1 = entry[36 + w0];
            // The pair index entry[36 + w] is used as is (127 reaches past the car object), so read through mem.
            if (FpuLt(mem.U32(car + 0x7cc + 52u * w0), mem.U32(car + 0x7cc + 52u * w1))) std::swap(w0, w1);
            const uint8_t* p = mem.At(car + 356 + 236u * w0, 236);
            const uint8_t* q = mem.At(car + 356 + 236u * w1, 236);
            const uint32_t y = Mul(Add(Ld(p, 16), Ld(q, 16)), kHalf);
            const uint32_t x = Mul(Add(Ld(p, 12), Ld(q, 12)), kHalf);
            const uint32_t h = Mul(Add(Ld(p, 140), Ld(q, 140)), kHalf);
            St(pos, 4, h);
            St(pos, 0, Add(Ld(c, 0x104), x));
            St(pos, 8, FpuNeg(Add(Ld(c, 0x108), y)));
            if (!EffectWheel(mem, car, w0, pos, vel, rnd)) return false;
        }
    } else {
        for (int i = 0; i < entry[1]; ++i) {
            const uint8_t* w = c + 356 + 236 * i;
            St(pos, 4, Ld(w, 140));
            St(pos, 0, Add(Ld(c, 0x104), Ld(w, 12)));
            St(pos, 8, FpuNeg(Add(Ld(c, 0x108), Ld(w, 16))));
            if (!EffectWheel(mem, car, i, pos, vel, rnd)) return false;
        }
    }
    return !mem.missing();
}

} // namespace gt4::game
