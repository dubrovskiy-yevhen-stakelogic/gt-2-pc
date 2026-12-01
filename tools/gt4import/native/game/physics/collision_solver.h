#pragma once
// Native ports of the contact / collision part of the per-frame car motion solver (EnemyLineProcessorOld,
// driver 0x0045bb60) of CORE.GT4 US 1.01, bit for bit (decision D2). `s` = guest address of a solver block
// (EnemyLineProcessorOld + 0x10 + i*0x4f0; layout notes in src/game/physics/solver.h): 8 outline points of 68
// bytes at +8 (local x/y +8/+12, world x/y +24/+28, flags +40, +44), t0 +0x38c, pos +0x390..+0x398, yaw +0x39c,
// t1 +0x3a0, published pos/yaw +0x3a4..+0x3b0, step +0x3b4..+0x3c0, velocity +0x3c4..+0x3d0, contact state
// +0x3f0..+0x404, mode +0x430, car +0x450, block array +0x4a8, pair thresholds +0x4c4 + 4*j, time scale +0x4dc.
// Verified on oracle captures by gt4verify rows "cap_col_*" (docs/research/physics_port.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

void SolverOutlineFromPose(const GuestRam& g, uint32_t s);              // 0x0045c750
void SolverClearContact(const GuestRam& g, uint32_t s);                 // 0x0045c648
void SolverFlagLateContact(const GuestRam& g, uint32_t s, uint32_t t);  // 0x0045db78 ($f12 = t)
void SolverSetContactMode(const GuestRam& g, uint32_t s, uint32_t m);   // 0x0045c530
void SolverTranslate(const GuestRam& g, uint32_t s, uint32_t dx, uint32_t dy);  // 0x0045cbb8
uint32_t SolverWrapTurns(uint32_t a);                                   // 0x0045c928 (only |a| >= 8 turns)
uint32_t SolverClampSpin(uint32_t w);                                   // 0x0045c9b0 (|w| < 62.83)
void SolverPublish(const GuestRam& g, uint32_t s);                      // 0x0045c9f8
void SolverAdvanceTo(const GuestRam& g, uint32_t s, uint32_t t);        // 0x0045c668 ($f12 = t)
void SolverSeparatePair(const GuestRam& g, uint32_t s, int32_t other);  // 0x0045fad0 (car-car overlap push-out)
void SolverSettle(const GuestRam& g, uint32_t s, uint32_t f12);         // 0x0045ca60
void SolverContactLevel(const GuestRam& g, uint32_t s, uint32_t car);   // 0x0045cc60
void SolverWallSlide(const GuestRam& g, uint32_t s);                    // 0x0045d0e0 (points held on a wall line)
void SolverPointContacts(const GuestRam& g, uint32_t s);                // 0x0045e9d8 (car-car point/edge contacts)
uint32_t SolverPairTimeOfImpact(const GuestRam& g, uint32_t s, int32_t j);  // 0x0045ecb0 (car-car TOI, v0 = 1 if recorded)
// 0x00395a38: walls of the course near the xz box; `visit(g, wallVertex, ctx)` per candidate (guest callback)
void CourseWallQuery(const GuestRam& g, uint32_t course, uint32_t cell, uint32_t xMin, uint32_t zMin, uint32_t xMax,
                     uint32_t zMax, void (*visit)(const GuestRam&, uint32_t, uint32_t), uint32_t ctx);
void SolverWallToiVisit(const GuestRam& g, uint32_t w, uint32_t s);     // 0x0045d550 (callback of 0x0045d8e0)
uint32_t SolverWallToi(const GuestRam& g, uint32_t s);                  // 0x0045d8e0 (earliest wall hit, v0)
void SolverWallPushVisit(const GuestRam& g, uint32_t w, uint32_t s);    // 0x0045dbb8 (callback of 0x0045df80)
void SolverWallPush(const GuestRam& g, uint32_t s);                     // 0x0045df80 (end pose out of the walls)

// Car hit events: side effects of every collision impulse (hit signal state car +0x788, conductor rule
// counters car +0x104 + 1550/1582, feedback level car +0x104 + 1544..1549).
bool SolverTakeUnsupported();   // true (and cleared) if a conductor hit handler other than 0x0035fcc8 was met
void CarHitSignal(const GuestRam& g, uint32_t car, uint32_t kind, int32_t level);                 // 0x0035c848
void ConductorHitRule(const GuestRam& g, uint32_t c, uint32_t car, int32_t type, uint32_t idx, uint32_t strength);  // 0x0035fcc8
void CarHitFeedback(const GuestRam& g, uint32_t car, int32_t type, uint32_t idx, uint32_t strength);  // 0x00350328
void CarHitEvent(const GuestRam& g, uint32_t car, int32_t type, uint32_t idx, uint32_t strength);     // 0x00350530

// Wall impulse response (globals: restitution 0x00846634, friction 0x0084663c).
void SolverWallSnap(const GuestRam& g, uint32_t s);                                                // 0x0045e450
void SolverWallFriction(const GuestRam& g, uint32_t s, const uint32_t j[2], const uint32_t pv[2], uint32_t out[3]);  // 0x0045e898
void SolverWallImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t rot[4], const uint32_t pv[2]);  // 0x0045e288
void SolverWallPointResponse(const GuestRam& g, uint32_t s);                                       // 0x0045e028
void SolverWallEdgeImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t pv[2], const uint32_t n[2],
                           const uint32_t r[2]);                                                   // 0x0045e768 (no captures)
void SolverWallEdgeResponse(const GuestRam& g, uint32_t s);                                        // 0x0045e570 (no captures)

// Car-car impulse response (global restitution 0x00846630).
uint32_t SolverCarImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t rs[4], const uint32_t ro[4]);  // 0x0045f5f8
void SolverCarSeparate(const GuestRam& g, uint32_t s, const uint32_t rs[4], const uint32_t ro[4]);     // 0x0045f928
void SolverCarResponse(const GuestRam& g, uint32_t s);                                              // 0x0045f340

// 0x0045bb60(p = EnemyLineProcessorOld + 4?: +0 conductor, +4 count, blocks at +12 + i*0x4f0): the whole per-frame
// motion/contact solve (begin, up to two contact events with impulse response, settle, wall push, publish).
void SolverStep(const GuestRam& g, uint32_t p);
// 0x0045bf20(p, i): the solve of block i alone (time trial: DynamicsConductorFreeRun::vf13 0x0034db10 ->
// 0x0034daa8): contact mode 0, up to two wall events, settle / wall push / publish / contact level.
void SolverStepSingle(const GuestRam& g, uint32_t p, int32_t i);

} // namespace gt4::game::physics
