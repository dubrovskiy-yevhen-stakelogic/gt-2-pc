#include "game/physics/player_input.h"

#include <cstring>
#include <stdexcept>

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/physics/ai_driver.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"
#include "game/physics/gearbox.h"
#include "game/physics/steering.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t Neg(uint32_t a) { return FpuNeg(a); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return FpuLe(a, b); }
inline bool Eq(uint32_t a, uint32_t b) { return FpuEq(a, b); }
inline uint32_t I2F(int32_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); }

constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u, kZero = 0;
constexpr uint32_t kInv4096 = 0x39800000u;
constexpr uint32_t kSpecEntries = 0x00620478u;   // 0x00359510: spec[+0x30] * 0x54 + table
constexpr uint32_t kPhys = 0x00620000u;          // tuning block (lui 0x62)
constexpr uint32_t kAssist = 0x00840000u;        // assist block (lui 0x84)

int32_t S8(const GuestRam& g, uint32_t a) { return static_cast<int8_t>(g.U8(a)); }
uint32_t G(const GuestRam& g, uint32_t off) { return g.U32(kPhys + off); }
uint32_t A(const GuestRam& g, uint32_t off) { return g.U32(kAssist + off); }

GeoCurve CurveAt(const GuestRam& g, uint32_t c) { return GeoCurve{g.S16(c), g.At(g.U32(c + 4)), g.At(g.U32(c + 8))}; }

// 0x00345fd0(stream, n): Elias-gamma style length code of n - 1.
void WriteGamma(const GuestRam& g, uint32_t st, uint32_t a1) {
    uint64_t s0 = a1 == 0 ? 0 : static_cast<uint64_t>(a1 - 1u);
    uint32_t s1 = 0;
    if (s0 != 0) {
        uint64_t v = 1;
        s1 = 1;
        for (;;) {
            s0 -= v;
            v = uint64_t{1} << (s1 & 63);
            if (s0 < v) break;
            ++s1;
        }
    }
    BitWrite(g, st, ~uint64_t{0}, s1);
    BitWrite(g, st, 0, 1);
    BitWrite(g, st, s0, s1);
}

// 0x00346080(stream, d): signed delta code (3-bit length / 2, sign, magnitude).
void WriteDelta(const GuestRam& g, uint32_t st, int32_t d) {
    uint64_t s3 = 0;
    int32_t s0 = d;
    if (s0 < 0) {
        s0 = static_cast<int32_t>(0u - static_cast<uint32_t>(s0));
        s3 = 1;
    }
    int32_t s1 = 1;
    if (!(s0 < 2)) {
        int32_t v = 2;
        s1 = 3;
        for (;;) {
            s0 = static_cast<int32_t>(static_cast<uint32_t>(s0) - static_cast<uint32_t>(v));
            v = static_cast<int32_t>(1u << (s1 & 31));
            if (s0 < v) break;
            s1 += 2;
        }
    }
    BitWrite(g, st, static_cast<uint64_t>(static_cast<int64_t>(s1 >> 1)), 3);
    BitWrite(g, st, s3, 1);
    BitWrite(g, st, static_cast<uint64_t>(static_cast<int64_t>(s0)), static_cast<uint32_t>(s1));
}

// 0x005f49a8 / 0x005f49f0 / 0x005f4a38(stream, dst, src): delta of an u8 / s8 / s16 field, then dst = src.
void Delta8u(const GuestRam& g, uint32_t st, uint32_t dst, uint32_t src) {
    WriteDelta(g, st, static_cast<int32_t>(g.U8(src)) - static_cast<int32_t>(g.U8(dst)));
    g.SetU8(dst, g.U8(src));
}
void Delta8s(const GuestRam& g, uint32_t st, uint32_t dst, uint32_t src) {
    WriteDelta(g, st, S8(g, src) - S8(g, dst));
    g.SetU8(dst, g.U8(src));
}
void Delta16(const GuestRam& g, uint32_t st, uint32_t dst, uint32_t src) {
    WriteDelta(g, st, static_cast<int32_t>(g.S16(src)) - static_cast<int32_t>(g.S16(dst)));
    g.SetU16(dst, g.U16(src));
}

// 0x00368548($f12 throttle, $f13 speed): creep throttle blend.
uint32_t CreepBlend(uint32_t f12, uint32_t f13) {
    const uint32_t k = 0x40855554u;
    uint32_t t = Div(Sub(k, f13), k);
    if (Lt(t, kZero)) t = kZero;
    t = Mul(t, 0x3e999999u);
    return Add(t, Mul(Sub(kOne, t), f12));
}

// sqrt(p[+1340]^2 + p[+1344]^2)
uint32_t PlanarSpeed(const GuestRam& g, uint32_t p) {
    const uint32_t a = g.U32(p + 1340), b = g.U32(p + 1344);
    return FpuSqrt(Add(Mul(a, a), Mul(b, b)), nullptr);
}

// The drift-angle term shared by 0x00348850 / 0x00349418: atan2(-(p1344 - (p1404 + p1596 * k) * spec16), p1340).
uint32_t SlipAtan(const GuestRam& g, uint32_t p, uint32_t spec, uint32_t k) {
    const uint32_t f0 = Mul(Add(g.U32(p + 1404), Mul(g.U32(p + 1596), k)), g.U32(spec + 16));
    return LibmAtan2(Neg(Sub(g.U32(p + 1344), f0)), g.U32(p + 1340));
}
} // namespace

void BitWrite(const GuestRam& g, uint32_t w, uint64_t a1, uint32_t a2) {
    uint32_t t1 = g.U32(w + 4);
    uint64_t t0 = g.U8(w + 8);
    int32_t a3 = static_cast<int32_t>(g.U32(w + 12));
    a1 <<= (64u - a2) & 63u;
    while (a2 != 0) {
        const int32_t v0 = 8 - a3;
        const int32_t n = v0 < static_cast<int32_t>(a2) ? v0 : static_cast<int32_t>(a2);
        const uint64_t v1 = a1 >> (static_cast<uint32_t>(a3 + 56) & 63u);
        t0 |= v1;
        a3 += n;
        a2 -= static_cast<uint32_t>(n);
        if (a3 == 8) {
            g.SetU8(t1, static_cast<uint8_t>(t0));
            ++t1;
            t0 = 0;
            a3 = 0;
        }
        a1 <<= static_cast<uint32_t>(n) & 63u;
    }
    if (a3 != 0) g.SetU8(t1, static_cast<uint8_t>(t0));
    g.SetU32(w + 12, static_cast<uint32_t>(a3));
    g.SetU32(w + 4, t1);
    g.SetU8(w + 8, static_cast<uint8_t>(t0));
}

void InputRecordClose(const GuestRam& g, uint32_t st) {
    if (g.U32(st + 56) == 0 && g.U32(st + 60) != 0) {
        WriteGamma(g, st, g.U32(st + 68));
        WriteGamma(g, st, 1);
        const uint32_t w = g.U32(st + 72);
        g.SetU32(w, g.U32(st + 64));
        g.SetU32(w + 4, g.U32(st + 4) - g.U32(st + 0) + 8u);
    }
    g.SetU32(st + 56, 1);
}

uint64_t BitRead(const GuestRam& g,uint32_t st,uint32_t bits) {
    uint32_t pointer=g.U32(st+4), remaining=g.U32(st+12);
    uint64_t byte=g.U8(st+8),value=0;
    if(remaining>8 || bits>64) throw std::logic_error("Invalid replay bit reader state");
    while(bits) {
        if(!remaining) { byte=g.U8(pointer++); remaining=8; }
        const uint32_t n=remaining<bits ? remaining:bits;
        value=(value<<n)|(byte>>(8-n)); byte=(byte<<n)&255;
        bits-=n; remaining-=n;
    }
    g.SetU32(st+12,remaining); g.SetU32(st+4,pointer); g.SetU8(st+8,static_cast<uint8_t>(byte));
    return value;
}
void InputRecordsClose(const GuestRam& g,uint32_t organization) {
    const uint32_t list=g.U32(organization+0x60);
    for(uint32_t i=0;i<g.U32(list);++i) {
        const uint32_t entry=g.U32(g.U32(g.U32(organization+0x60)+8)+i*4);
        const uint32_t controller=g.U32(entry+0x343c);
        if(g.U32(controller+460)) InputRecordClose(g,controller+220);
    }
}
uint32_t InputReadGamma(const GuestRam& g,uint32_t st) {
    uint32_t count=0;
    while(BitRead(g,st,1)) {
        if(++count>63) throw std::logic_error("Replay gamma code exceeds 64 bits");
    }
    return static_cast<uint32_t>(BitRead(g,st,count))+(1u<<(count&31));
}
uint32_t InputReadDelta(const GuestRam& g,uint32_t st) {
    const uint32_t length=static_cast<uint32_t>(BitRead(g,st,3));
    const bool negative=BitRead(g,st,1)!=0;
    const uint32_t value=static_cast<uint32_t>(BitRead(g,st,length*2+1))+g.U32(0x620218+length*4);
    return negative ? 0u-value:value;
}
void InputPlayback(const GuestRam& g,uint32_t st,uint32_t record) {
    if(!g.U32(st+56)) {
        const uint32_t frame=g.U32(st+64)+1; g.SetU32(st+64,frame);
        if(frame<g.U32(g.U32(st+72))) {
            const int32_t previous=g.S16(st+28);
            int32_t predicted=static_cast<int32_t>(static_cast<uint32_t>(previous)*2-g.U32(st+20));
            g.SetU32(st+20,static_cast<uint32_t>(previous));
            if(previous>=16 || previous<=-16) {
                if(predicted < -4096) predicted=-4096;
                if(predicted > 4096) predicted=4096;
                g.SetU16(st+28,static_cast<uint16_t>(predicted));
            }
            uint32_t left=g.U32(st+68);
            if(!left) {
                const uint32_t flags=InputReadGamma(g,st)-1;
                const auto byte=[&](uint32_t offset) { g.SetU8(st+offset,static_cast<uint8_t>(g.U8(st+offset)+InputReadDelta(g,st))); };
                const auto half=[&](uint32_t offset) { g.SetU16(st+offset,static_cast<uint16_t>(g.U16(st+offset)+InputReadDelta(g,st))); };
                if(flags&0x100) byte(24); if(flags&0x80) byte(25); if(flags&0x10) byte(26);
                if(flags&2) half(28); if(flags&1) byte(31); if(flags&4) half(32); if(flags&8) half(34);
                if(flags&0x40) half(36); if(flags&0x20) half(38);
                if(flags&0x200) {
                    const int32_t count=static_cast<int32_t>(InputReadGamma(g,st)-1);
                    if(count>16) throw std::logic_error("Replay command count exceeds record");
                    g.SetU8(st+27,static_cast<uint8_t>(count));
                    for(int32_t k=0;k<count;++k) byte(40+static_cast<uint32_t>(k));
                }
                left=InputReadGamma(g,st); g.SetU32(st+68,left);
            }
            g.SetU32(st+68,left-1);
        } else {
            for(uint32_t i=0;i<32;i+=4) g.SetU32(st+24+i,0);
            g.SetU32(st+56,1);
        }
    }
    uint8_t copy[32]; std::memcpy(copy,g.At(st+24),32);
    for(uint32_t i=0;i<32;++i) g.SetU8(record+i,copy[i]);
}
void InputPlaybackSeek(const GuestRam& g,uint32_t st,int32_t frames,bool relative) {
    if(!relative) {
        g.SetU32(st+12,0); g.SetU32(st+4,g.U32(st)); g.SetU8(st+8,0);
        for(uint32_t offset:{60u,56u,64u,68u,20u}) g.SetU32(st+offset,0);
        for(uint32_t i=0;i<32;i+=4) g.SetU32(st+24+i,0);
        if(!g.U32(st+72)) g.SetU32(st+56,1);
    }
    // The original copies each decoded record to a dead stack local. Aliasing the output with the
    // stream's record leaves the same persistent state and needs no product guest-stack storage.
    for(int32_t i=0;i<frames;++i) InputPlayback(g,st,st+24);
}
bool InputControllerAccepts(const GuestRam& g,uint32_t controller) {
    if(!g.U32(controller+460)) return true;
    const bool replay=g.U32(controller+456)!=0;
    const uint32_t slot=g.U32(controller+208)+(replay ? 56:64);
    if(g.S16(slot) || g.U32(slot+4)!=(replay ? 0x426e58u:0x426e80u)) return false;
    const uint32_t st=controller+220;
    if(!g.U32(st+56) && g.U32(st+12)>(replay ? 8u:7u)) return false;
    return true;
}
void InputController(const GuestRam& g,uint32_t controller,uint32_t output,uint32_t request) {
    if(!InputControllerAccepts(g,controller)) throw std::logic_error("Unsupported input controller");
    for(uint32_t i=0;i<32;i+=4) g.SetU32(output+i,0);
    if(!g.U32(controller+460)) return;
    const uint32_t rec=controller+336;
    if(g.U32(controller+456)) {
        if(!g.U32(controller+464)) InputPlayback(g,controller+220,rec);
    } else {
        if(request) {
            const int32_t count=static_cast<int8_t>(g.U8(request+3));
            if(count<0 || count>16) throw std::logic_error("Controller request exceeds record");
            g.SetU8(rec+3,static_cast<uint8_t>(count));
            if(count) std::memmove(g.At(rec+16),g.At(request+16),static_cast<size_t>(count));
        }
        InputRecord(g,controller+220,rec);
    }
    uint8_t copy[32]; std::memcpy(copy,g.At(rec),32);
    for(uint32_t i=0;i<32;++i) g.SetU8(output+i,copy[i]);
}

void InputRecord(const GuestRam& g, uint32_t st, uint32_t rec) {
    if (g.U32(st + 56) == 0) {
        {   // 0x00345c38: steer prediction 2 * prev - prevprev
            const int32_t a0 = g.S16(st + 28);
            const int32_t a1 = static_cast<int32_t>(g.U32(st + 20));
            int32_t d = static_cast<int32_t>(static_cast<uint32_t>(a0) * 2u - static_cast<uint32_t>(a1));
            const int32_t mag = a0 < 0 ? -a0 : a0;
            g.SetU32(st + 20, static_cast<uint32_t>(a0));
            if (!(mag < 16)) {
                const bool below = d < -4096, inRange = d < 4097;
                if (below) d = -4096;
                if (!inRange) d = 4096;
                g.SetU16(st + 28, static_cast<uint16_t>(d));
            }
        }
        g.SetU32(st + 60, 1);
        uint32_t s0 = 0;
        if (g.U8(st + 24) != g.U8(rec + 0)) s0 = 0x100;
        if (g.U8(st + 25) != g.U8(rec + 1)) s0 |= 0x80;
        if (g.U8(st + 26) != g.U8(rec + 2)) s0 |= 0x10;
        if (g.U16(st + 28) != g.U16(rec + 4)) s0 |= 0x2;
        if (g.U8(st + 31) != g.U8(rec + 7)) s0 |= 0x1;
        if (g.U16(st + 32) != g.U16(rec + 8)) s0 |= 0x4;
        if (g.U16(st + 34) != g.U16(rec + 10)) s0 |= 0x8;
        if (g.U16(st + 36) != g.U16(rec + 12)) s0 |= 0x40;
        if (g.U16(st + 38) != g.U16(rec + 14)) s0 |= 0x20;
        const int32_t had = S8(g, st + 27), count = S8(g, rec + 3);
        if (had != count) {
            s0 |= 0x200;
        } else {
            for (int32_t k = 0; k < had; ++k)
                if (g.U8(st + 40 + static_cast<uint32_t>(k)) != g.U8(rec + 16 + static_cast<uint32_t>(k))) {
                    s0 |= 0x200;
                    break;
                }
        }
        const uint32_t frames = g.U32(st + 64) + 1u;
        g.SetU32(st + 64, frames);
        if (frames == 1 || s0 != 0) {
            const uint32_t run = g.U32(st + 68);
            if (run != 0) WriteGamma(g, st, run);
            WriteGamma(g, st, s0 + 1u);
            if (s0 & 0x100) Delta8u(g, st, st + 24, rec + 0);
            if (s0 & 0x80) Delta8u(g, st, st + 25, rec + 1);
            if (s0 & 0x10) Delta8s(g, st, st + 26, rec + 2);
            if (s0 & 0x2) Delta16(g, st, st + 28, rec + 4);
            if (s0 & 0x1) Delta8u(g, st, st + 31, rec + 7);
            if (s0 & 0x4) Delta16(g, st, st + 32, rec + 8);
            if (s0 & 0x8) Delta16(g, st, st + 34, rec + 10);
            if (s0 & 0x40) Delta16(g, st, st + 36, rec + 12);
            if (s0 & 0x20) Delta16(g, st, st + 38, rec + 14);
            if (s0 & 0x200) {
                const int32_t n = S8(g, rec + 3);
                WriteGamma(g, st, static_cast<uint32_t>(n + 1));
                for (int32_t k = 0; k < n; ++k)
                    Delta8u(g, st, st + 40 + static_cast<uint32_t>(k), rec + 16 + static_cast<uint32_t>(k));
            }
            if (!(g.U32(st + 4) - g.U32(st + 0) + 64u < g.U32(st + 76))) InputRecordClose(g, st);
            g.SetU32(st + 68, 0);
        }
        g.SetU32(st + 68, g.U32(st + 68) + 1u);
    }
    uint8_t copy[32];
    std::memcpy(copy, g.At(rec), 32);
    for (uint32_t k = 0; k < 32; ++k) g.SetU8(st + 24 + k, copy[k]);
}

void CarPadButtons(const GuestRam& g, uint32_t p, uint32_t rec) {
    const int32_t steer = g.S16(rec + 4);
    if (!(g.U8(rec) & 1)) {
        g.SetU8(p + 1120, static_cast<uint8_t>(steer == 0 ? 0 : (steer > 0 ? 100 : -100)));
    } else {
        int32_t t = steer * 100;
        if (t < 0) t += 4095;
        g.SetU8(p + 1120, static_cast<uint8_t>(t >> 12));
    }
    const int32_t thr = g.S16(rec + 8);
    if (g.U8(rec) & 2) {
        if (thr != 4096) g.SetU8(p + 1121, 0);
    } else if (thr == 0) {
        g.SetU8(p + 1121, 0);
    }
}

void CarClutchCommand(const GuestRam& g, uint32_t car, uint32_t rec, uint32_t a2) {
    const uint32_t p = car + 260, spec = g.U32(car + 16);
    if (g.U8(p + 1212) != 0 || g.U16(p + 1210) != 0 || g.U8(p + 1127) == 8) {
        g.SetU32(p + 1300, 0);
        return;
    }
    if (a2 == 3) {
        const uint32_t f0 = g.U32(p + 1164);
        g.SetU32(p + 1164, 0);
        const uint32_t f1 = Sub(kOne, f0);
        g.SetU32(p + 1300, f1);
        if (!Eq(f1, g.U32(p + 1164))) {
            g.SetU8(p + 1122, 0);
            g.SetU8(p + 1123, 0);
        }
        return;
    }
    if (a2 == 6 && (S8(g, rec + 2) != 0 || g.S16(rec + 12) != 0)) {
        g.SetU32(p + 1300, 0);
        return;
    }
    if (g.U8(spec + 567) == 1 && Lt(0x3f4ccccc, g.U32(p + 1168))) {
        g.SetU32(p + 1300, 0);
        return;
    }
    if (DynKindIs1or2(g.At(spec + 564)) && Lt(0x3f4ccccc, g.U32(p + 1168)) && Lt(PlanarSpeed(g, p), 0x3e8e38e3)) {
        g.SetU32(p + 1300, 0);
        return;
    }
    if (g.U8(p + 1314) == 0) {
        const uint32_t f1 = g.U32(p + 1164);
        g.SetU32(p + 1300, 0);
        if (Lt(f1, 0x3e800000)) g.SetU32(p + 1300, kOne);
        return;
    }
    const int32_t rpm = g.S16(p + 1274);
    g.SetU32(p + 1300, kOne);
    if (rpm < static_cast<int32_t>(g.U16(spec + 514))) g.SetU32(p + 1300, 0);
}

void CarCreepThrottle(const GuestRam& g, uint32_t p, uint32_t rec) {
    if (Eq(g.U32(p + 1300), kZero)) return;
    uint32_t f13 = g.U32(p + 1340);
    if (g.U8(p + 1312) == 0) f13 = Neg(f13);
    const uint32_t f20 = 0xbe8e38e3u;
    if (Le(f20, f13)) g.SetU32(p + 1160, CreepBlend(g.U32(p + 1160), f13));
    if (g.S16(rec + 8) != 0 || g.S16(rec + 12) != 0) return;
    if (Lt(g.U32(p + 1340), f20)) g.SetU8(p + 1122, 1);
}

void CarSteerApproach(const GuestRam& g, uint32_t car, uint32_t f12, uint32_t s7, uint32_t f13, uint32_t a2) {
    const uint32_t p = car + 260;
    const uint32_t v1 = 4u * s7, v0 = 4u * (2u * s7 + a2);
    const uint32_t f4 = g.U32(p + 1128);
    uint32_t f6 = g.U32(p + 1156);
    const uint32_t f5 = A(g, 13736 + v1);
    const uint32_t f9 = g.U32(car + 1356);
    const uint32_t f8 = A(g, 13728 + v1);
    uint32_t f3 = A(g, 13752 + v0);
    uint32_t f7 = A(g, 13824 + v0);
    uint32_t f1 = Sub(Mul(Sub(f12, f4), A(g, 13720 + v1)), Mul(f6, A(g, 13744 + v1)));
    uint32_t f0 = 0;
    bool done = false;
    if (!Eq(f5, kZero)) {
        if ((Lt(f4, f12) && Lt(f4, f13)) || (Lt(f12, f4) && Lt(f13, f4))) {
            f0 = Mul(Sub(f13, f4), f5);
            f7 = A(g, 13856 + v0);
            f3 = A(g, 13784 + v0);
            f1 = Add(f1, f0);
            f0 = Mul(f1, f9);
            done = true;
        }
    }
    if (!done) {
        bool pull = false;
        if (Lt(kZero, f4) && Lt(f12, f4)) pull = true;
        else if (Lt(f4, kZero) && Lt(f4, f12)) pull = true;
        if (pull) {
            f0 = Mul(f4, f8);
            f7 = A(g, 13840 + v0);
            f3 = A(g, 13768 + v0);
            f1 = Sub(f1, f0);
        }
        f0 = Mul(f1, f9);
    }
    f6 = Add(f6, f0);
    if (A(g, 13800 + v1) != 0) {
        const uint32_t speed = g.U32(p + 1340), lo = A(g, 13808 + v1);
        if (Lt(lo, speed)) {
            const uint32_t hi = A(g, 13816 + v1);
            if (Le(hi, speed)) f3 = f7;
            else f3 = Add(f3, Div(Mul(Sub(f7, f3), Sub(speed, lo)), Sub(hi, lo)));
        }
    }
    if (Lt(f3, f6)) f6 = f3;
    else if (Lt(f6, Neg(f3))) f6 = Neg(f3);
    f0 = Add(f4, Mul(f6, f9));
    if ((Le(f4, f12) && Le(f12, f0)) || (Le(f12, f4) && Le(f0, f12))) {
        g.SetU32(p + 1128, f12);
        g.SetU32(p + 1156, 0);
        return;
    }
    g.SetU32(p + 1156, f6);
    g.SetU32(p + 1128, f0);
}

void CarSteerInput(const GuestRam& g, uint32_t car, uint32_t rec) {
    const uint32_t p = car + 260, spec = g.U32(car + 16);
    const uint32_t entry = static_cast<uint32_t>(g.U8(spec + 0x30)) * 0x54u + kSpecEntries;
    const uint32_t f28 = g.U32(car + 1356);
    const int32_t wheels = g.U8(entry + 1);
    // Mean of the driven wheels' +404 values (entry +60 + i > 0).
    uint32_t f27 = kZero;
    int32_t used = 0;
    for (int32_t i = 0; i < wheels; ++i)
        if (S8(g, entry + 60 + static_cast<uint32_t>(i)) > 0) {
            f27 = Add(f27, g.U32(car + 404 + 236u * static_cast<uint32_t>(i)));
            ++used;
        }
    f27 = Div(f27, I2F(used));
    uint32_t f20 = g.U32(p + 1340);
    int32_t s0 = 2;
    for (int32_t i = 0; i < wheels; ++i)
        if (S8(g, entry + 60 + static_cast<uint32_t>(i)) > 0) {
            const int32_t a0 = g.U8(kPhys + 648 + g.U8(car + 493 + 236u * static_cast<uint32_t>(i)));
            if (a0 < s0) s0 = a0;
        }
    if (!(static_cast<uint32_t>(s0) < 2)) s0 = 0;
    uint32_t kind = g.U8(g.U32(car + 4) + 0xcbddu);   // 0x0034c968
    if (kind == 255) kind = 0;
    int32_t s7 = (kind == 2 || kind == 3) ? 1 : 0;
    if (Lt(f20, kZero)) f20 = kZero;
    const uint32_t mode = g.U8(rec + 1);
    if (mode == 6) {
        f20 = g.U32(spec + 84);
    } else if (mode == 4) {
        f20 = GeoCurveLinear(CurveAt(g, spec + (s7 == 1 ? 208u : 148u)), f20);
    } else {
        s7 = s0;
        f20 = GeoCurveLinear(CurveAt(g, spec + (s7 == 1 ? 208u : 88u)), f20);
    }
    bool s2 = true;
    uint32_t f22 = f20;
    if (mode == 4) {
        const int32_t lock = S8(g, car + 1351);   // 0x003487f8
        uint32_t f0 = 0;
        bool clampUp = false;
        if (lock == 2) {
            f0 = G(g, s7 == 1 ? 600 : 596);
            clampUp = true;
        } else if (lock == 1 || lock == 3) {
            if (lock == 3) s2 = false;
            f0 = G(g, s7 == 1 ? 592 : 588);
            clampUp = true;
        } else if (lock == 4) {
            s2 = false;
        }
        if (clampUp && Lt(f20, f0)) f20 = f0;
        f22 = f20;
    } else {
        s2 = mode != 6;
        f22 = f20;
    }
    uint32_t f23 = Neg(f22);
    if (s2) {
        const uint32_t sw = 0x00622110u;
        const uint32_t f25 = g.U32(p + 1596);
        uint32_t f24 = f22, f26 = f23;
        if (g.U8(sw + 38) != 0 && Lt(0x4031c71bu, g.U32(p + 1340)) && Lt(kZero, Mul(f25, g.U32(p + 1404)))) {
            const uint32_t f0 = Sub(SlipAtan(g, p, spec, A(g, 13672)), f27);
            const uint32_t f1 = g.U32(p + 1404);
            if (Lt(kZero, f1)) {
                f24 = Sub(f22, f0);
                if (g.U8(sw + 38) < 2 && Lt(f24, kZero)) f24 = kZero;
            } else if (Lt(f1, kZero)) {
                f26 = Sub(f23, f0);
                if (g.U8(sw + 38) < 2 && Lt(kZero, f26)) f26 = kZero;
            }
        }
        uint32_t f1 = f27;
        if (g.U8(sw + 34) != 0) {
            const uint32_t f0 = Sub(SlipAtan(g, p, spec, A(g, 13676)), f27);
            f1 = Sub(f27, f0);
        }
        bool toSpec = false;   // 0x00348d98 (true) or 0x00348d9c with f0 = spec +84 (same value)
        if (Le(f23, f27) && Le(f27, f20)) {
            if (g.U8(sw + 38) != 0) {
                f22 = f24;
                f23 = f26;
            }
            toSpec = true;
        } else if (Lt(kZero, f27)) {
            const uint32_t v1 = g.U8(sw + 34);
            f22 = f27;
            if (v1 != 0 && Lt(kZero, f25) && Lt(g.U32(p + 1404), kZero)) {
                if (v1 == 2) f22 = Lt(f1, kZero) ? kZero : f1;
                else if (Lt(f20, f1)) f22 = f1;
            }
            if (g.U8(sw + 38) != 0) f23 = f26;
            toSpec = true;
        } else if (Lt(f27, kZero)) {
            if (g.U8(sw + 38) != 0) f22 = f24;
            const uint32_t v1 = g.U8(sw + 34);
            f23 = f27;
            if (v1 != 0 && Lt(f25, kZero) && Lt(kZero, g.U32(p + 1404))) {
                if (v1 == 2) f23 = Lt(kZero, f1) ? kZero : f1;
                else if (Lt(f1, Neg(f20))) f23 = f1;
            }
            toSpec = true;
        }
        (void)toSpec;
    }
    {
        const uint32_t lim = g.U32(spec + 84);
        if (Lt(lim, f22)) f22 = lim;
        if (Lt(f23, Neg(lim))) f23 = Neg(lim);
    }
    // Digital / analog steering source.
    bool a2 = false;
    if (g.U8(rec) & 1) a2 = mode == 3 || mode == 2;
    else a2 = true;
    bool s6 = false;
    if (a2 && !(g.U8(p + 1201) & 1)) {
        do {
            if (!Le(0x41055554u, g.U32(p + 1340))) break;
            if (g.U8(p + 1580) != 0) break;
            if (g.U32(0x0084358cu) == 1 && g.S16(rec + 4) != 0) break;
            const uint32_t v0 = g.U32(0x0084357cu);
            if (v0 == 2) { s6 = true; break; }
            if (v0 != 1) break;
            if (g.U8(car + 50) != 0) break;
            s6 = true;
        } while (false);
    }
    bool approach = false;
    if (mode == 4) {
        g.SetU8(p + 1125, 0);
        const uint32_t f20b = Mul(I2F(g.S16(rec + 4)), kInv4096);
        g.SetU32(p + 1116, Mul(f20b, 0x3f8e38e3u));
        const int32_t lock = S8(g, car + 1351);
        uint32_t f0 = kZero;
        if (lock < 0) {
            f0 = kZero;
        } else if (lock < 4) {
            const uint32_t step = G(g, 584);
            PhysApproach(g.At(p + 1180), f22, Mul(step, f28));
            PhysApproach(g.At(p + 1176), f23, Mul(G(g, 584), f28));
            if (Le(kZero, f20b)) f0 = Mul(g.U32(p + 1180), f20b);
            else f0 = Mul(Neg(g.U32(p + 1176)), f20b);
        } else if (lock == 4) {
            f0 = Mul(g.U32(spec + 84), f20b);
        }
        g.SetU32(p + 1128, f0);
    } else if (mode == 6) {
        g.SetU8(p + 1125, 3);
        uint32_t f20b = I2F(g.S16(rec + 4));
        g.SetU32(p + 1116, Mul(Mul(f20b, 0x40a00000u), kInv4096));
        uint32_t k2 = g.U8(g.U32(car + 4) + 0xcbddu);
        if (k2 == 255) k2 = 0;
        const uint32_t v1 = g.U8(spec + 4307);
        bool s0b = false;
        uint32_t f0;
        if (k2 - 2u < 2u) {
            f0 = G(g, 612);
        } else {
            s0b = true;
            f0 = G(g, v1 != 0 ? 608 : 604);
        }
        f20b = Mul(f20b, f0);
        if (Lt(kOne, f20b)) f20b = kOne;
        else if (Lt(f20b, kMinusOne)) f20b = kMinusOne;
        if (v1 != 0 && s0b) f20b = PhysResponseCurve(g.At(0x00843538u), nullptr, f20b);
        g.SetU32(p + 1180, f22);
        g.SetU32(p + 1176, f23);
        g.SetU32(p + 1128, Mul(g.U32(spec + 84), f20b));
    } else if (a2) {
        g.SetU32(p + 1180, f22);
        g.SetU32(p + 1176, f23);
        const int32_t steer = g.S16(rec + 4);
        uint32_t x;
        if (!(g.U8(rec) & 1)) {
            x = steer > 0 ? f22 : (steer < 0 ? f23 : kZero);
        } else {
            const uint32_t f12 = Mul(I2F(steer), kInv4096);
            x = Le(kZero, f12) ? Mul(f22, f12) : Mul(Neg(f23), f12);
        }
        if (steer != 0) g.SetU8(p + 1125, static_cast<uint8_t>(mode == 2 ? 2 : 1));
        if ((g.U8(p + 1253) & 0x10) && Lt(A(g, 13684), g.U32(p + 1340))) {
            const uint32_t f0 = SlipAtan(g, p, spec, A(g, 13680));
            uint32_t f4 = kOne;
            const uint32_t f3 = g.U32(p + 1340), f2 = A(g, 13688);
            const uint32_t f1 = Sub(f0, f27);
            if (Lt(f3, f2)) f4 = Div(f3, Sub(f2, A(g, 13684)));
            x = Sub(x, Mul(f1, f4));
        }
        bool skip = false;
        if (s6) {
            uint32_t ox, oy, oh;
            const uint32_t drv = car + 20;
            const uint32_t heading = AiLineHeadingHost(g, g.U32(car + 4) + 0xda50u, g.U8(drv + 28), g.U8(drv + 29), &ox,
                                                       &oy, &oh, g.U32(p + 1188));
            const uint32_t f2 = GeoAngleDiffRadians(g.U32(p + 1392), heading);
            const uint32_t f1 = A(g, 13712);
            if (Lt(f2, Neg(f1)) || Lt(f1, f2)) {
                skip = true;
            } else if (A(g, 13708) == 2) {
                if (Lt(kZero, f2) && g.S16(rec + 4) > 0) skip = true;
                else if (Lt(f2, kZero) && g.S16(rec + 4) < 0) skip = true;
            }
            if (!skip) {
                const uint32_t d = Sub(f2, g.U32(p + 1184));
                g.SetU32(p + 1184, f2);
                uint32_t t = Sub(Mul(Neg(f2), A(g, 13696)), Mul(Mul(d, g.U32(p + 1100)), A(g, 13700)));
                const uint32_t lim = A(g, 13704);
                if (Lt(lim, t)) t = lim;
                else if (Lt(t, Neg(lim))) t = Neg(lim);
                x = Add(x, t);
            }
        }
        approach = true;
        CarSteerApproach(g, car, x, static_cast<uint32_t>(s7), f27, g.U8(p + 1125) == 1 ? 0u : 1u);
    }
    (void)approach;
    if (mode == 4 || mode == 6) {
        if ((g.U8(p + 1253) & 0x8) && Lt(A(g, 13684), g.U32(p + 1340))) {
            const uint32_t f0 = SlipAtan(g, p, spec, A(g, 13680));
            uint32_t f3 = kOne;
            const uint32_t f2 = g.U32(p + 1340), f1 = A(g, 13688);
            uint32_t f13 = Sub(f0, f27);
            if (Lt(f2, f1)) f3 = Div(f2, Sub(f1, A(g, 13684)));
            f13 = Mul(f13, f3);
            const uint32_t v = Sub(g.U32(p + 1128), f13);
            g.SetU32(p + 1128, v);
            const uint32_t lim = g.U32(spec + 84);
            if (Lt(lim, v)) g.SetU32(p + 1128, lim);
            else if (Lt(v, Neg(lim))) g.SetU32(p + 1128, Neg(lim));
        }
    }
    if (!s6) g.SetU32(p + 1184, 0);
    const uint32_t st = g.U8(p + 1125);
    if (static_cast<int32_t>(st) < 3 && st != 0) g.SetU32(p + 1116, GeoClampScaled(g.U32(p + 1128)));
}

void CarPlayerControl(const GuestRam& g, uint32_t car, uint32_t rec) {
    const uint32_t p = car + 260, spec = g.U32(car + 16);
    const uint32_t f25 = g.U32(car + 1356);
    g.SetU16(p + 1112, g.U16(p + 1108));
    g.SetU16(p + 1114, g.U16(p + 1110));
    const uint32_t mode = g.U8(rec + 1);
    const bool s6 = mode == 4 || mode == 6;
    const uint32_t entry = static_cast<uint32_t>(g.U8(spec + 0x30)) * 0x54u + kSpecEntries;
    if (g.U8(entry) != 1) {
        CarSteerInput(g, car, rec);
    } else {
        // Steering-wheel physics model (0x003494c0 .. 0x003498bc).
        const uint32_t f26 = Mul(Neg(I2F(g.S16(rec + 4))), kInv4096);
        uint32_t f0 = Neg(LibmAtan2(f26, kOne));
        const uint32_t f12 = g.U32(p + 1388), f7 = g.U32(p + 1400);
        f0 = Sub(f0, Sub(f12, f7));
        uint32_t f3 = Mul(G(g, 1880), f0);
        if (Lt(kOne, f3)) f3 = kOne;
        else if (Lt(f3, kMinusOne)) f3 = kMinusOne;
        const uint32_t f4 = g.U32(p + 1628), f6 = g.U32(p + 1632);
        uint32_t f1 = Sub(Mul(Sub(f3, f4), G(g, 1864)), Mul(f6, G(g, 1868)));
        if ((Lt(kZero, f4) && Lt(f3, f4)) || (Lt(f4, kZero) && Lt(f4, f3))) f1 = Sub(f1, Mul(f4, G(g, 1872)));
        f0 = Add(f6, Mul(f1, f25));
        g.SetU32(p + 1632, f0);
        {
            const uint32_t lim = G(g, 1876);
            if (Lt(lim, f0)) g.SetU32(p + 1632, lim);
            else if (Lt(f0, Neg(lim))) g.SetU32(p + 1632, Neg(lim));
        }
        f0 = Add(f4, Mul(g.U32(p + 1632), f25));
        g.SetU32(p + 1628, f0);
        bool stop = false;
        if (Lt(f4, f3) && Lt(f3, f0)) stop = true;
        else if (Lt(f3, f4) && Lt(f0, f3)) stop = true;
        if (stop) {
            g.SetU32(p + 1628, f3);
            g.SetU32(p + 1632, 0);
        }
        f0 = g.U32(p + 1628);
        if (Lt(kOne, f0)) g.SetU32(p + 1628, kOne);
        else if (Lt(f0, kMinusOne)) g.SetU32(p + 1628, kMinusOne);
        const uint32_t f23 = LibmCos(Sub(f12, f7));
        uint32_t f20 = Mul(LibmSin(g.U32(p + 1388)), LibmCos(g.U32(p + 1128)));
        f20 = Mul(f20, G(g, 1840));
        uint32_t f2 = Mul(g.U32(car + 460), G(g, 1844));
        f20 = Mul(f20, 0x3fc90fdau);
        uint32_t f22 = g.U32(car + 408);
        uint32_t f21 = Mul(g.U32(p + 1340), g.U32(p + 1404));
        f0 = Mul(g.U32(p + 1072), G(g, 1848));
        f2 = Mul(f2, f23);
        uint32_t f24 = Sub(kZero, f20);
        f21 = Div(f21, 0x411cccccu);
        f0 = Mul(f0, f23);
        f24 = Sub(f24, f2);
        const uint32_t idx = g.U8(spec + 51);   // 0x00359f50 -> 0x00359f38 -> 0x00359ef8
        const uint32_t table = (idx > 2 ? 0u : idx) * 0x78u + 0x006205c8u;
        f24 = Sub(f24, f0);
        f21 = Sub(f26, f21);
        f0 = PhysSteerGeometry(g.U32(table + 48), Sub(g.U32(p + 1388), g.U32(p + 1400)));
        f22 = Div(f22, f0);
        const uint32_t lim = g.U32(spec + 84);
        f0 = Add(Mul(Neg(G(g, 1952)), f21), f22);
        if (Lt(lim, f0)) f0 = lim;
        else if (Lt(f0, Neg(lim))) f0 = Neg(lim);
        const uint32_t f5 = g.U32(p + 1128);
        f1 = Sub(f0, f5);
        const uint32_t f4b = g.U32(p + 1152);
        bool s4 = true;
        if (Lt(kZero, f1) && Lt(kZero, f4b)) s4 = false;
        else if (Lt(f1, kZero) && Lt(f4b, kZero)) s4 = false;
        f24 = Add(f24, Mul(f1, G(g, s4 ? 1932 : 1936)));
        f24 = Sub(f24, Mul(f4b, G(g, s4 ? 1940 : 1944)));
        f24 = Sub(f24, Mul(Mul(g.U32(p + 1412), Div(g.U32(car + 388), g.U32(spec + 708))), G(g, 1852)));
        f0 = Add(f4b, Mul(f24, f25));
        g.SetU32(p + 1152, f0);
        {
            const uint32_t l2 = G(g, 1948);
            if (Lt(l2, f0)) g.SetU32(p + 1152, l2);
            else if (Lt(f0, Neg(l2))) g.SetU32(p + 1152, Neg(l2));
        }
        f1 = Add(f5, Mul(g.U32(p + 1152), f25));
        g.SetU32(p + 1128, f1);
        const uint32_t l3 = g.U32(spec + 84);
        if (Lt(l3, f1)) {
            g.SetU32(p + 1128, l3);
            g.SetU32(p + 1152, 0);
        } else if (Lt(f1, Neg(l3))) {
            g.SetU32(p + 1128, Neg(l3));
            g.SetU32(p + 1152, 0);
        }
    }
    // Throttle / brake / clutch (0x003498c0).
    uint32_t s2 = 0;
    if (S8(g, p + 1126) != 1 && g.U8(p + 1127) == 0) s2 = g.U8(p + 1090);
    const uint32_t flags = g.U8(rec);
    bool a2 = true, a3 = true;
    uint32_t a0 = g.U16(rec + 8), a1 = g.U16(rec + 12);
    if (!(flags & 2)) {
        a2 = false;
        a0 = (a0 << 12) & 0xffffu;
    }
    if (!(flags & 8)) {
        a3 = false;
        a1 = (a1 << 12) & 0xffffu;
    }
    if (g.U16(p + 1210) != 0) a1 = 0;
    else if (Lt(0x40b1c71bu, g.U32(p + 1340))) a1 = 0;
    if (g.U8(spec + 50) == 4) {
        const int32_t v0 = g.S16(rec + 10);
        a1 = 0;
        if (0 < v0) a0 = 0;
    }
    if (s2 < 7) {
        if (s2 <= 2) {
            if (a1 < a0) {
                a1 = 0;
            } else {
                a2 = a3;
                a0 = a1;
            }
        } else if (s2 == 5) {
            a1 = 0;
        }
    }
    uint32_t f20 = kZero;
    g.SetU8(p + 1122, a1 != 0 ? 1 : 0);
    uint32_t v1;
    bool toB0c = false, toB10 = false, toB24 = false;
    if (!a2) {
        f20 = g.U32(p + 1160);
        if (a0 != 0) {
            f20 = Add(f20, G(g, 624));
            if (Lt(kOne, f20)) f20 = kOne;
            v1 = a1 == 0 ? 1 : 2;
            g.SetU8(p + 1124, static_cast<uint8_t>(v1));
        } else {
            f20 = Sub(f20, G(g, 628));
            if (Lt(f20, kZero)) {
                g.SetU8(p + 1124, 0);
                f20 = kZero;
            }
            v1 = g.U8(p + 1124);
            toB0c = true;
        }
    } else if (a0 != 0) {
        f20 = Mul(I2F(static_cast<int32_t>(a0)), kInv4096);
        f20 = Add(f20, Mul(G(g, 616), Sub(kOne, f20)));
        if (!s6 && g.U8(0x00622121u) != 0) {
            const uint32_t f1 = f20;
            f20 = g.U32(p + 1160);
            bool cond = false, skipAll = false;
            if (Lt(f20, f1)) {
                f20 = Add(f20, G(g, 624));
                cond = Lt(f1, f20);
            } else if (!Lt(f1, f20)) {
                skipAll = true;
            } else {
                f20 = Sub(f20, G(g, 628));
                cond = Lt(f20, f1);
            }
            if (!skipAll && cond) f20 = f1;
        }
        g.SetU8(p + 1124, 0);
        v1 = 0;
    } else {
        v1 = g.U8(p + 1124);
        if (v1 == 0) {
            toB24 = true;
        } else {
            f20 = Sub(g.U32(p + 1160), G(g, 628));
            if (Le(f20, kZero)) {
                g.SetU8(p + 1124, 0);
                f20 = kZero;
                v1 = 0;
                toB0c = true;
            } else {
                toB10 = true;
            }
        }
    }
    if ((toB0c || toB10) && v1 == 2) g.SetU8(p + 1122, 1);
    if (toB24 || v1 == 0) {
        if (s6 && !DynKindIs(g.At(spec + 564), 3)) f20 = PhysResponseCurve(g.At(0x00843548u), nullptr, f20);
    }
    g.SetU32(p + 1160, f20);
    // Brake.
    if (!(flags & 4)) {
        if (g.S16(rec + 10) != 0) {
            const uint32_t f0 = Add(g.U32(p + 1164), G(g, 632));
            g.SetU32(p + 1164, f0);
            if (Lt(kOne, f0)) g.SetU32(p + 1164, kOne);
        } else {
            const uint32_t f0 = Sub(g.U32(p + 1164), G(g, 636));
            g.SetU32(p + 1164, f0);
            if (Lt(f0, kZero)) g.SetU32(p + 1164, kZero);
        }
    } else {
        uint32_t f12 = Mul(I2F(static_cast<int32_t>(g.U16(rec + 10))), kInv4096);
        if (!Eq(f12, kZero)) f12 = Add(f12, Mul(G(g, 616), Sub(kOne, f12)));
        if (s6) {
            f12 = PhysResponseCurve(g.At(0x00843558u), nullptr, f12);
        } else if (g.U8(0x00622121u) != 0) {
            const uint32_t f1 = f12;
            f12 = g.U32(p + 1164);
            if (Lt(f12, f1)) {
                f12 = Add(f12, G(g, 632));
                if (Lt(f1, f12)) f12 = f1;
            } else if (Lt(f1, f12)) {
                f12 = Sub(f12, G(g, 636));
                if (Lt(f12, f1)) f12 = f1;
            }
        }
        g.SetU32(p + 1164, f12);
    }
    g.SetU8(p + 1123, g.U16(p + 1210) != 0 ? 0 : g.U8(rec + 2));
    // Clutch.
    if (!(flags & 0x10)) {
        if (g.S16(rec + 14) != 0) {
            const uint32_t f0 = Add(g.U32(p + 1168), G(g, 640));
            g.SetU32(p + 1168, f0);
            if (Lt(kOne, f0)) g.SetU32(p + 1168, kOne);
        } else {
            const uint32_t f0 = Sub(g.U32(p + 1168), G(g, 644));
            g.SetU32(p + 1168, f0);
            if (Lt(f0, kZero)) g.SetU32(p + 1168, kZero);
        }
    } else {
        uint32_t f2 = Mul(I2F(g.S16(rec + 14)), kInv4096);
        if (!Eq(f2, kZero)) f2 = Add(f2, Mul(G(g, 616), Sub(kOne, f2)));
        g.SetU32(p + 1168, f2);
    }
    const uint32_t spec2 = g.U32(car + 16);
    if (g.U8(spec2 + 582) == 4) {
        if (g.U8(p + 1212) != 0) g.SetU32(p + 1160, 0);
        g.SetU32(p + 1300, kOne);
        return;
    }
    if (DynKindIs(g.At(spec2 + 564), 3)) {
        CarAutoClutch(g, p);
        CarCreepThrottle(g, p, rec);
        return;
    }
    CarClutchCommand(g, car, rec, s2);
    const uint32_t spec3 = g.U32(car + 16);
    if (!DynKindIs1or2(g.At(spec3 + 564))) return;
    if (!Lt(g.U32(p + 1168), 0x3f4ccccc) && !Le(0x3e8e38e3, PlanarSpeed(g, p))) return;
    const uint32_t spec4 = g.U32(car + 16);
    const uint32_t f2 = g.U32(p + 1260);
    const uint32_t f1a = Add(g.U32(p + 1256), f2);
    const uint32_t f0a = Add(I2F(static_cast<int32_t>(g.U16(spec4 + 514))), 0x43fa0000u);
    const uint32_t f2b = Div(f2, f1a);
    const uint32_t f0b = Mul(Sub(f0a, I2F(g.S16(p + 1274))), 0x3a03126eu);
    uint32_t f1 = Add(f0b, f2b);
    if (Lt(f1, kZero)) f1 = kZero;
    else if (Lt(kOne, f1)) f1 = kOne;
    if (Lt(g.U32(p + 1160), f1)) g.SetU32(p + 1160, f1);
    if (g.S16(rec + 8) != 0 || g.S16(rec + 12) != 0 || g.U8(p + 1312) != 0) return;
    g.SetU8(p + 1122, 1);
}

void CarPlayerInput(const GuestRam& g, uint32_t car, uint32_t rec) {
    CarPlayerControl(g, car, rec);
    const uint32_t p = car + 260;
    g.SetU32(p + 1172, g.U32(p + 1160));
    CarSetWheelInput(g, car, g.U32(p + 1164));
}

void AiGearHint(const GuestRam& g, uint32_t drv) {
    const uint32_t car = g.U32(drv + 232), p = car + 260;
    g.SetU8(drv + 65, 0);
    g.SetU8(drv + 64, 0xff);
    const uint32_t mode = g.U8(drv + 30);
    uint32_t f12;
    const uint32_t f0 = g.U32(p + 1340);
    if (mode == 3 || mode == 4) {
        f12 = g.U32(drv + 40);
        if (mode == 4) {
            const uint32_t f1 = g.U32(drv + 36);
            if (!Lt(f12, f1)) f12 = f1;
        }
        if (Lt(f0, f12)) return;
        g.SetU8(drv + 65, 1);
    } else {
        f12 = g.U32(drv + 40);
        if (Lt(f0, f12)) return;
    }
    const uint32_t spec = g.U32(car + 16);
    g.SetU8(drv + 64, static_cast<uint8_t>(PhysGearForSpeed(g.At(car), g.At(spec), f12)));
}

void CarRequestFlags(const GuestRam& g, uint32_t car, uint32_t req) {
    const uint32_t p = car + 260;
    const uint32_t kind = g.U8(req);
    if (kind == 1) {
        uint32_t a2 = g.U16(p + 1208);
        if (!(a2 & 0x10)) return;
        if (a2 & 0x4) {
            if (g.U8(req + 1) != 255) {
                a2 |= 0x40;
                g.SetU16(p + 1208, static_cast<uint16_t>(a2));
            }
            if (g.U8(req + 2) != 255) {
                a2 |= 0x80;
                g.SetU16(p + 1208, static_cast<uint16_t>(a2));
            }
            g.SetU8(p + 1614, g.U8(req + 1));
            g.SetU8(p + 1615, g.U8(req + 2));
        }
        if ((a2 & 0x8) && g.U8(req + 3) != 0) {
            a2 |= 0x100;
            g.SetU16(p + 1208, static_cast<uint16_t>(a2));
        }
        const uint32_t v0 = a2 & 0xffe3u;
        g.SetU16(p + 1208, static_cast<uint16_t>(v0));
        if (v0 == 0) g.SetU16(p + 1210, 0);
    } else if (kind == 2) {
        const uint32_t v1 = g.U16(p + 1208);
        if (!(v1 & 0x100)) return;
        const uint32_t v0 = v1 ^ 0x100u;
        g.SetU16(p + 1208, static_cast<uint16_t>(v0));
        if (!(v0 & 0xc0)) g.SetU16(p + 1210, 90);
    }
}

} // namespace gt4::game::physics
