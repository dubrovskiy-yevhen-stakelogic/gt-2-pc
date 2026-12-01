#pragma once
// Native ports of the per-frame car motion solver (EnemyLineProcessorOld + DynamicsConductor glue) of
// CORE.GT4 US 1.01. Byte images of guest structures in, raw EE float patterns, arithmetic via src/ee/fpu (D2).
// Verified on real oracle captures by gt4verify rows "cap_*" (docs/research/physics_port.md).
//   conductor = DynamicsConductor object image (cars at +0x6698 + i*0x10a0, solver input blocks at +0xdecc + i*0x4f0)
//   s         = solver block image (EnemyLineProcessorOld object + 0x10 + i*0x4f0, 0x4f0 bytes)
#include <cstdint>

namespace gt4::game::physics {

// 0x003f4b20: for every car i < count (s32 +0xf8a0, re-read each iteration) copy pos +0x104, vel +0x648,
// Euler/angular state (+0x66c..+0x688) and +0x5ac of car i into the solver input block i.
void SolverGatherCars(uint8_t* conductor);

// 0x0045c488 (a0 = s, $f12 = scale): starts a solver step: scale -> +0x4dc, t = 1.0 -> +0x3a0, t0 = 0 -> +0x38c,
// previous pos/yaw +0x390..+0x39c <- published +0x454.., +0x45c, +0x474, velocity/yaw rate +0x3c4..+0x3d0 <- +0x460..
// +0x468, +0x480, clears +0x434..+0x448. Then, if +0x3ec != 0, 0x0045c718 (shift the 8 outline points: 8 bytes
// +32 -> +24, stride 68), else +0x3ec = 1 and 0x0045c750 (outline points from the local xy at +8/+12 rotated by the
// previous yaw (libm sincos 0x0057d8a0) and translated by the previous position -> +24/+28).
void SolverBeginStep(uint8_t* s, uint32_t scale);

} // namespace gt4::game::physics
