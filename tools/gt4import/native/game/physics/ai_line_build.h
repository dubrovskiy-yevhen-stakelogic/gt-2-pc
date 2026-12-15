#pragma once
// Native port of the race-start AI line build of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// 0x0046b0a8(lineSet, course) -> 0x0046a510 (per line of the order table 0x00624018: course height probes, pit-box
// snapping of line 4, course distances, slope angles, arc lengths and heading steps), the ADLN relocation 0x0046b248,
// the height probe 0x0046a0c8, the slope probe 0x0046a140 and the course distance of a point 0x003955e8.
// Point layout (ADLN, 0x40 bytes): u8 arc +0, x +4, z +8, height +0xc, s16 cell hint +0x10, u8 surface +0x12,
// u8 +0x13, distance +0x14, radius +0x18, slope angles +0x1c / +0x20, heading +0x24, u8 flags +0x28..+0x2b,
// arc length +0x2c, height step +0x30, gradient +0x34. Floats are raw EE patterns (src/ee/fpu).
// Refused (checked by AiLineBuildAccepts before anything is written): a course block that is not ADLN (0x0046bcb0).
// Verified by gt4verify rows cap_ai_line_build / cap_ai_line_probe / cap_ai_line_slope / cap_course_point_distance.
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x0046a0c8($f12 x, $f13 z, $f14 y, course, &cell, &miss) -> $f0 ground height (0 on a miss; cell only on a hit).
uint32_t AiLineProbeHeight(const GuestRam& g, uint32_t course, uint32_t x, uint32_t z, uint32_t y, uint32_t* cell,
                           uint32_t* miss);
// 0x003955e8(course, point{x, y, z, s16 triangle | s16 cell << 16}) -> $f0 course distance; point[3] is updated.
uint32_t CoursePointDistance(const GuestRam& g, uint32_t course, uint32_t point[4]);
// 0x0046a140: ground height and the two slope angles around (x, z) at heading `yaw`. Outputs as the original's
// pointer arguments: height, angle1, angle2, surface class, record byte +50, attribute bit 0. Returns v0.
struct AiLineSlope { uint32_t height = 0, angle1 = 0, angle2 = 0, surface = 0, byte50 = 0, attr = 0; };
bool AiLineSlopeProbe(const GuestRam& g, uint32_t course, uint32_t x, uint32_t z, uint32_t y, uint32_t yaw,
                      uint32_t cell, AiLineSlope* out);
// 0x0046b248(adln): relocates the ADLN block once (line pointers, points flipped to (x, -z), heading + pi).
void AdlnRelocate(const GuestRam& g, uint32_t adln);

bool AiLineBuildAccepts(const GuestRam& g, uint32_t lineSet, uint32_t course);
// 0x0046b0a8(lineSet, course)
bool AiLineBuild(const GuestRam& g, uint32_t lineSet, uint32_t course, bool prepared = false);

} // namespace gt4::game::physics
