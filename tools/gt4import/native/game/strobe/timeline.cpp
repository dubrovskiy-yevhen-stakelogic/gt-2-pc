#include "game/strobe/timeline.h"

namespace gt4::game::strobe {
int32_t FrameAction(const GuestRam &ram, uint32_t timeline, int32_t frame) {
    uint32_t begin = ram.U32(timeline + 8), count = ram.U32(timeline + 12);
    const uint32_t end = begin + count * 4;
    while (count) {
        const uint32_t half = count / 2, middle = begin + half * 4;
        if (ram.S16(middle) < frame) {
            begin = middle + 4;
            count -= half + 1;
        } else
            count = half;
    }
    return begin != end && ram.S16(begin) == frame ? ram.S16(begin + 2) : -1;
}

namespace {
bool CharLess(const GuestRam &ram, int32_t left, int32_t right) {
    // 0x00605850 folds only the right operand, using the original character classification table.
    if (ram.U8(0x006d0e79u + static_cast<uint32_t>(right)) & 2)
        right -= 32;
    return left < right;
}
bool Less(const GuestRam &ram, uint32_t left, uint32_t leftSize, uint32_t right, uint32_t rightSize) {
    uint32_t i = 0;
    while (i != leftSize && i != rightSize) {
        if (CharLess(ram, ram.S8(left + i), ram.S8(right + i)))
            return true;
        if (CharLess(ram, ram.S8(right + i), ram.S8(left + i)))
            return false;
        ++i;
    }
    return i == leftSize && i != rightSize;
}
} // namespace
uint32_t LabelFrame(const GuestRam &ram, uint32_t timeline, uint32_t name) {
    uint32_t length = 0;
    while (ram.U8(name + length))
        ++length;
    uint32_t begin = ram.U32(timeline + 16), count = ram.U32(timeline + 20);
    const uint32_t end = begin + count * 12;
    while (count) {
        const uint32_t half = count / 2, middle = begin + half * 12;
        if (Less(ram, ram.U32(middle + 4), ram.U32(middle + 8) - 1, name, length)) {
            begin = middle + 12;
            count -= half + 1;
        } else
            count = half;
    }
    if (begin == end || Less(ram, name, length, ram.U32(begin + 4), ram.U32(begin + 8) - 1))
        return 0xffffffffu;
    return ram.U32(begin);
}
uint32_t Read16(const GuestRam &ram, uint32_t cursor) {
    const uint32_t p = ram.U32(cursor), result = ram.U8(p) | (static_cast<uint32_t>(ram.U8(p + 1)) << 8);
    ram.W32(cursor, p + 2);
    return result;
}
uint32_t Read32(const GuestRam &ram, uint32_t cursor) {
    const uint32_t p = ram.U32(cursor);
    const uint32_t result = ram.U8(p) | (static_cast<uint32_t>(ram.U8(p + 1)) << 8) |
                            (static_cast<uint32_t>(ram.U8(p + 2)) << 16) | (static_cast<uint32_t>(ram.U8(p + 3)) << 24);
    ram.W32(cursor, p + 4);
    return result;
}
void SpriteSeek(const GuestRam &ram, uint32_t sprite, uint32_t frame) {
    ram.W32(sprite + 0x68, frame);
    ram.W32(sprite + 0x6c, 0);
}
void RuntimeSeek(const GuestRam &ram, uint32_t runtime, uint32_t frame) {
    if (const uint32_t sprite = ram.U32(runtime)) {
        SpriteSeek(ram, sprite, frame);
        ram.W32(runtime + 0x1c, 0x3f800000u);
    }
}
void RuntimeStop(const GuestRam &ram, uint32_t runtime) {
    ram.W32(ram.U32(runtime) + 0x70, 1);
}
void ApplySeek(const GuestRam &ram, uint32_t sprite) {
    const uint32_t frame = ram.U32(sprite + 0x68);
    ram.W32(sprite + 0x68, 0xffffffffu);
    ram.W32(sprite + 0x64, frame);
}
namespace {
void Virtual(const GuestRam &ram, uint32_t object, uint32_t slot, uint32_t runtime, uint32_t event, Externals &ext) {
    const uint32_t record = ram.U32(object + 0x5c) + slot;
    const uint32_t self = object + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(record)));
    if (slot == 0x38)
        ext.Call(ram.U32(record + 4), {self, runtime});
    else
        ext.Call(ram.U32(record + 4), {self, runtime, event});
}
} // namespace
void SpriteDispatch(const GuestRam &ram, uint32_t sprite, uint32_t runtime, Externals &ext) {
    Virtual(ram, sprite, 0x10, runtime, 0, ext);
    Virtual(ram, sprite, 0x30, runtime, 10, ext);
}
void ResetFocus(const GuestRam &ram, uint32_t runtime, Externals &ext) {
    ram.W32(runtime + 0x24, 0);
    ram.W32(runtime + 0x28, 0);
    Virtual(ram, ram.U32(runtime), 0x38, runtime, 0, ext);
}
void Advance(const GuestRam &ram, uint32_t runtime, Externals &ext) {
    ext.Call(0x47fcf8, {ram.U32(runtime), runtime});
    ext.Call(0x4756f8, {runtime});
}
void SelectFocus(const GuestRam &ram, uint32_t runtime, uint32_t selected, Externals &ext) {
    if (ram.U32(runtime + 0x28) == selected)
        return;
    ram.W32(runtime + 0x28, selected);
    ext.Call(0x4765b0, {ram.U32(selected + 0x90), ram.U32(selected + 0x94)});
    ext.Call(0x4756f8, {runtime});
}
void SpriteStep(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t parentFrame, Externals &ext) {
    ext.Call(0x47d410, {sprite, runtime, parentFrame});
    ext.Call(0x4803b8, {sprite});
    ext.Call(0x480100, {sprite, runtime});
    bool changed = false;
    if (ram.S32(sprite + 0x68) >= 0) {
        ApplySeek(ram, sprite);
        ram.W32(sprite + 0x6c, 0);
        changed = true;
    } else if (!ram.U32(sprite + 0x70)) {
        ram.W32(sprite + 0x64, ram.U32(sprite + 0x64) + 1);
        changed = true;
    }
    if (ram.S32(sprite + 0x64) >= ram.S32(ram.U32(sprite + 0x60) + 0x20)) {
        ram.W32(sprite + 0x64, 0);
        ram.W32(sprite + 0x6c, 0);
    }
    if (changed)
        ext.Call(0x47fec0, {sprite, runtime});
    uint32_t cursor = ram.U32(sprite + 0xa8);
    while (cursor != ram.U32(ram.U32(sprite + 0xa8))) {
        const uint32_t child = ram.U32(ram.U32(cursor + 4) + 8);
        Virtual(ram, child, 0x10, runtime, ram.U32(sprite + 0x64), ext);
        cursor = ram.U32(cursor + 4);
    }
}
void SpriteActions(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp, Externals &ext) {
    for (;;) {
        const int32_t action = FrameAction(ram, ram.U32(sprite + 0x60), ram.S32(sprite + 0x64));
        if (action < 0)
            return;
        ext.Call(0x4817e8, {sp - 48, sprite + 0x8c, ram.U32(ram.U32(sprite) + 0xa8) + static_cast<uint32_t>(action) * 8,
                            runtime});
        ext.Call(0x4768c0, {sp - 48});
        if (ram.S32(sprite + 0x68) < 0)
            return;
        ApplySeek(ram, sprite);
    }
}
} // namespace gt4::game::strobe
