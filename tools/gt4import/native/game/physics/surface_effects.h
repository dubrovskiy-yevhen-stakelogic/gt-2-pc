#pragma once
// Native ports of the per-wheel surface effects of CORE.GT4 US 1.01: 0x003668f0 (per-car call of 0x00344530) ->
// 0x003667a8 -> particle spawners 0x003e75e8 (surface dust, Env0 effect records +0x4d0 + 0x44 * index, docs/formats/
// crs.md "Effects") and 0x003c2160 (debris for contact attribute 0x20), with their helpers 0x003e79f8, 0x004aa0d0,
// 0x003c2710 / 0x003c26a8, 0x0040aed0 and the VU0 random generator 0x004ac400 (VRNEXT). Verified by gt4verify rows
// phys_surface_effects / cap_phys_surface_effects (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// VU0 random state used by 0x004ac400: R (23 bits) and the x lane of VF1 it leaves behind.
struct Vu0Random {
    uint32_t r = 0;
    uint32_t vf1x = 0;
    // 0x004ac400: R = next(R); VF1.x = 1.0 | R; returns VF1.x - 1.0 (a float in [0, 1)).
    uint32_t Next();
};

// 0x004aa0d0(r, g, b, a in $f12..$f15, scale $f16): RGBA8 of clamp(c * scale, 0, 255) (+0.5, truncated); alpha * 128.
uint32_t PackColor(uint32_t r, uint32_t g, uint32_t b, uint32_t a, uint32_t scale);
// 0x003e79f8(mgr): index of the live particle with the smallest +0xc * +0x10 (the one to recycle), 0 if none.
// Returns -1 when the list does not end within 65536 links.
int32_t EffectOldestParticle(const GuestBytes& mem, uint32_t mgr);
// 0x003e75e8(mgr, desc, slot): spawns one 64-byte dust particle from the 64-byte wheel descriptor `desc` (guest
// address of the descriptor image the caller built). Returns false for a broken particle list.
bool EffectSpawnDust(const GuestBytes& mem, uint32_t mgr, const uint8_t* desc, uint32_t slot, Vu0Random& rnd);
// 0x003c2160(mgr, desc, vel): debris particle when the wheel slip is at least 2.
void EffectSpawnDebris(const GuestBytes& mem, uint32_t mgr, const uint8_t* desc, const uint8_t* vel, Vu0Random& rnd);
// 0x003667a8(car, i, pos, vel): wheel descriptor + both spawners (through car[+8][+8] / car[+8][+0x10]).
bool EffectWheel(const GuestBytes& mem, uint32_t car, int32_t i, const uint8_t* pos, const uint8_t* vel, Vu0Random& rnd);
// 0x003668f0(car): per wheel (or per axle pair for spec[+0x32] == 6, using the lower contact of the pair).
bool PhysSurfaceEffects(const GuestBytes& mem, uint32_t car, Vu0Random& rnd);

} // namespace gt4::game
