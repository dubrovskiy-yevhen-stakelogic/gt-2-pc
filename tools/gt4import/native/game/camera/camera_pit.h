#pragma once
// Pit cameras of the race camera port (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// CameraSys::CameraPitIn (view +344, vtable 0x0067ae00, mode-0 race state 1 = the view's car stands in its pit box
// with the crew working) and CameraSys::CameraInterrupt (view +348, vtable 0x0067acb8, race state 2). Both share vf10
// 0x0037dc78, which follows the pit crew's camera: the chief Mot1 of the crew object P = race + 13864 (RacePS2Base
// vf134 0x0033cb70 -> 0x003cd0a0 -> 0x003cc010: camera command 0x0b, named floats CameraCoord / TargetCoord placing
// eye / target / up in the car, pit-box or crew frames 0x003cb2c0, perspective command 0x0a). Transcribed from the
// R5900 code; memory through Cam, EE FPU semantics, refusal / rollback contract of cam_core.h.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

// 0x00377898 (interrupt = false, camera view +344) / 0x00377968 (true, view +348) (mgr, org, a2, k, flags = $t0,
// out = $t1): mode-0 race states 1 / 2. Starts the camera (vf +312) when it is not the current camera of view k or
// flags has 2 or 4, then view +300 = camera, out[0] = 1 and (pit-in only) out[8] = 0.5. Does not change flags.
void PitModeSelect(Cam& c, uint32_t mgr, uint32_t k, uint32_t flags, uint32_t out, bool interrupt);

// CameraPitIn::vf39 0x0037dbf8 / CameraInterrupt::vf39 0x0037e3f8 (cam, view): start (CameraVariable::vf11 reset,
// wander states +396 / +408, last eye +420, state byte +384, kind +328 = 7 / 8, source +432 = 0 / 1).
void PitCamStart(Cam& c, uint32_t cam, uint32_t view, bool interrupt);

// vf10 0x0037dc78(cam, race = DesignerStep's org, pad (unused), view) of both classes: one frame (view matrix
// cam +256, distance +8, fov +12). The original returns 1. sp = its stack pointer (368-byte frame; the locals the
// original keeps there are written at their guest addresses).
void PitCamUpdate(Cam& c, uint32_t cam, uint32_t race, uint32_t pad, uint32_t view, uint32_t sp);

// 0x003cd0a0(P, index, cond): the crew camera of car `index` into the crew block Q = P + 4 (eye +0, target +12,
// up +24, fov +36, camera valid +48, perspective valid +52); returns the new chief node id or -1. Exposed for the
// per-function capture rows.
int32_t PitCrewCamera(Cam& c, uint32_t p, int32_t index, uint32_t cond);

} // namespace gt4::game::camera
