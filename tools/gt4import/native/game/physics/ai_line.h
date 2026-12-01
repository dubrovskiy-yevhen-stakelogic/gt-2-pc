#pragma once
// Native ports of the AI racing-line follower of CORE.GT4 US 1.01 (EnemyLineProcessorOld / AI driver side),
// bit for bit (decision D2). Lines come from the course's AI-line block (ADLN, docs/formats/crs.md): a line is
// {u32 n, pad to 0x40, n x 0x40-byte points}; a point is {u8 arc flag, f32 x +4, f32 y +8, f32 h +0xc, s16 +0x10,
// f32 distance +0x14, f32 radius +0x18, f32 heading +0x24}. Non-ADLN courses use 0x28-byte records.
// Verified on oracle captures by gt4verify rows "cap_ai_*" (docs/research/physics_port.md).
//
// Objects: `lineSet` = the AI line set (a0 of 0x0046b480): +0 course object (its +0x9c = AI-line block header,
// CourseLength through 0x00395400), +8 table of line pointers.
#include <cstdint>

#include "game/course/line_set.h"
#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// The line descriptor now lives in gt4course (game/course/line_set.h); these names forward to it.
using AiLineDesc = gt4::game::CourseLineDesc;

uint32_t AiLineCourseLength(const GuestRam& g, uint32_t lineSet);                  // 0x0046a0b0 -> raw float
AiLineDesc AiLineDescribe(const GuestRam& g, uint32_t lineSet, int32_t line);      // 0x00469f08
uint32_t AiLinePoint(const AiLineDesc& d, int32_t index);                          // 0x00469fc8

// 0x0046b310(desc, hint, outEnd, outStart, $f12 = distance): finds the segment containing `distance`.
// Returns 1 (before point 0: start = n-1, end = 0), 2 (after the last point), 3 (found), 0 (not found).
// `writeEnd`/`writeStart` receive the indices (guest addresses of the s32 outputs).
int32_t AiLineFindSegment(const GuestRam& g, const AiLineDesc& d, int32_t hint, uint32_t outEnd, uint32_t outStart,
                          uint32_t distance);

// 0x0046b480(lineSet, line, hint, &x, &y, &h, &tagStart, &tagEnd, $f12 = distance): point of the line at a course
// distance (straight or arc interpolation). Returns the start index of the segment, or -1.
int32_t AiLinePointAt(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t outX, uint32_t outY,
                      uint32_t outH, uint32_t outTagStart, uint32_t outTagEnd, uint32_t distance);

// 0x0046b7b8: the same for line 4 (pit lane; straight interpolation, own search). Returns the start index or -1.
int32_t AiLinePointAtPit(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t outX, uint32_t outY,
                         uint32_t outH, uint32_t outTagStart, uint32_t outTagEnd, uint32_t distance);

// Host-output form of 0x0046b480 (pit = false) / 0x0046b7b8 (pit = true) for callers that keep the results in
// registers or their own stack frame. `written` = x/y/h were produced (tags are always set, 0 when not found).
struct AiLineSample {
    uint32_t x = 0, y = 0, h = 0;
    int32_t tagStart = 0, tagEnd = 0;
    bool written = false;
};
int32_t AiLineSampleAt(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t distance, bool pit,
                       AiLineSample* out);

// 0x00464868(lineSet, pos, line, hint, &dx, &dy, $f12 = ahead): look-ahead target at least 5 m (planar) from `pos`
// (car +0x104; the car's lap distance is pos +0x4a4), stepping the look-ahead by 1 m up to 9 times.
// Returns the final look-ahead (raw float); dx/dy = target - pos.
uint32_t AiLookAhead(const GuestRam& g, uint32_t lineSet, uint32_t pos, int32_t line, int32_t hint, uint32_t outDx,
                     uint32_t outDy, uint32_t ahead);
// Host-output form (dx/dy returned instead of stored to guest memory).
uint32_t AiLookAheadHost(const GuestRam& g, uint32_t lineSet, uint32_t pos, int32_t line, int32_t hint, uint32_t* outDx,
                         uint32_t* outDy, uint32_t ahead);

} // namespace gt4::game::physics
