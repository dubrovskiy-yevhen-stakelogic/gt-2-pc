// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/sprite_members.h"
#include "game/strobe/text.h"
#include "ee/fpu.h"
#include <stdexcept>

namespace gt4::game::strobe {
namespace {
int Compare(const GuestRam &ram, uint32_t a, uint32_t b) {
    while (ram.U8(a) == ram.U8(b) && ram.U8(a)) {
        ++a;
        ++b;
    }
    return static_cast<int>(ram.U8(a)) - ram.U8(b);
}
uint32_t NamedRecord(const GuestRam &ram, uint32_t name, uint32_t table, uint32_t count, uint32_t stride,
                     uint32_t empty = 0x6ad838) {
    uint32_t text = ram.U32(name);
    const uint32_t length = ram.U32(text - 16);
    if (length)
        ram.W8(text + length, 0);
    else
        text = empty;
    const uint32_t end = table + count * stride;
    while (count) {
        const uint32_t half = count / 2, middle = table + half * stride;
        if (Compare(ram, ram.U32(middle), text) < 0) {
            table = middle + stride;
            count -= half + 1;
        } else
            count = half;
    }
    return table != end && !Compare(ram, text, ram.U32(table)) ? table : 0;
}
uint32_t Scope(const GuestRam &ram, uint32_t sprite, uint32_t sp, PropertyExternals &ext) {
    const uint32_t slot = ram.U32(sprite + 0x5c) + 0x18;
    return ext.InvokeAt(sp, ram.U32(slot + 4), {sprite + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
}
} // namespace
uint32_t KeyMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t stack, uint32_t count,
                   uint32_t sp, PropertyExternals &ext) {
    const uint32_t record = NamedRecord(ram, name, 0x6247e0, 4, 8, 0x6adc28);
    if (!record)
        throw std::logic_error("Unbound Key method");
    ext.InvokeAt(sp - 64, ram.U32(record + 4), {output, ram.U32(value), count, stack});
    return output;
}
uint32_t SpriteMemberSet(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t create,
                         uint32_t sp, PropertyExternals &ext) {
    const uint32_t sprite = ram.U32(value), frame = sp - 48;
    if (const uint32_t record = NamedRecord(ram, name, 0x624570, 15, 12)) {
        ext.InvokeAt(frame, ram.U32(record + 4), {sprite, input});
        return 1;
    }
    const uint32_t head = ram.U32(sprite + 0xa8);
    uint32_t node = ram.U32(head);
    while (node != head && StringCompare(ram, ram.U32(node + 8) + 0x54, name, 0, 0xffffffffu))
        node = ram.U32(node);
    if (node != head) {
        const uint32_t child = ram.U32(node + 8), slot = ram.U32(child + 0x5c) + 0x48;
        ext.InvokeAt(frame - 16, ram.U32(slot + 4),
                     {child + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), input});
        return 1;
    }
    const uint32_t scope = Scope(ram, sprite, frame, ext);
    const uint32_t member =
        create ? ObjectSlot(ram, scope, name, false, frame - 16, ext) : ObjectFind(ram, scope, name);
    if (!member)
        return 0;
    ValueAssign(ram, member, input, ext);
    return 1;
}
uint32_t SpriteBuiltinGet(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t name, uint32_t sp,
                          PropertyExternals &ext) {
    if (const uint32_t record = NamedRecord(ram, name, 0x624570, 15, 12))
        ext.InvokeAt(sp - 32, ram.U32(record + 8), {output, sprite});
    else
        ram.W32(output, 1);
    return output;
}
uint32_t SpriteMemberGet(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t sp,
                         PropertyExternals &ext) {
    const uint32_t sprite = ram.U32(value), frame = sp - 48;
    if (const uint32_t record = NamedRecord(ram, name, 0x624570, 15, 12))
        ext.InvokeAt(frame, ram.U32(record + 8), {output, sprite});
    else if (const uint32_t member = ObjectFind(ram, Scope(ram, sprite, frame, ext), name))
        ValueCopy(ram, output, member);
    else {
        ext.InvokeAt(frame, 0x480970, {frame, sprite, name});
        ValueCopy(ram, output, frame);
        ValueRelease(ram, frame, ext);
    }
    return output;
}
uint32_t ScopeCall(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t name, uint32_t count, uint32_t pool,
                   uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const uint32_t member = ObjectFind(ram, scope, name), frame = sp - 64;
    if (member)
        ext.InvokeAt(frame, 0x477890, {output, member, scope, count, pool, runtime});
    else {
        ram.W32(frame, 1);
        ValueSetTag(ram, frame, 2, ext);
        ValueCopy(ram, output, frame);
        ValueRelease(ram, frame, ext);
    }
    return output;
}
uint32_t SpriteMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t count,
                      uint32_t pool, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const uint32_t sprite = ram.U32(value), frame = sp - 96;
    // NamedRecord's original 00606748 -> 00606888 search spills ra=00606780
    // at frame-64 (sd ra,48(sp), after -48/-64 frames). ScopeCall later
    // reuses its high word as the payload of a missing-method Value.
    ram.W32(frame - 64, 0x606780);
    ram.W32(frame - 60, 0);
    if (const uint32_t record = NamedRecord(ram, name, 0x624628, 12, 8))
        ext.InvokeAt(frame, ram.U32(record + 4), {output, sprite, count, ram.U32(runtime + 0x164)});
    else {
        ram.W32(frame, 1);
        const uint32_t scope = Scope(ram, sprite, frame, ext);
        ScopeCall(ram, sp - 80, scope, name, count, pool, runtime, frame, ext);
        ValueAssign(ram, frame, sp - 80, ext);
        ValueRelease(ram, sp - 80, ext);
        ValueCopy(ram, output, frame);
        ValueRelease(ram, frame, ext);
    }
    return output;
}
uint32_t SpriteParent(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp, StorageExternals &ext) {
    const uint32_t value = sp - 32;
    ram.W32(value, 1);
    ValueRelease(ram, value, ext);
    ram.W32(value, 10);
    ram.W32(value + 4, ram.U32(sprite + 0x58) ? ram.U32(sprite + 0x58) : sprite);
    ValueCopy(ram, output, value);
    ValueRelease(ram, value, ext);
    return output;
}
uint32_t SpriteVisible(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp, StorageExternals &ext) {
    const uint32_t value = sp - 32;
    ram.W32(value, 1);
    ValueSetBoolean(ram, value, ram.U32(sprite + 0x74), ext);
    ValueCopy(ram, output, value);
    ValueRelease(ram, value, ext);
    return output;
}
uint32_t SpritePlayStop(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t count, uint32_t stack,
                        bool stop, StorageExternals &ext) {
    StackDrop(ram, stack, static_cast<int32_t>(count), ext);
    ram.W32(sprite + 0x70, stop);
    ram.W32(output, 1);
    return output;
}
uint32_t SpriteChildGet(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t name, uint32_t sp,
                        PropertyExternals &ext) {
    const uint32_t head = ram.U32(sprite + 0xa8);
    uint32_t node = ram.U32(head);
    while (node != head && StringCompare(ram, ram.U32(node + 8) + 0x54, name, 0, 0xffffffffu))
        node = ram.U32(node);
    if (node == head)
        ram.W32(output, 1);
    else {
        const uint32_t child = ram.U32(node + 8), slot = ram.U32(child + 0x5c) + 0x40;
        ext.InvokeAt(sp - 16, ram.U32(slot + 4),
                     {output, child + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
    }
    return output;
}
uint32_t SpriteValue(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp, StorageExternals &ext) {
    const uint32_t value = sp - 32;
    ram.W32(value, 1);
    ValueRelease(ram, value, ext);
    ram.W32(value, 10);
    ram.W32(value + 4, sprite);
    ValueCopy(ram, output, value);
    ValueRelease(ram, value, ext);
    return output;
}
uint32_t EditTextValue(const GuestRam &ram, uint32_t output, uint32_t text, uint32_t sp, StorageExternals &ext) {
    const uint32_t value = sp - 32;
    ram.W32(value, 1);
    if (!ram.U32(text + 100)) {
        ValueRelease(ram, value, ext);
        ram.W32(value, 11);
        ram.W32(value + 4, text);
    } else {
        uint32_t data = ram.U32(text + 0x60);
        const uint32_t length = ram.U32(data - 16);
        if (length)
            ram.W8(data + length, 0);
        else
            data = 0x6ad808;
        ValueSetOwnedString(ram, value, data, ext);
    }
    ValueCopy(ram, output, value);
    ValueRelease(ram, value, ext);
    return output;
}
void EditTextAssign(const GuestRam &ram, uint32_t text, uint32_t input, uint32_t sp, StorageExternals &ext) {
    const uint32_t value = sp - 48;
    ValueCopy(ram, value, input);
    uint32_t chars = 0;
    if (!ValueText(ram, value, sp - 48, ext, &chars))
        throw std::logic_error("Edit text conversion exceeds original buffer");
    uint32_t length = 0;
    while (ram.U8(chars + length))
        ++length;
    StringReplace(ram, text + 0x60, 0, 0xffffffffu, chars, length, ext);
    ValueRelease(ram, value, ext);
}
uint32_t TextMemberSet(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t sp,
                       PropertyExternals &ext) {
    if (const uint32_t record = NamedRecord(ram, name, 0x624800, 1, 12, 0x6adc80)) {
        ext.InvokeAt(sp - 32, ram.U32(record + 4), {ram.U32(value), input});
        return 1;
    }
    const uint32_t data = ram.U32(name), length = ram.U32(data - 16);
    if (length)
        ram.W8(data + length, 0);
    ext.InvokeAt(sp - 32, 0x57d9c0, {0x6adca0, length ? data : 0x6adc80});
    return 0;
}
uint32_t SpriteGoto(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t count, uint32_t stack, bool stop,
                    uint32_t sp, PropertyExternals &ext) {
    ram.W32(sprite + 0x70, stop);
    const uint32_t frame = sp - 16 - 80;
    if (count) {
        const uint32_t arg = ram.U32(stack + 8) - 8, tag = ram.U32(arg);
        const bool string = tag == 3 || tag == 4;
        const bool nan = string ? ext.InvokeAt(frame, 0x478968, {arg}) != 0 : ValueNumber(ram, arg) == 0x7fc00000;
        if (!nan) {
            if (string)
                ext.InvokeAt(frame, 0x4787b8, {arg, 10});
            else
                ValueSetNumber(ram, arg, ValueNumber(ram, arg), ext);
            SpriteSeek(ram, sprite, ee::FpuCvtWS(ValueNumber(ram, arg)) - 1);
        } else {
            uint32_t text = 0;
            if (!ValueText(ram, arg, frame, ext, &text))
                throw std::logic_error("Sprite label text exceeds original buffer");
            StringInitText(ram, frame, text, true, ext);
            uint32_t data = ram.U32(frame), length = ram.U32(data - 16);
            if (length)
                ram.W8(data + length, 0);
            else
                data = 0x6ad838;
            const uint32_t target = LabelFrame(ram, ram.U32(sprite + 0x60), data);
            if (static_cast<int32_t>(target) >= 0)
                SpriteSeek(ram, sprite, target);
            else
                ext.InvokeAt(frame - 32, 0x57d9c0, {0x6addd8, data});
            StringRelease(ram, frame, ext);
        }
        StackDrop(ram, stack, static_cast<int32_t>(count), ext);
    }
    ram.W32(output, 1);
    return output;
}
} // namespace gt4::game::strobe
