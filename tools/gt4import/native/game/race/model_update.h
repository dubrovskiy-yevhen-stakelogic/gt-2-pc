#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/replay_transition.h"
namespace gt4::game::race {
void UpdateTextureAnimation(const GuestRam &r, uint32_t texture, int32_t selector, uint32_t dt); // 00498f88
void UpdateRaceModel(const GuestRam &r, uint32_t model, ReplayExternals &ext);                   // 00390c90
void UpdateCarDisplay(const GuestRam &r, uint32_t handle, uint32_t dt, ReplayExternals &ext);    // 004511e0
uint32_t ModelWheelControl(const GuestRam &r, uint32_t car, int32_t wheel);                      // 003f2e10, f12 unused
} // namespace gt4::game::race
