// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/properties.h"
#include "ee/fpu.h"

namespace gt4::game::strobe {
namespace {
uint32_t TextLength(const GuestRam &ram, uint32_t text) {
    uint32_t n = 0;
    while (ram.U8(text + n))
        ++n;
    return n;
}
bool Prefix(const GuestRam &ram, uint32_t name, uint32_t literal) {
    const uint32_t n = TextLength(ram, literal), text = ram.U32(name);
    if (ram.U32(text - 16) < n)
        return false;
    for (uint32_t i = 0; i < n; ++i)
        if (ram.U8(text + i) != ram.U8(literal + i))
            return false;
    return true;
}
} // namespace
uint32_t ValueGetMember(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, PropertyExternals &ext,
                        uint32_t sp) {
    const uint32_t tag = ram.U32(value);
    if (tag == 3 || tag == 4) {
        if (Prefix(ram, name, 0x6ad688)) {
            const uint32_t length = TextLength(ram, ram.U32(value + 4) + (tag == 3 ? 2u : 0u));
            ram.W32(output + 4, ee::FpuCvtSW(length));
            ram.W32(output, 6);
            return output;
        }
        ext.InvokeAt(sp - 48, 0x47c6a0, {output, name});
        return output;
    }
    switch (tag) {
    case 7: {
        const uint32_t property = ObjectFind(ram, ram.U32(value + 4) + 4, name);
        if (property)
            ValueCopy(ram, output, property);
        else
            ram.W32(output, 1);
        return output;
    }
    case 8:
        ext.InvokeAt(sp - 48, 0x47c2f0, {output, name});
        return output;
    case 9:
        ext.InvokeAt(sp - 48, 0x47c6a0, {output, name});
        return output;
    case 10:
        ext.InvokeAt(sp - 48, 0x47b7c0, {output, value + 4, name});
        return output;
    case 11:
        ext.InvokeAt(sp - 48, 0x47ca38, {output, value + 4, name});
        return output;
    case 13:
        if (Prefix(ram, name, 0x6ad678)) {
            ValueCopy(ram, output, CallablePrototype(ram, ram.U32(value + 4), ext));
            return output;
        }
        break;
    default:
        break;
    }
    const uint32_t text = ram.U32(name), length = ram.U32(text - 16);
    if (length)
        ram.W8(text + length, 0);
    ext.InvokeAt(sp - 48, 0x57d9c0, {0x6ad690, length ? text : 0x6ad5a8});
    ram.W32(output, 1);
    return output;
}
uint32_t ValueSetMember(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t create,
                        uint32_t sp, PropertyExternals &ext) {
    const uint32_t tag = ram.U32(value);
    uint32_t destination = 0;
    if (tag == 10 || tag == 11)
        return ext.InvokeAt(sp, tag == 10 ? 0x47b640 : 0x47c970, {value + 4, name, input, create});
    if (tag == 7) {
        const uint32_t tree = ram.U32(value + 4) + 4;
        destination = create ? ObjectSlot(ram, tree, name, true, sp - 48, ext) : ObjectFind(ram, tree, name);
        if (!destination)
            return 0;
    } else if (tag == 13) {
        if (!Prefix(ram, name, 0x6ad678))
            return 0;
        destination = CallablePrototype(ram, ram.U32(value + 4), ext);
    } else
        return 0;
    ValueAssign(ram, destination, input, ext);
    return 1;
}
uint32_t ScopeSelf(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t sp, StorageExternals &ext) {
    const uint32_t name = sp - 64;
    StringInitText(ram, name, 0x6adf30, false, ext);
    ValueCopy(ram, output, ObjectSlot(ram, scope, name, false, sp - 64, ext));
    StringRelease(ram, name, ext);
    return output;
}
uint32_t BuiltinLookup(const GuestRam &ram, uint32_t output, uint32_t name, uint32_t runtime, uint32_t sp,
                       StorageExternals &ext) {
    const uint32_t temporary = sp - 64, text = ram.U32(name), length = ram.U32(text - 16);
    if (length)
        ram.W8(text + length, 0);
    ram.W32(temporary, 1);
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t record = 0x6244f0 + i * 8, literal = ram.U32(record);
        uint32_t n = 0;
        while (ram.U8((length ? text : 0x6ad5a8) + n) == ram.U8(literal + n) && ram.U8(literal + n))
            ++n;
        if (ram.U8((length ? text : 0x6ad5a8) + n) != ram.U8(literal + n))
            continue;
        ram.W32(temporary, ram.U32(record + 4));
        if (ram.U32(temporary) == 9)
            ram.W32(temporary + 4, runtime + 0x40);
        break;
    }
    ValueCopy(ram, output, temporary);
    ValueRelease(ram, temporary, ext);
    return output;
}
uint32_t ScopeLookup(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t name, uint32_t locals,
                     uint32_t scopes, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const uint32_t selected = sp - 160, current = sp - 144, member = sp - 128, temporary = sp - 112, frame = sp - 160;
    if (ram.S32(scopes + 96) >= 0) {
        ram.W32(current, 1);
        for (int32_t i = ram.S32(scopes + 96); i >= 0; --i) {
            ValueGetMember(ram, member, scopes + static_cast<uint32_t>(i) * 12, name, ext, frame);
            ValueAssign(ram, current, member, ext);
            ValueRelease(ram, member, ext);
            if (ram.U32(current) != 1)
                break;
        }
        ValueCopy(ram, selected, current);
        ValueRelease(ram, current, ext);
        if (ram.U32(selected) != 1) {
            ValueCopy(ram, output, selected);
            ValueRelease(ram, selected, ext);
            return output;
        }
        ValueRelease(ram, selected, ext);
    }
    if (const uint32_t value = ObjectFind(ram, locals, name)) {
        ValueCopy(ram, output, value);
        return output;
    }
    ram.W32(selected, 1);
    ext.InvokeAt(frame, 0x47b728, {temporary, ram.U32(scope + 20), name});
    ValueAssign(ram, selected, temporary, ext);
    ValueRelease(ram, temporary, ext);
    if (ram.U32(selected) == 1) {
        ext.InvokeAt(frame, 0x480970, {temporary, ram.U32(scope + 20), name});
        ValueAssign(ram, selected, temporary, ext);
        ValueRelease(ram, temporary, ext);
        if (ram.U32(selected) == 1) {
            BuiltinLookup(ram, output, name, runtime, frame, ext);
            ValueRelease(ram, selected, ext);
            return output;
        }
    }
    ValueCopy(ram, output, selected);
    ValueRelease(ram, selected, ext);
    return output;
}
void ResolvePath(const GuestRam &ram, uint32_t scope, uint32_t text, uint32_t locals, uint32_t scopes, uint32_t runtime,
                 uint32_t remaining, uint32_t output, uint32_t sp, PropertyExternals &ext) {
    ValueRelease(ram, output, ext);
    const uint32_t name = sp - 128, value = sp - 112, frame = sp - 128;
    if (ram.U8(text) == '/') {
        uint32_t sprite = ram.U32(scope + 20);
        if (ram.U32(sprite + 0x58))
            sprite = ext.InvokeAt(frame, 0x608fb0, {ram.U32(sprite + 0x58), sprite});
        ValueRelease(ram, output, ext);
        ram.W32(output, 10);
        ram.W32(output + 4, sprite);
        ++text;
    }
    ram.W32(remaining, text);
    for (uint32_t cursor = text; ram.U8(cursor); ++cursor) {
        const uint8_t ch = ram.U8(cursor);
        if (ch != '.' && ch != '/' && ch != ':')
            continue;
        const uint32_t start = ram.U32(remaining);
        if (cursor != start) {
            StringInitRange(ram, name, start, cursor - start, true, ext);
            if (ram.U32(output) == 1)
                ScopeLookup(ram, value, scope, name, locals, scopes, runtime, frame, ext);
            else
                ValueGetMember(ram, value, output, name, ext, frame);
            ValueAssign(ram, output, value, ext);
            ValueRelease(ram, value, ext);
            if (ram.U32(output) == 1) {
                const uint32_t data = ram.U32(name), length = ram.U32(data - 16);
                if (length)
                    ram.W8(data + length, 0);
                ext.InvokeAt(frame, 0x57d9c0, {0x6ae2f8, length ? data : 0x6adf70});
            }
            StringRelease(ram, name, ext);
        }
        ram.W32(remaining, cursor + 1);
    }
}
uint32_t RuntimeCallback(const GuestRam &ram, uint32_t output, uint32_t callback, uint32_t name, uint32_t count,
                         uint32_t stack, uint32_t sp, PropertyExternals &ext) {
    if (const uint32_t fn = ram.U32(callback))
        ext.InvokeAt(sp - 16, fn, {output, ram.U32(callback + 4), name, count, stack});
    else {
        StackDrop(ram, stack, static_cast<int32_t>(count), ext);
        ram.W32(output, 1);
    }
    return output;
}
uint32_t ValueCallMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t scope,
                         uint32_t count, uint32_t pool, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const uint32_t stack = ram.U32(runtime + 0x164);
    switch (ram.U32(value)) {
    case 3:
    case 4:
        ext.InvokeAt(sp - 32, 0x47ce40, {output, value, name, stack, count});
        break;
    case 7:
        ext.InvokeAt(sp - 32, 0x484988, {output, ram.U32(value + 4), name, scope, value, count, pool, runtime});
        break;
    case 8:
        ext.InvokeAt(sp - 32, 0x47c3c8, {output, name, stack, count});
        break;
    case 9:
        ext.InvokeAt(sp - 32, 0x47c778, {output, value + 4, name, stack, count});
        break;
    case 10:
        ext.InvokeAt(sp - 32, 0x47b8b0, {output, value + 4, name, count, pool, runtime});
        break;
    case 11:
        ext.InvokeAt(sp - 32, 0x47cb08, {output, value + 4, name, stack, count});
        break;
    default:
        ram.W32(sp - 32, 1);
        ValueSetTag(ram, sp - 32, 2, ext);
        ValueCopy(ram, output, sp - 32);
        ValueRelease(ram, sp - 32, ext);
        break;
    }
    return output;
}
} // namespace gt4::game::strobe
