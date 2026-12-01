#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/replay_transition.h"
namespace gt4::game::race {
uint32_t FindModelTag(const GuestRam& r, uint32_t model, uint32_t tag); // 00454b08
uint32_t FindModelPartName(const GuestRam& r, uint32_t model, uint32_t part); // 00454a78
void InitCarModelDisplay(const GuestRam& r, uint32_t handle, ReplayExternals& ext); // 00450d88
uint32_t LayoutModelInstance(const GuestRam &r, uint32_t model, uint32_t instance); // 00454650
void BindModelChannels(const GuestRam &r, uint32_t model, uint32_t instance, uint32_t names,
                       uint32_t count); // 004547b0
void RunModelPhase(const GuestRam &r, uint32_t model, uint32_t phase, uint32_t instance,
                   ReplayExternals &ext); // 00457300
void InitModelInstance(const GuestRam &r, uint32_t model, uint32_t instance, uint32_t names, uint32_t count,
                       ReplayExternals &ext); // 00454698
} // namespace gt4::game::race
