#pragma once
// Native host routines of the in-race car setup 0x00363b10 (CORE.GT4 US 1.01, SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): the AI start-line pose, the AI driver start state and parameter
// unpackers, the course grid / lap queries, and NativeRaceHost, which answers every RaceHost call of
// carparams::RaceCarSetup natively. Guest memory in, guest memory out; *Accepts predicates are side-effect free and
// are checked before anything is written. Verified by gt4verify rows cap_setup_* (docs/research/game_shell.md).
#include <cstdint>
#include <string>

#include "game/physics/ai_guest.h"
#include "game/physics/carsetup.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// 0x0046ade8(lineSet, line, &cell, &x, &y, &h, &yaw, flag, $f12 = distance): start pose on the AI line `line`
// (substituted by 0x0046bb48) at a course distance, ground height by 0x0046a0c8, yaw towards the point 10 m ahead.
// Returns 0 when no line exists, else 1. Refused when a line sample is not produced (the original then reads stale
// stack words) or the course length is not positive (the original loops forever).
bool LinePoseAccepts(const GuestRam& g, uint32_t lineSet, int32_t line, uint32_t flag, uint32_t distance);
uint32_t LinePose(const GuestRam& g, uint32_t lineSet, int32_t line, uint32_t outCell, uint32_t outX, uint32_t outY,
                  uint32_t outH, uint32_t outYaw, uint32_t flag, uint32_t distance);
// 0x0034c5e0(cond, &cell, &x, &y, &h, &yaw, lapOffset, grid): the rolling-start pose of a car (0x0046ade8 on line
// `grid`, 6 when grid == -1). Returns 0 / 1 / -1 (negative lap offset). Needs the conductor virtuals vf42 / vf43.
bool StartPoseAccepts(const GuestRam& g, uint32_t cond, int32_t lapOffset, int64_t grid);
int32_t StartPose(const GuestRam& g, uint32_t cond, uint32_t outCell, uint32_t outX, uint32_t outY, uint32_t outH,
                  uint32_t outYaw, int32_t lapOffset, int64_t grid);
// 0x0034c760(cond, i) -> 0x0046bda0(cond + 0xda50, i): 8 - i when the line set's s16 +12 is non-zero, else 0.
int32_t LaneMirror(const GuestRam& g, uint32_t cond, int32_t i);
// 0x003f1bd8(cond, kind, i, a3) for kind 1 (0x003f1790), 2 (0x003f1890), 3 and kinds outside 1..10 (-1).
bool AiRequestAccepts(const GuestRam& g, uint32_t cond, uint32_t kind);
int64_t AiRequest(const GuestRam& g, uint32_t cond, uint32_t kind, int32_t i);
// 0x003f1890(cond, i): pace / line bytes of the AI driver of car i from the tables 0x006220a8.., conductor vf6.
void AiStartLine(const GuestRam& g, uint32_t cond, int32_t i);
// 0x0046bec0(lineSet, i, &pos, &dir, &cell): pit-box start pose = point 8 - i (0x0046bda0) of line 4 (pit lane):
// pos = point +4..+12, dir = point +28..+36, cell = s16 point +16. Writes nothing when the line set's s16 +12 is 0
// (the caller then reads stale stack words: refused).
bool PitStartPoseAccepts(const GuestRam& g, uint32_t lineSet);
void PitStartPose(const GuestRam& g, uint32_t lineSet, int32_t i, uint32_t outPos, uint32_t outDir, uint32_t outCell);
// 0x0046b108(lineSet, $f12 x, $f13 z, $f14 distance): nearest of the lines 0x00624020[0..2] at the distance (6 when
// none is within 100 m). Refused when a sample of an existing line is not produced.
bool GridLineAccepts(const GuestRam& g, uint32_t lineSet, uint32_t x, uint32_t z, uint32_t distance);
int32_t GridLine(const GuestRam& g, uint32_t lineSet, uint32_t x, uint32_t z, uint32_t distance);
// 0x004639e0(drv, mode): AI driver start state (random seed, memset +120, line mode / substitute, sensors).
// mode -1 uses 0x004639b0 (GridLine at the car position).
bool AiResetAccepts(const GuestRam& g, uint32_t drv, int32_t mode);
void AiReset(const GuestRam& g, uint32_t drv, int32_t mode);
// 0x00463ae0(car, flag): AI start flag drv +26.
void AiStartFlag(const GuestRam& g, uint32_t car, uint32_t flag);
// 0x00466c20(drv, slot, kind): unpack of the drive table (0x00466b90) into the AI parameter block (0x00463bb8).
void AiDriveParams(const GuestRam& g, uint32_t drv, uint32_t slot, uint32_t kind);
// 0x00467148(drv, slot): per-grid-slot skill scaling.
void AiGridSkill(const GuestRam& g, uint32_t drv, uint32_t slot);
// 0x004673d8(drv, phys): AI parameter block +112 / +116 from the physics block.
void AiMassParams(const GuestRam& g, uint32_t drv, uint32_t phys);
// 0x00469440 -> 0x00468ee8(0x00623e50, 0x00623fb8): global AI tuning block unpack.
void AiTuneInit(const GuestRam& g);
// 0x00469468: 0x00623e5b / 0x00623e5a from 0x00623ff7 / 0x00623ff0.
void AiTuneCopy(const GuestRam& g);
// 0x0034c470(cond): 1 when the goal distance (vf39) is inside [1, length - 1].
uint32_t GoalInside(const GuestRam& g, uint32_t cond);

// RaceHost for carparams::RaceCarSetup with every call answered natively. An unexpected routine sets `error` and
// returns zeros; NativeCarSetupAccepts rules those cases out beforehand.
class NativeRaceHost : public gt4::game::carparams::RaceHost {
public:
    explicit NativeRaceHost(const GuestRam& g) : g_(g) {}
    gt4::game::carparams::HostResult Call(uint32_t fn, std::initializer_list<uint64_t> args,
                                          std::initializer_list<uint32_t> fargs, uint32_t frame) override;
    std::string error;
    uint64_t calls = 0;

private:
    GuestRam g_;
};

// Side-effect-free predicate: RaceCarSetup(a) with NativeRaceHost reaches only ported routines (conductor vtable
// targets, line samples produced, 0x0046bec0 outputs written for start kinds 6 / 7). The mode -1 AI reset samples
// the line at the placed car, so NativeRaceHost checks it at the call and sets `error`. `why` names the failing
// condition.
bool NativeCarSetupAccepts(const GuestRam& g, const gt4::game::carparams::RaceCarArgs& a, std::string* why = nullptr);

} // namespace gt4::game::setup
