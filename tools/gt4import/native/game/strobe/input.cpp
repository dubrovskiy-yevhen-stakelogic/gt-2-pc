// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/input.h"
#include "game/strobe/scene.h"
#include "ee/fpu.h"
#include <stdexcept>
#include <utility>
namespace gt4::game::strobe {
namespace {
uint32_t ButtonState(const GuestRam &ram, uint32_t button, uint32_t inside, uint32_t down, uint32_t runtime,
                     uint32_t sp, PropertyExternals &ext) {
    if (ram.U32(button + 0x98))
        return 0;
    const uint32_t definition = ram.U32(ram.U32(button) + 0xa0) +
                                20 * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(ram.U32(button + 4) + 6)));
    const bool menu = ram.U8(definition + 8) != 0;
    const uint32_t wasDown = ram.U32(button + 0x68), wasInside = ram.U32(button + 0x64), old = ram.U32(button + 0x60);
    if (menu || (!wasDown && down))
        ram.W32(button + 0x70, inside);
    const bool captured = ram.U32(button + 0x70) != 0;
    uint32_t next = old, transition = 0;
    if (!down) {
        if (inside && (!wasInside || (wasDown && !captured))) {
            next = 1;
            transition = 1;
        } else if (!inside && wasInside) {
            next = 0;
            transition = 2;
        } else if (wasDown && captured) {
            next = inside ? 1u : 0u;
            transition = inside ? 8u : 64u;
        }
    } else if (!wasDown && inside) {
        next = 2;
        transition = 4;
    } else if (wasDown) {
        if (captured && inside && !wasInside) {
            next = 1;
            transition = menu ? 128u : 32u;
        } else if ((menu || captured) && !inside && wasInside) {
            next = 0;
            transition = menu ? 256u : 16u;
        }
    }
    ram.W32(button + 0x64, inside);
    ram.W32(button + 0x68, down);
    if (next == old)
        return transition;
    ram.W32(button + 0x60, next);
    if (ram.S16(definition + 2 * old) == ram.S16(definition + 2 * next))
        return transition;
    const uint32_t ref = button + 0x74;
    if (ram.U32(ref + 4) == ram.U32(ref + 8)) {
        if (const uint32_t object = ram.U32(ref)) {
            const uint32_t slot = ram.U32(object + 0x5c) + 8;
            ext.InvokeAt(sp - 64, ram.U32(slot + 4),
                         {object + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), 3});
        }
    } else {
        ram.W32(ram.U32(ref + 8) + 4, ram.U32(ref + 4));
        ram.W32(ram.U32(ref + 4) + 8, ram.U32(ref + 8));
    }
    ram.W32(ref, 0);
    ram.W32(ref + 4, ref);
    ram.W32(ref + 8, ref);
    ext.InvokeAt(sp - 64, 0x484b10, {button, runtime});
    const uint32_t slot = ram.U32(button + 0x5c) + 0x10;
    ext.InvokeAt(sp - 64, ram.U32(slot + 4),
                 {button + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), runtime, 0});
    return transition;
}
} // namespace
uint32_t ButtonEvent(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t event, uint32_t sp,
                     PropertyExternals &ext) {
    const uint32_t frame = sp - 96;
    if (PlacementEvent(ram, button, runtime, event, frame, ext))
        return 1;
    if (ram.U32(button + 0x98))
        return 0;
    uint32_t transition = 0;
    if ((event & 0x38u) && ram.U32(button + 0x80)) {
        ram.W32(frame, ram.U32(runtime + 0x4c));
        ram.W32(frame + 4, ram.U32(runtime + 0x50));
        PlacementPoint(ram, button, frame, true);
        const uint32_t hit = ram.U32(button + 0x80), slot = ram.U32(hit + 0x5c) + 0x28;
        const uint32_t inside = ext.InvokeAt(
            frame, ram.U32(slot + 4),
            {hit + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), frame, ram.U32(button + 0x28)});
        transition = ButtonState(ram, button, inside ? 1u : 0u, ram.U8(runtime + 0x5d) & 1u, runtime, frame, ext);
    }
    const uint32_t definition = ram.U32(ram.U32(button) + 0xa0) +
                                20 * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(ram.U32(button + 4) + 6)));
    if (!(ram.U16(definition + 10) & transition) && (!event || !(ram.U16(definition + 10) & 0x200u)))
        return 0;
    const uint32_t input = runtime + 0x40;
    uint32_t record = ram.U32(definition + 12), handled = 0;
    while (record != ram.U32(definition + 12) + 4 * ram.U32(definition + 16)) {
        const int32_t key = static_cast<int8_t>(ram.U16(record) >> 9);
        const bool match =
            key && ram.U32(input + 0x11c) && ram.S32(input) >= 0 &&
            (key < 20 ? ram.U32(input) == ram.U8(0x624820 + static_cast<uint32_t>(key)) : ram.S32(input + 4) == key);
        if ((ram.U16(record) & transition) || match) {
            const uint32_t slot = ram.U32(button + 0x5c) + 0x18;
            const uint32_t scope = ext.InvokeAt(frame, ram.U32(slot + 4),
                                                {button + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
            ext.InvokeAt(
                frame, 0x4817e8,
                {frame, scope,
                 ram.U32(ram.U32(button) + 0xa8) + 8 * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(record + 2))),
                 runtime});
            ValueRelease(ram, frame, ext);
        }
        record += 4;
        handled = 1;
    }
    return handled;
}
namespace {
uint32_t Event(const GuestRam &ram, uint32_t runtime, uint32_t event, uint32_t sp, PropertyExternals &ext) {
    const uint32_t root = ram.U32(runtime);
    if (!root)
        return 0;
    const uint32_t slot = ram.U32(root + 0x5c) + 0x30;
    return ext.InvokeAt(sp, ram.U32(slot + 4),
                        {root + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), runtime, event});
}
} // namespace
uint32_t FocusCandidate(const GuestRam &ram, uint32_t origin, uint32_t first, uint32_t second) {
    if (!first || !second)
        return 1;
    const uint32_t direction = ram.U32(origin + 8);
    if (direction > 3)
        return 0;
    auto oriented = [&](uint32_t p) {
        const uint32_t x = ram.U32(p), y = ram.U32(p + 4);
        if (direction == 0)
            return std::pair{x, y ^ 0x80000000u};
        if (direction == 1)
            return std::pair{x ^ 0x80000000u, y};
        if (direction == 2)
            return std::pair{y, x};
        return std::pair{y ^ 0x80000000u, x ^ 0x80000000u};
    };
    const auto [ax, ay] = oriented(first + 0x90);
    const auto [bx, by] = oriented(second + 0x90);
    auto [ox, oy] = oriented(origin);
    const uint32_t ady = ee::FpuSub(ay, oy, nullptr), bdy = ee::FpuSub(by, oy, nullptr);
    auto absolute = [](uint32_t x) { return ee::FpuLt(x, 0) ? x ^ 0x80000000u : x; };
    for (;;) {
        const uint32_t adx = ee::FpuSub(ax, ox, nullptr), bdx = ee::FpuSub(bx, ox, nullptr);
        const bool aheadA = ee::FpuLe(absolute(ady), adx), aheadB = ee::FpuLe(absolute(bdy), bdx);
        if (aheadA) {
            if (!aheadB)
                return 1;
            return ee::FpuLt(ee::FpuAdd(absolute(ady), absolute(adx), nullptr),
                             ee::FpuAdd(absolute(bdy), absolute(bdx), nullptr));
        }
        if (aheadB)
            return 0;
        if (ee::FpuEq(ox, 0xc47a0000))
            return ee::FpuLt(adx, bdx);
        ox = 0xc47a0000;
    }
}
uint32_t FocusNext(const GuestRam &ram, uint32_t direction, uint32_t head, uint32_t selected, uint32_t sp) {
    const uint32_t origin = sp - 64;
    ram.W32(origin, ram.U32(selected + 0x90));
    ram.W32(origin + 4, ram.U32(selected + 0x94));
    ram.W32(origin + 8, direction);
    uint32_t next = 0, fallback = selected;
    for (uint32_t node = head; node; node = ram.U32(node + 0x8c))
        if (node != selected) {
            if (FocusCandidate(ram, origin, selected, node) && FocusCandidate(ram, origin, node, next))
                next = node;
            if (FocusCandidate(ram, origin, node, fallback))
                fallback = node;
        }
    return next ? next : fallback;
}
uint32_t RuntimePointer(const GuestRam &ram, uint32_t runtime, uint32_t x, uint32_t y, uint32_t sp,
                        PropertyExternals &ext) {
    ram.W32(runtime + 0x4c, x);
    ram.W32(runtime + 0x50, y);
    ram.W32(runtime + 0x48, 1);
    return Event(ram, runtime, 8, sp - 16, ext);
}
void RuntimeSelectFocus(const GuestRam &ram, uint32_t runtime, uint32_t selected, uint32_t sp, PropertyExternals &ext) {
    if (ram.U32(runtime + 0x28) == selected)
        return;
    ram.W32(runtime + 0x28, selected);
    RuntimePointer(ram, runtime, ram.U32(selected + 0x90), ram.U32(selected + 0x94), sp - 16, ext);
    ext.InvokeAt(sp - 16, 0x4756f8, {runtime});
}
void InputKey(const GuestRam &ram, uint32_t input, uint32_t key, bool down) {
    if (key >= 128)
        return;
    const uint32_t at = input + 0x1c + key;
    ram.W8(at, static_cast<uint8_t>(down ? (ram.U8(at) | 5u) : ((ram.U8(at) & 0xfeu) | 8u)));
    ram.W32(input + (down ? 0x11c : 0x120), 1);
    if (down) {
        ram.W32(input, key);
        ram.W32(input + 4, 0);
    }
}
uint32_t RuntimeButton(const GuestRam &ram, uint32_t runtime, bool down, uint32_t sp, PropertyExternals &ext) {
    const uint32_t input = runtime + 0x40;
    if ((ram.U8(input + 0x1d) & 1u) != static_cast<uint32_t>(down))
        InputKey(ram, input, 1, down);
    return Event(ram, runtime, down ? 16 : 32, sp - 16, ext);
}
uint32_t RuntimeKey(const GuestRam &ram, uint32_t runtime, uint32_t key, bool down, uint32_t sp,
                    PropertyExternals &ext) {
    const uint32_t input = runtime + 0x40, frame = sp - (down ? 48 : 32);
    if (down) {
        const uint32_t escape = ram.U8(input + 0x1c + 27) & 1u;
        InputKey(ram, input, key, true);
        if (ram.U32(runtime + 0x10)) {
            if (key == 13 && RuntimeButton(ram, runtime, true, frame, ext))
                return 1;
            if (ext.InvokeAt(frame, 0x475bb0, {runtime, key}))
                return 1;
        }
        if (ram.U32(runtime + 0x16c) && key == 27 && !escape) {
            ext.InvokeAt(frame, 0x4760a0, {runtime});
            return 1;
        }
    } else {
        if (ram.U32(runtime + 0x10) && key == 13 && RuntimeButton(ram, runtime, false, frame, ext))
            return 1;
        InputKey(ram, input, key, false);
    }
    return Event(ram, runtime, down ? 64 : 128, frame, ext);
}
uint32_t RuntimeFocusKey(const GuestRam &ram, uint32_t runtime, uint32_t key, uint32_t sp, PropertyExternals &ext) {
    const uint32_t focus = ram.U32(runtime + 0x24), selected = ram.U32(runtime + 0x28);
    if (!focus)
        return 0;
    if (!selected) {
        ext.InvokeAt(sp - 16, 0x475870, {runtime, focus});
        return 0;
    }
    uint32_t direction = 4;
    if (ram.U32(runtime + 0x18)) {
        if (key == 38)
            direction = 3;
        else if (key == 40)
            direction = 2;
    }
    if (direction == 4 && ram.U32(runtime + 0x14)) {
        if (key == 37)
            direction = 1;
        else if (key == 39)
            direction = 0;
    }
    if (direction == 4)
        return 0;
    const uint32_t next = ext.InvokeAt(sp - 16, 0x475af0, {direction, focus, selected});
    ext.InvokeAt(sp - 16, 0x475870, {runtime, next});
    return 1;
}
uint32_t ResultInput(const GuestRam &ram, uint32_t self, uint32_t runtime, uint32_t pad, uint32_t sp,
                     PropertyExternals &ext) {
    if (!runtime)
        return 0;
    const uint32_t flags = ram.U32(pad + 0x198), current = ram.U32(pad + 0x188), previous = ram.U32(pad + 0x1b8);
    const uint32_t pressed = (flags & 1u) ? ((current ^ previous) & current) : 0;
    const uint32_t released = (flags & 2u) ? ((previous ^ current) & previous) : 0;
    const uint32_t repeated = (flags & 1u) ? ram.U32(pad + 0x1dc) : 0;
    const bool accept = (pressed & 16u) != 0, cancel = (pressed & 32u) != 0;
    ram.W32(self + 0x14, accept);
    ram.W32(self + 0x18, cancel && !accept);
    if (accept)
        RuntimeButton(ram, runtime, true, sp - 48, ext);
    else if (released & 16u)
        RuntimeButton(ram, runtime, false, sp - 48, ext);
    bool active = accept || cancel;
    constexpr uint32_t masks[] = {1, 2, 8, 4, 16, 32}, keys[] = {38, 40, 39, 37, 32, 27};
    for (uint32_t i = 0; i < 6; ++i) {
        if (repeated & masks[i]) {
            RuntimeKey(ram, runtime, keys[i], true, sp - 96, ext);
            active = true;
        } else if (released & masks[i]) {
            RuntimeKey(ram, runtime, keys[i], false, sp - 96, ext);
            active = true;
        }
    }
    return active;
}
} // namespace gt4::game::strobe
