#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
namespace gt4::game::race {
void ReleaseTextureAnimationHold(const GuestRam &ram, uint32_t texture, int32_t selector);                // 004992f8
void AdvanceModelTextureAnimations(const GuestRam &ram, uint32_t model, int32_t selector, uint32_t dt);   // 00454c58
void ReleaseModelTextureHolds(const GuestRam &ram, uint32_t model, int32_t selector);                     // 00454de8
void AdvanceSingleModelTexture(const GuestRam &ram, uint32_t model, int32_t selector, uint32_t dt);       // 004504c8
void ReleaseSingleModelTextureHold(const GuestRam &ram, uint32_t model, int32_t selector);                // 00450528
void AdvanceCourseTextureAnimations(const GuestRam &ram, uint32_t course, int32_t selector, uint32_t dt); // 003974d8
void ReleaseCourseTextureHolds(const GuestRam &ram, uint32_t course, int32_t selector);                   // 00397768
void StartCourseCountdown(const GuestRam &ram, uint32_t course, uint32_t seconds); // 003973d0; raw f12
void RelocateCourseMinimap(const GuestRam &ram, uint32_t map);                     // 003beb58, GTCM plus embedded Tex1
} // namespace gt4::game::race
