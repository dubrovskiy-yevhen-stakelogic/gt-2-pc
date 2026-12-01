#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
namespace gt4::game::race {
bool StepDisplayInstrument(const GuestRam &ram, uint32_t function, uint32_t object, uint32_t dt);
void ConfigureDisplayInstrumentLimits(const GuestRam &ram, uint32_t display, int32_t entry, uint32_t sp,
                                      DisplayMessageExternals &ext); // 0039d218
// Native instrument-property methods, including the original empty base virtuals.
// False means the method is not yet bound and no changes were made.
bool SetDisplayInstrumentProperty(const GuestRam &ram, uint32_t function, uint32_t panel, uint32_t a1, uint32_t a2,
                                  uint32_t a3, uint32_t a4, uint32_t f12, uint32_t f13, DisplayMessageExternals &ext,
                                  uint32_t sp = 0);
} // namespace gt4::game::race
