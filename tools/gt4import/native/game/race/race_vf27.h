#pragma once
// Rest of DynamicsConductor::vf27 0x0034cd60 after the car files 0x0035c4d8 (CORE.GT4 US 1.01, SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2), ported from the disassembly bit for bit (decision D2). Order in vf27:
// vf02 0x00365d80, vf03 0x00365bc0 (physics::CondSort), 0x003f4478, 0x003f40d0, 0x00365e38, 0x00365e80
// (physics::RaceGapTable), 0x00414660(cond +0xcd7c), 0x003f4b20 (physics::SolverGatherCars),
// 0x0045b8c0(cond +0xda6c, cond, word cond +0xcbd8), 0x003c12b0(shell +136), 0x0035f630(cond) when word
// (shell +132) +3272 is 0. Verified by the cap_vf27_* rows (docs/research/game_shell.md section 5).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// 0x00365d80 (vf02): order slots cond +0xf8a4..+0xf8b8 = -1, then for i < count (+0xf8a0, re-read): car i +1459 = i + 1,
// slot i = i.
void CondOrderReset(const GuestRam& g, uint32_t cond);
// 0x003f4478 / 0x003f40d0 / 0x00365e38: memset 0x005a48d8 of cond +0xcc14 (144), +0xcca4 (36), +0xccc8 (36) and
// +0xccec (144).
void CondClearCC14(const GuestRam& g, uint32_t cond);
void CondClearCCA4(const GuestRam& g, uint32_t cond);
void CondClearGaps(const GuestRam& g, uint32_t cond);
// 0x00414660(p): n = count of the conductor at word p; for i, j < n: u16 p +4 + 12 i + 2 j = 0, u8 p +76 + 6 i + j = 0.
void PairTableClear(const GuestRam& g, uint32_t p);
// 0x0045c0f8($f12 = x): solver globals 0x00846630..0x0084663c from x.
void SolverGlobals(const GuestRam& g, uint32_t x);
// 0x0045b8c0(p, cond, a2): 0x0045c0f8(0); p +8 = a2, p +0 = cond, p +4 = count; per car 0x0045b978 -> 0x0045c170
// (solver block p +12 + 0x4f0 i from the car's parameter block at car +0x10); then 0x0045bae0 -> 0x0045c438
// (pair radii).
void SolverInit(const GuestRam& g, uint32_t p, uint32_t cond, uint32_t a2);
// 0x0045b948(p, i): solver block of car i again (0x0045b978) and all pair radii (0x0045bae0); the time-trial ghost
// restore 0x0035aba8 calls it.
void SolverBlockReset(const GuestRam& g, uint32_t p, uint32_t i);
// 0x003c12b0(a): word 0 = -2, word 4 = 359999999, words 8 / 12 / 16 / 36 = 0, byte 20 = 0.
void LapClockReset(const GuestRam& g, uint32_t a);
// 0x0035f630(cond): 0x0035ea90 (0x0035ea08, level byte cond +0xcbdd via 0x0034c968, global float tables from the
// bytes at 0x006221ec.. into 0x00843928.. / 0x006208b8.. / 0x006208d0.., 0x0035e968), then word 0x006208b0 = 0.
void CourseCameraGlobals(const GuestRam& g, uint32_t cond);

// The whole tail of vf27 after 0x0035c4d8. Accepts: the conductor virtuals vf02 / vf03 are 0x00365d80 / 0x00365bc0
// and the sort comparator virtual is the one physics::CondSort ports.
// 0x003f71a0(car, v): both car controllers reset (physics CarControllersReset over guest RAM).
bool ControllersResetAccepts(const GuestRam& g, uint32_t car);
bool ControllersReset(const GuestRam& g, uint32_t car, uint32_t v);
// Geometry data block of the car (0x0038cfd8; 0 when absent or for an unknown RaceCarModel target).
uint32_t CarGeometryDataFor(const GuestRam& g, uint32_t car);

bool CondVf27TailAccepts(const GuestRam& g, uint32_t cond);
void CondVf27Tail(const GuestRam& g, uint32_t cond);

} // namespace gt4::game::setup
