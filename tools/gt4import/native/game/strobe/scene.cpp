// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/scene.h"
#include "game/math/libm.h"
#include "ee/fpu.h"
#include <algorithm>
namespace gt4::game::strobe {
namespace {
void Copy(const GuestRam &ram, uint32_t output, uint32_t input, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; i += 4)
        ram.W32(output + i, ram.U32(input + i));
}
uint32_t Self(const GuestRam &ram, uint32_t object, uint32_t slot) {
    return object + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(ram.U32(object + 0x5c) + slot)));
}
uint32_t Function(const GuestRam &ram, uint32_t object, uint32_t slot) {
    return ram.U32(ram.U32(object + 0x5c) + slot + 4);
}
} // namespace
void PlacementPoint(const GuestRam &ram, uint32_t object, uint32_t point, bool inverse, bool parents) {
    if (parents && inverse && ram.U32(object + 0x58))
        PlacementPoint(ram, ram.U32(object + 0x58), point, true);
    auto mul = [](uint32_t a, uint32_t b) { return ee::FpuMul(a, b, nullptr); };
    auto add = [](uint32_t a, uint32_t b) { return ee::FpuAdd(a, b, nullptr); };
    auto sub = [](uint32_t a, uint32_t b) { return ee::FpuSub(a, b, nullptr); };
    const uint32_t t = object + 0x2c, cosine = LibmCos(ram.U32(t)), sine = LibmSin(ram.U32(t));
    const uint32_t a = mul(ram.U32(t + 8), cosine), b = mul(ram.U32(t + 8), sine);
    const uint32_t c = add(mul(ram.U32(t + 12) ^ 0x80000000u, sine), mul(ram.U32(t + 4), a));
    const uint32_t d = add(mul(ram.U32(t + 12), cosine), mul(ram.U32(t + 4), b));
    const uint32_t x = ram.U32(point), y = ram.U32(point + 4), tx = ram.U32(t + 16), ty = ram.U32(t + 20);
    if (inverse) {
        const uint32_t reciprocal = ee::FpuDiv(0x3f800000, sub(mul(a, d), mul(b, c)), nullptr);
        ram.W32(point, mul(reciprocal, sub(add(sub(mul(d, x), mul(c, y)), mul(c, ty)), mul(d, tx))));
        ram.W32(point + 4, mul(reciprocal, sub(add(add(mul(b ^ 0x80000000u, x), mul(a, y)), mul(b, tx)), mul(a, ty))));
    } else {
        ram.W32(point, add(add(mul(a, x), mul(c, y)), tx));
        ram.W32(point + 4, add(add(mul(b, x), mul(d, y)), ty));
        if (parents && ram.U32(object + 0x58))
            PlacementPoint(ram, ram.U32(object + 0x58), point, false);
    }
}
uint32_t PlacementHit(const GuestRam &ram, uint32_t object, uint32_t point) {
    const uint32_t placement = ram.U32(object + 4), asset = ram.U32(object);
    const int32_t type = ram.S16(placement);
    if (type != 0 && type != 1 && type != 7)
        return 0;
    const uint32_t box = ram.U32(asset + (type == 0 ? 0x38 : (type == 1 ? 0x40 : 0xb8))) +
                         (type == 1 ? 40u : 24u) * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(placement + 6)));
    return !(ee::FpuLt(ram.U32(point), ram.U32(box)) || ee::FpuLt(ram.U32(point + 4), ram.U32(box + 4)) ||
             ee::FpuLt(ram.U32(box + 8), ram.U32(point)) || ee::FpuLt(ram.U32(box + 12), ram.U32(point + 4)));
}
uint32_t SpriteHit(const GuestRam &ram, uint32_t sprite, uint32_t point, uint32_t scale, uint32_t sp,
                   PropertyExternals &ext) {
    const uint32_t frame = sp - 144, temporary = frame + 16;
    uint32_t node = ram.U32(ram.U32(sprite + 0xa8));
    ram.W32(frame, node);
    while (node != ram.U32(sprite + 0xa8)) {
        const uint32_t child = ram.U32(node + 8);
        Copy(ram, temporary, point, 8);
        PlacementPoint(ram, child, temporary, true, false);
        if (ext.InvokeAt(frame, Function(ram, child, 0x28), {Self(ram, child, 0x28), temporary, scale}))
            return 1;
        node = ram.U32(node);
        ram.W32(frame, node);
    }
    return 0;
}
void ButtonStep(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t frame, uint32_t sp,
                PropertyExternals &ext) {
    PlacementStep(ram, button, frame);
    Copy(ram, button + 0x90, button + 0x3c, 8);
    PlacementPoint(ram, ram.U32(button + 0x58), button + 0x90, false);
    const uint32_t hit = ram.U32(button + 0x80), visual = ram.U32(button + 0x74);
    if (hit)
        ext.InvokeAt(sp - 32, Function(ram, hit, 0x10), {Self(ram, hit, 0x10), runtime, 0});
    if (visual && visual != hit)
        ext.InvokeAt(sp - 32, Function(ram, visual, 0x10), {Self(ram, visual, 0x10), runtime, 0});
}
void PlacementStep(const GuestRam &ram, uint32_t object, uint32_t parentFrame) {
    Copy(ram, object + 8, object + 0x2c, 36);
    const uint32_t placement = ram.U32(object + 4);
    if (placement && ram.S32(placement + 0x1c) > 1) {
        const int32_t index = std::max(
            0, static_cast<int32_t>(parentFrame - static_cast<uint32_t>(static_cast<int32_t>(ram.S16(placement + 2)))));
        const uint32_t source =
            ram.U32(placement + 0x18) + static_cast<uint32_t>(std::min(index, ram.S32(placement + 0x1c) - 1)) * 36;
        Copy(ram, object + 0x2c, source, 36);
    }
}
void InputStateStep(const GuestRam &ram, uint32_t input) {
    Copy(ram, input + 0x14, input + 12, 8);
    for (uint32_t i = 0; i < 128; ++i) {
        const uint8_t bit = ram.U8(input + 0x1c + i) & 1u;
        ram.W8(input + 0x1c + i, static_cast<uint8_t>(bit | (bit << 1)));
    }
    ram.W32(input + 8, 0);
    ram.W32(input + 0x11c, 0);
    ram.W32(input + 0x120, 0);
}
void SpritePrune(const GuestRam &ram, uint32_t sprite, uint32_t sp, PropertyExternals &ext) {
    uint32_t node = ram.U32(ram.U32(sprite + 0xa8));
    const int32_t frame = ram.S32(sprite + 100);
    while (node != ram.U32(sprite + 0xa8)) {
        const uint32_t child = ram.U32(node + 8), placement = ram.U32(child + 4);
        if (frame >= ram.S16(placement + 2) && frame < ram.S16(placement + 4)) {
            node = ram.U32(node);
            continue;
        }
        const uint32_t previous = ram.U32(node + 4), next = ram.U32(node);
        ram.W32(previous, next);
        ram.W32(next + 4, previous);
        if (ram.U32(node + 12) == ram.U32(node + 16)) {
            if (child)
                ext.InvokeAt(sp - 96, Function(ram, child, 8), {Self(ram, child, 8), 3});
        } else {
            ram.W32(ram.U32(node + 16) + 4, ram.U32(node + 12));
            ram.W32(ram.U32(node + 12) + 8, ram.U32(node + 16));
        }
        ext.Call(0x575da0, {node});
        node = next;
    }
}
void SpritePlacements(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const int32_t count = ram.S32(ram.U32(sprite + 0x60) + 4);
    while (ram.S32(sprite + 0x6c) < count) {
        const uint32_t record = ram.U32(ram.U32(sprite + 0x60)) + ram.U32(sprite + 0x6c) * 40;
        if (ram.S32(sprite + 100) < ram.S16(record + 2))
            break;
        if (ram.S32(sprite + 100) < ram.S16(record + 4))
            ext.InvokeAt(sp - 48, 0x4801c0, {sp - 48, sprite, record, runtime});
        ram.W32(sprite + 0x6c, ram.U32(sprite + 0x6c) + 1);
    }
}
uint32_t PlacementEvent(const GuestRam &ram, uint32_t object, uint32_t runtime, uint32_t event, uint32_t sp,
                        PropertyExternals &ext) {
    uint32_t placement = ram.U32(object + 4), handled = 0;
    if (!placement || !ram.U32(object + 0x58) || !(event & ram.U32(placement + 12)))
        return 0;
    uint32_t cursor = ram.U32(placement + 16);
    while (cursor != ram.U32(placement + 16) + ram.U32(placement + 20) * 8) {
        if (ram.U32(cursor) & event) {
            const uint32_t scope = ext.InvokeAt(sp - 64, Function(ram, object, 0x18), {Self(ram, object, 0x18)});
            ext.InvokeAt(
                sp - 64, 0x4817e8,
                {sp - 64, scope,
                 ram.U32(ram.U32(object) + 0xa8) + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(cursor + 4))) * 8,
                 runtime});
            ValueRelease(ram, sp - 64, ext);
            handled = 1;
            placement = ram.U32(object + 4);
        }
        cursor += 8;
    }
    return handled;
}
uint32_t SpritePlace(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t placement, uint32_t runtime,
                     uint32_t sp, PropertyExternals &ext) {
    const uint32_t head = ram.U32(sprite + 0xa8), depth = ram.U16(placement + 8), frame = sp - 192, temporary = sp - 96;
    uint32_t position = ram.U32(head), count = 0;
    for (uint32_t p = position; p != head; p = ram.U32(p))
        ++count;
    while (count) {
        const uint32_t half = count / 2;
        uint32_t middle = position;
        for (uint32_t i = 0; i < half; ++i)
            middle = ram.U32(middle);
        if (ram.S32(ram.U32(middle + 8) + 0x50) < static_cast<int32_t>(depth)) {
            position = ram.U32(middle);
            count -= half + 1;
        } else
            count = half;
    }
    if (position != head && ram.U32(ram.U32(position + 8) + 0x50) == depth) {
        ram.W32(output, head);
        return output;
    }
    const uint32_t child =
        ext.InvokeAt(frame, 0x47d510, {ram.U32(sprite), placement, runtime, ram.U32(sprite + 100), sprite});
    ram.W32(temporary, child);
    ram.W32(temporary + 4, temporary);
    ram.W32(temporary + 8, temporary);
    ext.InvokeAt(frame, Function(ram, child, 0x30), {Self(ram, child, 0x30), runtime, 1});
    const uint32_t node = ext.Allocate(16, 20);
    ram.W32(node + 8, ram.U32(temporary));
    ram.W32(node + 12, temporary);
    ram.W32(node + 16, ram.U32(temporary + 8));
    ram.W32(temporary + 8, node + 8);
    ram.W32(node, position);
    ram.W32(node + 4, ram.U32(position + 4));
    ram.W32(ram.U32(position + 4), node);
    ram.W32(position + 4, node);
    ram.W32(output, position);
    if (ram.U32(temporary + 4) == ram.U32(temporary + 8)) {
        if (ram.U32(temporary)) {
            const uint32_t value = ram.U32(temporary);
            ext.InvokeAt(frame, Function(ram, value, 8), {Self(ram, value, 8), 3});
        }
    } else {
        ram.W32(ram.U32(temporary + 8) + 4, ram.U32(temporary + 4));
        ram.W32(ram.U32(temporary + 4) + 8, ram.U32(temporary + 8));
    }
    return output;
}
uint32_t SpriteEvent(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t event, uint32_t sp,
                     PropertyExternals &ext) {
    if (event == 8)
        ext.InvokeAt(sp - 128, 0x4807e8, {sprite});
    uint32_t cursor = ram.U32(sprite + 0xa8);
    while (cursor != ram.U32(ram.U32(sprite + 0xa8))) {
        const uint32_t child = ram.U32(ram.U32(cursor + 4) + 8);
        const uint32_t result =
            ext.InvokeAt(sp - 128, Function(ram, child, 0x30), {Self(ram, child, 0x30), runtime, event});
        if (result) {
            const uint32_t old = event;
            event = 2;
            if (!(old & 2))
                return 1;
        }
        cursor = ram.U32(cursor + 4);
    }
    return PlacementEvent(ram, sprite, runtime, event, sp - 128, ext);
}
void SpriteFocus(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    uint32_t cursor = ram.U32(ram.U32(sprite + 0xa8));
    while (cursor != ram.U32(sprite + 0xa8)) {
        const uint32_t child = ram.U32(cursor + 8);
        ext.InvokeAt(sp - 64, Function(ram, child, 0x38), {Self(ram, child, 0x38), runtime});
        cursor = ram.U32(cursor);
    }
}
} // namespace gt4::game::strobe
