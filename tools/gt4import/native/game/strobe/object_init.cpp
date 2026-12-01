// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/object_init.h"
#include "ee/fpu.h"
#include <stdexcept>

namespace gt4::game::strobe {
namespace {
ActionStatus Fail(std::string *error, ActionStatus status, const char *message) {
    if (error)
        *error = message;
    return status;
}
uint32_t Depth(const GuestRam &ram, uint32_t stack) { return (ram.U32(stack + 8) - ram.U32(stack + 4)) / 8; }
// 0x0057da20(buffer, 0x006ad5b0 "%d", index): decimal text of a signed 32-bit integer.
void FormatIndex(const GuestRam &ram, uint32_t buffer, uint32_t index) {
    char digits[12];
    int count = 0;
    const bool negative = static_cast<int32_t>(index) < 0;
    uint32_t magnitude = negative ? 0u - index : index;
    do {
        digits[count++] = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude);
    uint32_t cursor = buffer;
    if (negative)
        ram.W8(cursor++, '-');
    while (count)
        ram.W8(cursor++, static_cast<uint8_t>(digits[--count]));
    ram.W8(cursor, 0);
}
} // namespace

ActionStatus ConstructObject(const GuestRam &ram, uint32_t output, uint32_t constructor, uint32_t count,
                             uint32_t runtime, uint32_t sp, StorageExternals &ext, std::string *error) {
    const uint32_t stack = ram.U32(runtime + 0x164);
    const uint32_t tag = ram.U32(constructor);
    if (tag == 3 || tag == 7 || tag == 13)
        return Fail(error, ActionStatus::UnsupportedValue,
                    "0x00476d40 constructor tag 3/7/13 (0x004767e8 / 0x0047a5d8) not ported");
    if (Depth(ram, stack) < count)
        return Fail(error, ActionStatus::StackUnderflow, "0x00476d40 initializer stack underflow");
    if (tag == 15 && count &&
        (ram.U8(0x6ad5b0) != '%' || ram.U8(0x6ad5b1) != 'd' || ram.U8(0x6ad5b2) != 0))
        return Fail(error, ActionStatus::UnsupportedValue, "0x006ad5b0 is not the \"%d\" format");
    const uint32_t frame = sp - 144, buffer = frame, name = frame + 32, flag = frame + 48;
    ValueRelease(ram, output, ext);
    ram.W32(output, 7);
    const uint32_t object = ext.Allocate(16, 32); // 0x005c1498(0x20)
    if (!object)
        return Fail(error, ActionStatus::UnsupportedValue, "0x005c1498 allocation failed (new-handler not ported)");
    ram.W32(object, 0);
    ram.W8(flag, 0);
    ram.W32(object + 8, 0);
    const uint32_t head = ext.Allocate(16, 28); // 0x00575e60(0x10, 0x1c)
    if (!head)
        return Fail(error, ActionStatus::UnsupportedValue, "0x00575e60 allocation failed");
    ram.W32(object + 12, 0);
    ram.W32(object + 8, head);
    ram.W8(object + 16, ram.U8(flag));
    ram.W32(head, 0);
    ram.W32(head + 4, 0);
    ram.W32(head + 8, head);
    ram.W32(head + 12, head);
    ram.W32(object + 20, 0);
    ValueCopy(ram, object + 24, constructor); // 0x00476768
    // 0x004767e8 on object+24 only acts on tags 3/7/13, refused above.
    ram.W32(output + 4, object);
    if (tag == 15) {
        for (uint32_t index = 0; index < count; ++index) {
            FormatIndex(ram, buffer, index);
            StringInitText(ram, name, buffer, false, ext);
            const uint32_t slot = ObjectSlot(ram, object + 4, name, true, frame, ext); // 0x004812c8
            ValueAssign(ram, slot, ram.U32(stack + 8) - 8, ext);                      // 0x00476790
            StringRelease(ram, name, ext);
            StackPop(ram, stack, ext); // 0x00480f78
        }
    } else
        StackDrop(ram, stack, static_cast<int32_t>(count), ext); // 0x00480fa0
    return ActionStatus::Complete;
}

ActionStatus InitArray(const GuestRam &ram, uint32_t runtime, uint32_t sp, StorageExternals &ext,
                       std::string *error) {
    const uint32_t stack = ram.U32(runtime + 0x164);
    const uint32_t temporary = sp + 160, result = sp + 176;
    if (Depth(ram, stack) < 1)
        return Fail(error, ActionStatus::StackUnderflow, "Action stack underflow");
    const uint32_t count = ee::FpuCvtWS(ValueNumber(ram, ram.U32(stack + 8) - 8)); // 0x00477460, cvt.w.s
    if (Depth(ram, stack) - 1 < count)
        return Fail(error, ActionStatus::StackUnderflow, "InitArray element stack underflow");
    StackPop(ram, stack, ext);
    ram.W32(temporary, 1);
    ValueSetTag(ram, temporary, 15, ext); // 0x00476a38
    ram.W32(result, 1);
    const ActionStatus status = ConstructObject(ram, result, temporary, count, runtime, sp, ext, error);
    if (status != ActionStatus::Complete)
        return status;
    StackPush(ram, stack, result, ext);   // 0x00480f20
    ValueRelease(ram, result, ext);       // 0x004768c0
    ValueRelease(ram, temporary, ext);    // LAB_00481c1c
    return ActionStatus::Complete;
}

ActionStatus InitObject(const GuestRam &ram, uint32_t runtime, uint32_t sp, PropertyExternals &ext,
                        std::string *error) {
    const uint32_t stack = ram.U32(runtime + 0x164);
    const uint32_t temporary = sp + 160, result = sp + 176, value = sp + 192, name = sp + 208;
    if (Depth(ram, stack) < 1)
        return Fail(error, ActionStatus::StackUnderflow, "Action stack underflow");
    const int32_t count = static_cast<int32_t>(ee::FpuCvtWS(ValueNumber(ram, ram.U32(stack + 8) - 8)));
    if (count > 0 && Depth(ram, stack) - 1 < 2ull * static_cast<uint32_t>(count))
        return Fail(error, ActionStatus::StackUnderflow, "InitObject pair stack underflow");
    StackPop(ram, stack, ext);
    ram.W32(result, 1);
    ram.W32(temporary, 1);
    const ActionStatus status = ConstructObject(ram, result, temporary, 0, runtime, sp, ext, error);
    if (status != ActionStatus::Complete)
        return status;
    for (int32_t remaining = count; remaining > 0; --remaining) {
        ValueCopy(ram, value, ram.U32(stack + 8) - 8); // 0x00476768
        StackPop(ram, stack, ext);
        uint32_t text = 0;
        if (!ValueText(ram, ram.U32(stack + 8) - 8, sp, ext, &text)) // 0x004772a8
            return Fail(error, ActionStatus::UnsupportedValue, "InitObject name exceeds original text buffer");
        StringInitText(ram, name, text, true, ext); // 0x005d2b58/0x005d2c20 + 0x00480fe8
        StackPop(ram, stack, ext);
        ValueSetMember(ram, result, name, value, 1, sp, ext); // 0x00477738
        StringRelease(ram, name, ext);
        ValueRelease(ram, value, ext);
    }
    StackPush(ram, stack, result, ext);
    ValueRelease(ram, result, ext);
    ValueRelease(ram, temporary, ext);
    return ActionStatus::Complete;
}

namespace {
// 0x0057f238 strcmp on guest strings (sign / zero only)
int32_t GuestStrcmp(const GuestRam &ram, uint32_t a, uint32_t b) {
    for (;; ++a, ++b) {
        const uint8_t x = ram.U8(a), y = ram.U8(b);
        if (x != y || x == 0)
            return static_cast<int32_t>(x) - static_cast<int32_t>(y);
    }
}
} // namespace

uint32_t ArrayPush(const GuestRam &ram, uint32_t output, uint32_t object, uint32_t count, uint32_t stack, uint32_t sp,
                   StorageExternals &ext) {
    const uint32_t frame = sp - 96, buffer = frame, name = frame + 16, tree = object + 4;
    uint32_t length = ram.U32(tree + 8); // 0x00481690
    if (count != 0) {
        const uint32_t index = length;
        ++length;
        FormatIndex(ram, buffer, index); // 0x0057da20(sp, 0x006ae358 "%d", n)
        StringInitText(ram, name, buffer, false, ext);
        const uint32_t slot = ObjectSlot(ram, tree, name, true, frame, ext); // 0x004812c8
        ValueAssign(ram, slot, ram.U32(stack + 8) - 8, ext);                 // 0x00476790
        StringRelease(ram, name, ext);
    }
    StackDrop(ram, stack, static_cast<int32_t>(count), ext); // 0x00480fa0
    ram.W32(output, 6);
    ram.W32(output + 4, ee::FpuCvtSW(static_cast<int32_t>(length)));
    return output;
}

uint32_t BuiltinMethod(const GuestRam &ram, uint32_t output, uint32_t object, uint32_t nameHolder, uint32_t stack,
                       uint32_t count, uint32_t sp, StorageExternals &ext) {
    const uint32_t frame = sp - 64;
    const uint32_t text = ram.U32(nameHolder);
    const uint32_t length = ram.U32(text - 16);
    uint32_t key = 0x6ae368; // empty name
    if (length != 0) {
        ram.W8(text + length, 0);
        key = text;
    }
    // 0x0060a268(key, table 0x00624890, 1) -> lower bound 0x0060a2e0 over {name, function} pairs, exact match
    const uint32_t table = 0x624890, end = table + 8;
    uint32_t first = table;
    for (int32_t n = static_cast<int32_t>((end - first) >> 3); n > 0;) {
        const int32_t half = n >> 1;
        if (GuestStrcmp(ram, ram.U32(first + 8 * static_cast<uint32_t>(half)), key) < 0) {
            first += 8 * static_cast<uint32_t>(half) + 8;
            n = n - half - 1;
        } else
            n = half;
    }
    const bool found = first != end && GuestStrcmp(ram, key, ram.U32(first)) == 0;
    if (found) {
        const uint32_t fn = ram.U32(first + 4);
        if (fn != 0x4855a8)
            throw std::logic_error("Strobe builtin method other than PUSH (0x004855a8) not ported");
        return ArrayPush(ram, output, object, count, stack, frame, ext);
    }
    ram.W32(frame, 1);
    ValueSetTag(ram, frame, 2, ext); // 0x00476a08
    ValueCopy(ram, output, frame);   // 0x00476768
    ValueRelease(ram, frame, ext);
    return output;
}


namespace {
// 0x0060a2e0 / 0x00606c78 lower bound by strcmp over {name, value} pairs, then 0x0060a268 / 0x00606b88 exact match
uint32_t TableFind(const GuestRam &ram, uint32_t table, uint32_t count, uint32_t key) {
    const uint32_t end = table + 8 * count;
    uint32_t first = table;
    for (int32_t n = static_cast<int32_t>(count); n > 0;) {
        const int32_t half = n >> 1;
        if (GuestStrcmp(ram, ram.U32(first + 8 * static_cast<uint32_t>(half)), key) < 0) {
            first += 8 * static_cast<uint32_t>(half) + 8;
            n = n - half - 1;
        } else
            n = half;
    }
    return first != end && GuestStrcmp(ram, key, ram.U32(first)) == 0 ? first : 0;
}
} // namespace

uint32_t NamedConstant(const GuestRam &ram, uint32_t output, uint32_t nameHolder, uint32_t sp, PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    const auto key = [&]() {
        const uint32_t text = ram.U32(nameHolder), length = ram.U32(text - 16);
        if (length == 0) return 0x6adc28u;
        ram.W8(text + length, 0);
        return ram.U32(nameHolder);
    };
    const uint32_t entry = TableFind(ram, 0x624750, 18, key());
    if (entry) {
        ram.W32(output, 6);
        ram.W32(output + 4, ee::FpuCvtSW(static_cast<int32_t>(ram.U32(entry + 4))));
        return output;
    }
    ram.W32(frame, 1);
    ValueSetTag(ram, frame, 2, ext);                            // 0x00476a08
    ext.InvokeAt(frame, 0x57d9c0, {0x6adc30, key()});           // diagnostic print of the unknown name
    ValueCopy(ram, output, frame);                              // 0x00476768
    ValueRelease(ram, frame, ext);
    return output;
}

} // namespace gt4::game::strobe
