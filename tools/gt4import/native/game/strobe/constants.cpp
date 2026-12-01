// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/constants.h"
#include <algorithm>

namespace gt4::game::strobe {
void ConstantPoolSet(const GuestRam &ram, uint32_t pool, uint32_t data, StorageExternals &ext) {
    ram.W32(pool + 16, data);
    uint32_t begin = ram.U32(pool + 4), end = ram.U32(pool + 8);
    if (!data) {
        ram.W32(pool + 8, begin);
        return;
    }
    const uint32_t count = ram.U16(data), oldCount = (end - begin) / 4;
    if (count < oldCount)
        ram.W32(pool + 8, begin + count * 4);
    else {
        const uint32_t added = count - oldCount;
        if (added) {
            if ((ram.U32(pool + 12) - end) / 4 < added) {
                const uint32_t capacity = oldCount + std::max(oldCount, added), next = ext.Allocate(16, capacity * 4);
                for (uint32_t i = 0; i < oldCount; ++i)
                    ram.W32(next + i * 4, ram.U32(begin + i * 4));
                for (uint32_t i = oldCount; i < count; ++i)
                    ram.W32(next + i * 4, 0);
                if (begin)
                    ext.Call(0x575da0, {begin});
                ram.W32(pool + 8, next + count * 4);
                ram.W32(pool + 12, next + capacity * 4);
                ram.W32(pool + 4, next);
                begin = next;
            } else {
                for (uint32_t i = 0; i < added; ++i)
                    ram.W32(end + i * 4, 0);
                ram.W32(pool + 8, end + added * 4);
            }
        }
    }
    uint32_t text = data + 2;
    for (uint32_t i = 0; i < count; ++i) {
        ram.W32(begin + i * 4, text);
        while (ram.U8(text++)) {
        }
    }
}
uint32_t ConstantPoolGet(const GuestRam &ram, uint32_t pool, uint32_t index) {
    return ram.U32(ram.U32(pool + 4) + index * 4);
}
} // namespace gt4::game::strobe
