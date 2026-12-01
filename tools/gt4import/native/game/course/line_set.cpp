#include "game/course/line_set.h"

namespace gt4::game {

namespace {
constexpr uint32_t kAdlnMagic = 0x4e4c4441u;   // "ADLN" (0x0046b230)
}

CourseLineDesc CourseLineDescribe(const GuestWords& mem, uint32_t lineSet, int32_t line) {
    CourseLineDesc d;
    const uint32_t table = mem(lineSet + 8);   // 0x0046a050: line pointer, 0 if there is no table
    const uint32_t ptr = table ? mem(table + static_cast<uint32_t>(line) * 4) : 0;
    const uint32_t header = mem(mem(lineSet) + 0x9c);
    if (mem(header) == kAdlnMagic) {
        d.count = mem(ptr);      // 0x0046a070
        d.points = ptr + 0x40;   // 0x0046a090
        d.stride = 0x40;
        d.adln = 1;
    } else {
        d.count = mem(ptr);
        d.points = ptr + 4;
        d.stride = 0x28;
        d.adln = 0;
    }
    return d;
}

uint32_t CourseLinePoint(const CourseLineDesc& d, int32_t index) {
    return d.adln ? d.points + static_cast<uint32_t>(index) * 64u : d.points + static_cast<uint32_t>(index) * 40u;
}

uint32_t CoursePitLineHeading(const GuestWords& mem, uint32_t lineSet, int32_t index) {
    if (mem.Half(lineSet + 12) == 0) return 0;
    return mem(CourseLinePoint(CourseLineDescribe(mem, lineSet, 4), index) + 0x24);
}

} // namespace gt4::game
