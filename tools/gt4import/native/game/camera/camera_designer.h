#pragma once
// Native ports of the race camera "designer" of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// 0x00378f28 (per-frame camera step: history, CameraDesigner::vf10 0x0037c138, view matrix inverse -> eye, vf12
// 0x0037c048 lens), the parameter curves / springs it uses (0x003ddbc8, 0x00385098, 0x00384ee8 ..), the car bounding
// depth 0x003fd260 and the VU0 helpers 0x004a0690 / 0x004a06f0 (VU0 lock) and micro routines 0x900 / 0x930
// (matrix push / pop on VU0 data memory through vi13). sp arguments are the caller's stack pointer: the original's
// locals are kept at their guest stack addresses. Refusals: cam_core.h.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

// 0x00378f28(cam, race, pad, view, noise): `noise` = manager + 2496 (RNG state block of the designer springs).
void DesignerStep(Cam& c, uint32_t cam, uint32_t race, uint32_t pad, uint32_t view, uint32_t noise, uint32_t sp);

// VU0 helpers shared with the other camera code.
void Vu0Lock(Cam& c);     // 0x004a0690
void Vu0Unlock(Cam& c);   // 0x004a06f0
void Vu0Push(Cam& c);     // 0x004a53f8: VCALLMS 0x900
void Vu0Pop(Cam& c);      // 0x004a5400: dirty byte 0x70002000 = 1, VCALLMS 0x930

} // namespace gt4::game::camera
