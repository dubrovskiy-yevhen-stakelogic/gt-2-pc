#pragma once
// Native ports of per-frame car dynamics helpers named in docs/research/car_state.md (CORE.GT4 US 1.01).
// `car` = byte image of a car dynamics object (0x10a0 bytes, offsets from the car base), `s` = byte image of a
// motion-solver block (EnemyLineProcessorOld, conductor + 0xda78 + i*0x4f0). Verified by gt4verify rows "dyn_*".
#include <cstdint>

namespace gt4::game {

// 0x0034c190: address of car i in the conductor: conductor + 0x6698 + i * 0x10a0.
uint32_t DynCarAddress(uint32_t conductor, uint64_t index);
// 0x00359510: address of the 84-byte table entry selected by byte obj[+0x30]: 0x00620478 + 84 * obj[+0x30].
uint32_t DynSpecEntryAddress(const uint8_t* obj);
// 0x003658a0: dt = timeScale(+0x548) * (1/60) -> +0x54c, 60 / timeScale -> +0x550.
void DynSetTimeScale(uint8_t* car);
// 0x00350ed0: tachometer needle filter (k = 1000, c = 50): v += ((rpmTarget(s16 +0x5fe) - x) * 1000 - v * 50) * dt;
// x += v * dt, x at +0x738, v at +0x73c, dt at +0x54c.
void DynTachFilter(uint8_t* car);
// 0x00343518(counter u32*, d): adds trunc(d) to the counter (capped at 100000000) and returns the fraction
// d - trunc(d); returns 0 for d <= 0 or when the cap is hit.
uint32_t DynAccumulate(uint8_t* counter, uint32_t d);
// 0x0035dd00: odometer: step = |speed|(+0x6c8) * dt; +0x6d8 = DynAccumulate(+0x6dc, +0x6d8 + step);
// +0x6d4 += step (wrap at 8e7); if byte +0x56a == 1, +0x7b0 += step (wrap at 8e7). Nothing for speed < 0.
void DynOdometer(uint8_t* car);
// 0x00363538(car, s): |speed| +0x6c8 = s, +0x6d0 = s, maximum +0x6cc = max(+0x6cc, s).
void DynSetSpeed(uint8_t* car, uint32_t speed);
// 0x0036c9f8(rowA, rowB, rowC, e0, e1, yaw): Euler angles -> three 3-float rows (libm sinf/cosf).
void DynEulerToRows(uint8_t* rowA, uint8_t* rowB, uint8_t* rowC, uint32_t e0, uint32_t e1, uint32_t yaw);
// 0x0045c5a8: motion integration of a solver block: dt = (s[+0x3a0] - s[+0x38c]) * s[+0x4dc];
// increments s[+0x3c4..+0x3d0] * dt -> s[+0x3b4..+0x3c0], new pos/yaw s[+0x3a4..+0x3b0]; then 0x0045c898 and
// 0x0045c7e8.
void DynSolverIntegrate(uint8_t* s);
// 0x0045c898: swept xy box of the solver step (radius s[+0x388]) -> s[+0x3d4..+0x3e8].
void DynSolverSweptBox(uint8_t* s);
// 0x0045c7e8: rotates 8 local xy points (stride 68 bytes from s+8) by the new yaw (libm sincos) and translates
// them by the new position: results at s+32+68i, s+36+68i.
void DynSolverCorners(uint8_t* s);

} // namespace gt4::game
