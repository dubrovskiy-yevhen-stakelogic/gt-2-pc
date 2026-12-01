#pragma once
#include "game/strobe/properties.h"
namespace gt4::game::race {
void ResultConstruct(const GuestRam &ram, uint32_t self);    // 003dee70
void ResultRowInitialize(const GuestRam &ram, uint32_t row); // 003e0530
void ResultClockText(const GuestRam &ram, uint32_t output, int32_t milliseconds); // 003e0198
void ResultRowTime(const GuestRam &ram, uint32_t row, int32_t milliseconds, bool difference); // 003e0278
void ResultRowLaps(const GuestRam &ram, uint32_t row, int32_t laps, bool difference); // 003e0348
void ResultFinishTime(const GuestRam &ram, uint32_t self, uint32_t row, uint32_t time, uint32_t laps,
                      bool timedRace); // 003e0030 / 003e00b0
void ResultInitialize(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t mode, uint32_t sp,
                      strobe::PropertyExternals &ext);                                            // 003df050
void ResultStop(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext); // 003df210
} // namespace gt4::game::race
