#pragma once
// Course line-set readers shared by the car physics (gt4game) and the AI driver (gt4ai): the line descriptor of
// 0x00469f08 / 0x0046a050 / 0x0046a070 / 0x0046a090 / 0x0046b230 and point addressing 0x00469fc8 of CORE.GT4 US 1.01
// (docs/formats/crs.md, ADLN). Library gt4course sits below both (gt4ai -> gt4game -> gt4course -> gt4ee).
// `lineSet`: +0 course object (its +0x9c = AI-line block header), +8 table of line pointers, s16 +0xc line count.
#include <cstdint>

#include "game/guest/words.h"

namespace gt4::game {

// A line descriptor as built by 0x00469f08 (8+ bytes on the caller's stack).
struct CourseLineDesc {
    uint8_t adln = 0;        // +0: 1 = ADLN 0x40-byte points, 0 = 0x28-byte records
    uint8_t stride = 0;      // +1: 0x40 / 0x28
    uint32_t count = 0;      // +4
    uint32_t points = 0;     // +8: guest address of point 0
};

CourseLineDesc CourseLineDescribe(const GuestWords& mem, uint32_t lineSet, int32_t line);   // 0x00469f08
uint32_t CourseLinePoint(const CourseLineDesc& d, int32_t index);                           // 0x00469fc8
// 0x0046be70(lineSet, index): heading (+0x24) of point `index` of line 4 (pit lane); 0 when s16 lineSet[+0xc] == 0.
uint32_t CoursePitLineHeading(const GuestWords& mem, uint32_t lineSet, int32_t index);

} // namespace gt4::game
