#pragma once
// Native port of the dynamics step FUN_0034db30(conductor, 0) of CORE.GT4 US 1.01 and of its remaining direct
// callees / conductor virtual targets (DynamicsConductorSinglePlayer). Paths that never ran in our states are
// refused by the *Accepts predicates before anything is written; the step itself refuses (returns false) when a
// nested port refuses, and its caller restores memory (gt4verify / gt4hybrid adapter snapshot).
// Verified by gt4verify rows dyn_* / cap_dyn_* / cap_phys_dynamics_step (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// ---- small per-car / conductor callees ----
// 0x0034c0e0(cond): countdown halfword cond +0xcbf4; refused when it would reach 0 (display call 0x003b76f0).
bool StepCountdownAccepts(const GuestRam& g, uint32_t cond);
void StepCountdown(const GuestRam& g, uint32_t cond);
// 0x0034c210(cond): [[cond] + 188] > 0 (0x0034c1c8 with index -1).
uint32_t StepReplayActive(const GuestRam& g, uint32_t cond);
// 0x0034db88..0x0034dcb4: clear transient car flags and advance replay interpolation.
// Returns whether this frame executes the simulation body; countdown/pair-state tail always runs.
bool PhysStepFramePrepare(const GuestRam& g, uint32_t cond);
// 0x00350308(car): p +1544 = 0 unless p +1548 == 2.
void PhysClearCounter1544(const GuestRam& g, uint32_t car);
// 0x00355e10(car): car +1933 = 0 when spec +564 == 7 (0x00355d48).
void PhysClearFlag1933(const GuestRam& g, uint32_t car);
// 0x0035ca60 / 0x0035d1d0(car): only spec +50 != 1 (0x0035c7c8 false: nothing to do) is supported.
bool PhysSpecType1Absent(const GuestRam& g, uint32_t car);
// 0x003658d8(cond, i): order[i] (cond +0xf8a4).
uint32_t DynOrderEntry(const GuestRam& g, uint32_t cond, uint32_t i);
// 0x00366588(cond): supported only when [[cond] + 196] == 0 (nothing to do).
bool RaceStartIdle(const GuestRam& g, uint32_t cond);
// 0x003c0e78(shell = [cond]): 0, accepted when shell +132 is 0 or its vtable +664 is 0x00389df8 (returns 0).
bool ShellQueryAccepts(const GuestRam& g, uint32_t shell);
// 0x003f28b8(car): supported only when spec +4215 == 0 (nothing to do).
bool PhysSpec4215Absent(const GuestRam& g, uint32_t car);
// 0x003f3368(car): car +1732 = (0.9 < p +1172 && p +1318 == 11).
void PhysHighSpeedFlag(const GuestRam& g, uint32_t car);
// 0x00352ea0(car): unless spec +50 == 4: tyre temperature w[+0xa8] per wheel (cond +4 +0x69, 0x00367d30: slip
// speeds, load and heat w[+0xb4] against the block's ambient / range, clamped) and tyre wear (cond +4 +0x68, 0x00367d20:
// w[+0xb0] = 0, then unless p +1201 bit 0x10 the wear rate of wheel record 0x00360f80 into w[+0xac] / byte w[+0xb0]).
void PhysTyreTemp(const GuestRam& g, uint32_t car);
// 0x00353218(car): penalty flags (p +1474, p +1201 bits 4 / 8; with the wear model also worn-out tyres). Refused:
// conductor vf384 / vf352 not the known targets, CarLapState unsupported.
bool PhysPenaltyFlagsAccepts(const GuestRam& g, uint32_t car);
void PhysPenaltyFlags(const GuestRam& g, uint32_t car);
// 0x00354a78(car): controller report (0x00426ea0 -> 0x0043d520). Refused: unknown virtual targets, report kind 1 / 2.
bool PhysControllerReportAccepts(const GuestRam& g, uint32_t car);
void PhysControllerReport(const GuestRam& g, uint32_t car);
// 0x0035eeb8(a, b, c, d): per axis k < 6 keeps a[k] + b[k] inside +-0x006208b8[k] (b and c / d adjusted).
void FfbLimit(const GuestRam& g, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
// 0x0035f658(cond): force-feedback springs (0x0035f420 / 0x0035f090 state 0, no device: 0x0035edd8 returns 0).
bool PhysForceFeedbackAccepts(const GuestRam& g, uint32_t cond);
void PhysForceFeedback(const GuestRam& g, uint32_t cond);
// Body of the force-feedback frame task 0x0035f700 (runs while 0x006208b0 != 0, i.e. in the menus and while the real
// start loads): 0x0035f090(0x006208e8, 0x00620900, 0) after its one-time blocks, then 0x0035ee50(a, a) on 0x008439b8 /
// 0x008439d0 and 0x00843a18 = 0x0035edd8 (no device: 0). Same acceptance as the step's (state 0x00620934 == 0, one-time
// flags set, lazy device present without a USB device); the flag 0x006208b0 is the caller's test.
bool PhysForceFeedbackFrameTaskAccepts(const GuestRam& g);
void PhysForceFeedbackFrameTask(const GuestRam& g);
// 0x00359008(cond, i): race progress of car i (0x00358608, session natives) then pit rules 0x0035b060.
// Returns false (memory unchanged) for an unsupported case.
bool PhysRaceProgress(const GuestRam& g, uint32_t cond, uint32_t i);

// ---- conductor virtual targets (DynamicsConductorSinglePlayer) ----
// Known target of conductor vtable entry `off` with this-adjust 0.
bool CondVirtualIs(const GuestRam& g, uint32_t cond, uint32_t off, uint32_t target);
// 0x00358558(cond, car) via 0x003585f0 (vf264): course distance of the car (0x003955e8 -> 0x003e6858).
bool CondCarDistanceAccepts(const GuestRam& g, uint32_t car);
uint32_t CondCarDistance(const GuestRam& g, uint32_t cond, uint32_t car);
// 0x00359238(cond) via 0x003479d0 (vf8): supported when every checked flag pair agrees (nothing to do).
bool CondFlagPairsIdle(const GuestRam& g, uint32_t cond);
// 0x00359238 itself (SinglePlayer only) through the session native LapReport (row session_lap_report).
bool CondLapReportAccepts(const GuestRam& g, uint32_t cond);
bool CondLapReport(const GuestRam& g, uint32_t cond);
// 0x00357e80(cond) via 0x00347910 (vf120): race clocks cond +0xf89c / +0xf898 += 50 (clamped).
bool CondClockAccepts(const GuestRam& g, uint32_t cond);
void CondClock(const GuestRam& g, uint32_t cond);
// 0x003659e8(cond, pa, pb, $f12) order comparator; 0x00365bc0(cond) via vf24: insertion sort of the order array
// and positions car +1459.
int32_t CondCompareCars(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb);
bool CondSortAccepts(const GuestRam& g, uint32_t cond);
void CondSort(const GuestRam& g, uint32_t cond);
// 0x00365790(cond, pa, pb, $f12) via vf32: draft factor, returns $f0 and writes pb +1092.
bool CondDraftAccepts(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb);
uint32_t CondDraft(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb, uint32_t f12);

// ---- the step ----
struct DynVu0 {
    uint32_t r = 0;
    uint32_t vf1[4] = {}, vf2[4] = {}, acc[3] = {};
};
// 0x003f71c8(car) with the car controller 0x00403260 (sp = 0x003f71c8 entry sp).
bool CarControllerDispatchAccepts(const GuestRam& g, uint32_t car);
bool CarControllerDispatch(const GuestRam& g, uint32_t car, uint32_t sp, DynVu0* vu);
// 0x0034da70(cond) via 0x003478c8 (vf104): solver gather / step / pose sync. False if the solver refused.
bool CondCollisionPass(const GuestRam& g, uint32_t cond);
// Entry checks that do not depend on state the step itself changes.
bool PhysDynamicsStepAccepts(const GuestRam& g, uint32_t cond, uint32_t skipFirst);
// FUN_0034db30(cond, a1 = 0); sp = entry sp. False = refused (memory may be partly written; caller restores).
bool PhysDynamicsStep(const GuestRam& g, uint32_t cond, uint32_t skipFirst, uint32_t sp, DynVu0* vu);
// The callee (entry address) of the last refusal of PhysDynamicsStep on this thread ("" after a success).
const char* PhysDynamicsStepLastRefusal();

} // namespace gt4::game::physics
