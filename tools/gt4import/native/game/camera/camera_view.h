#pragma once
// Native ports of the per-view camera state of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// the controller block at view + 0xd0 (0x003faba0 / 0x003fb1e0 / 0x003fac90 / 0x003fad18 / 0x003fad38), the view
// sample 0x003fbc58 (type 1: 0x003fbe70 car pose sample, 0x003fc320 event timers 0x003fc168), the race-state probes
// of the camera (0x003fd620 and its callees), the sound-level block 0x00400a18 and small getters. Addresses are the
// guest addresses of the objects; see cam_core.h for the refusal / rollback contract. Paths the oracle runs never
// reached (docs/research/game_shell.md section 6) refuse.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

// 0x00578598(state): float in [0, 1) from the LCG word at `state` (game/menu/rng.h), word written back.
uint32_t CamRandom(Cam& c, uint32_t state);
// 0x0036ec60(x): x + 1 unless x > 0x7ffffffe.
inline uint32_t SatInc(uint32_t x) { return static_cast<int32_t>(x) > 0x7ffffffe ? x : x + 1; }
// 0x005f5040(a, b): b.xyz = a.xyz (floats, stored z, y, x).
void Copy3(Cam& c, uint32_t a, uint32_t b);

// Controller block (view + 0xd0): 0x003faba0(p, pad) reset, 0x003fb1e0 read, 0x003fac90(p, mode) update,
// 0x003fad18 clear, 0x003fad38 clear and re-read the port's type word.
void PadReset(Cam& c, uint32_t p, uint32_t pad);
void PadRead(Cam& c, uint32_t p);
void PadUpdate(Cam& c, uint32_t p, uint32_t mode);
void PadClear(Cam& c, uint32_t p);
void PadClearKeepType(Cam& c, uint32_t p);

// Car pose blends 0x00344798 .. 0x003448b8: car[A] * w + car[B] * (1 - w), w = t + car[+0x554].
uint32_t CarBlend(const Cam& c, uint32_t car, uint32_t offA, uint32_t offB, uint32_t t);

// 0x003fbc58(view): view sample of the view state block (manager + 412 k + 16). sp = the caller's stack pointer
// (the original keeps 0x003fc320's outputs in its frame at sp - 112 .. - 100; the port uses the same words).
void ViewSample(Cam& c, uint32_t view, uint32_t sp);
// 0x003fd620(race, a1, view, a3, out): race-state class of the view's car (1..5, 0 = none). Only the result 4 path
// is supported (the others refuse).
uint32_t ViewRaceState(Cam& c, uint32_t race, uint32_t a1, uint32_t view, uint32_t a3, uint32_t out);
// 0x003fc5f8(view)
uint32_t ViewCourseDistance(const Cam& c, uint32_t view);

// 0x00400a18(p): sound-level sampling block of the manager (manager + 0xb80).
void SoundLevels(Cam& c, uint32_t p);

} // namespace gt4::game::camera
