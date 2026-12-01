#pragma once
// Native port of the race camera update CameraSys::CameraManager::vf22 0x00372df8 of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2), modes 0 (0x00374e90) and 1 (0x003751f0), the mode change 0x003747b8 and
// the end-of-camera switch 0x00377170 / 0x00376d90 (CameraDesigner / CameraOnBoard starts), with its per-view state
// (camera_view.h) and the designer (camera_designer.h). Manager layout used here: +0 vtable, +4 RNG word,
// +16 + 412 k view state k (k < +2488), +224 + 412 k controller block, +2496 designer noise block, +2752 / +2756 /
// +2760 frame outputs, +2764 frame counter, +2768 last race tick, +2772 + 4 k last view type, +2796 + 4 k flags,
// +2944 sound-level block, +3100 / +3104 / +3116 course marker state.
// Every unsupported case (other modes, paths outside the measured coverage, unknown classes) refuses and leaves memory,
// scratchpad, VU0 registers and VU0 data memory unchanged (cam_core.h). docs/research/game_shell.md section 6.
#include <cstdint>
#include <functional>

#include "game/math/vu0_regs.h"
#include "game/physics/ai_guest.h"

namespace gt4::game::camera {

struct CameraCall {
    uint32_t manager = 0, race = 0, a2 = 0, a3 = 0;
    uint32_t sp = 0;    // stack pointer at the entry of 0x00372df8 (the original's locals are kept at their addresses)
    uint32_t tid = 0;   // GetThreadId of the calling thread (the race frame thread)
};

// DEV observer (tools/gt4replayoracle camera lockstep): when set, CameraFrame calls it right before (phase 0) and
// after (phase 1, only when the update was accepted) its vf22 update CameraUpdate, with the guest memory, the call and
// the native camera's VU0 image. Null in the product (no effect on the race).
using CameraUpdateObserver = void (*)(void* context, int phase, const gt4::game::physics::GuestRam& g, const CameraCall& call,
                                      const Vu0Regs& vu, const uint8_t* vuData);
extern CameraUpdateObserver g_cameraUpdateObserver;
extern void* g_cameraUpdateObserverContext;

// Returns false (and `why`) when refused; nothing was written then.
bool CameraUpdate(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, const CameraCall& call,
                  const char** why);

// Fresh VU0 register image of the native camera: all zero except vf0 = (0, 0, 0, 1.0). The camera keeps no VU0
// state it did not write itself (vf28..vf31 are pushed / popped around its matrix work on the VU0 data stack, vi13),
// so the native camera starts from this image (no copy of the original's VU0 state).
Vu0Regs CameraVuInit();

// CameraManager::vf22 at the real race start: RaceBase vf 0x180 0x00388b50 -> RaceBase::vf26 0x00387e38 (manager =
// race + 128) -> vf22(manager, race + 108, race + 112, 1) on the real start thread (tid 1), sp = its entry stack
// pointer. vu / vuData: the native camera's VU0 image (CameraVuInit, 4 KiB data). Nothing written when refused.
bool CameraRaceStartUpdate(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, uint32_t race,
                           uint32_t sp, const char** why);

// Product camera frame after the dynamics step (order of the original's frame, measured with GT4_CAM_SITES in the DEV
// loop): RacePS2Base::vf43 head (CameraFrameRng), the BGM beat tracker with no track (RaceBgmTrackNoTrack), vf22
// from RaceBase::vf75 0x00389b08 (jalr at 0x00389d00: manager = race vf +208, a1 = race +108, a2 = race +112,
// a3 = race +3396 == 0, sp = vf75's frame = the step site sp, the step 0x0034db30 being called from the same frame),
// RacePS2Base::vf76 (HeadTrackMatrix), then the draw list: DrawFarClip, ViewMatrix and ViewSetup(course pack +128
// object, drawSp). tid: frame thread id (VU0 lock owner, transient: the unlock restores -1). On success rows[16] =
// the GS camera rows 0x0084b020..0x0084b05f (right, up, forward, eye). minusZ = the current camera of view 0 is a
// CameraDesigner: its projection (vf +104 0x0037c098 -> 0x00379588 -> 0x003fb4c0, the perspective matrix with -1.0 in
// row 2 / column 3 at 0x003fb584, multiplied onto VU0 context 1 by CameraManager::vf02 0x00373490 from 0x0033eab8)
// looks down -forward. proj = the VU0 context-1 projection of the frame (camera_render.h DrawProjection, run
// between DrawFarClip and ViewMatrix as in 0x0033eab8); mirror = the game draws the rear-view mirror pass this frame
// (camera_render.h MirrorShown). Every refusal leaves its part unwritten. A supplied musicFrame replaces
// the no-track update at the same point in the ordering; its backend exceptions propagate to the caller. A supplied
// crewFrame runs the rest of RacePS2Base::vf43 (pit crew frame 0x003d03e0, game/race/pit_crew.h) right after the RNG
// head; its refusal (false, reason in *why) stops the frame there.
bool CameraFrame(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, uint32_t race, uint32_t stepSp,
                 uint32_t drawSp, uint32_t tid, float rows[16], bool* minusZ, uint32_t proj[16], bool* mirror,
                 const char** why, const std::function<void()>& musicFrame = {},
                 const std::function<bool(const char**)>& crewFrame = {});

// Head of RacePS2Base::vf43 0x0033ca98 (frame thread, before the camera update): manager = RaceBase::vf26 0x00387e38
// (this + 128), the camera RNG word manager + 4 steps once (0x00579330) and seeds the race effects (0x003cc7f8:
// race + 13864 + 0x96d4). The pit crew frame 0x003d03e0 that follows is game/race/pit_crew.h (it writes the cars).
bool CameraFrameRng(const gt4::game::physics::GuestRam& g, uint32_t race, const char** why);

} // namespace gt4::game::camera
