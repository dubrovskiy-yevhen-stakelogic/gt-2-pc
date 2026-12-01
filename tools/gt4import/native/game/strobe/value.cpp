#include "game/strobe/value.h"
#include "ee/fpu.h"

namespace gt4::game::strobe {
void StackConstruct(const GuestRam &ram, uint32_t stack, uint32_t bytes, StorageExternals &ext) {
    const uint32_t count = bytes >> 3;
    ram.W32(stack + 4, 0);
    ram.W32(stack + 8, 0);
    ram.W32(stack + 12, 0);
    ram.W32(stack + 16, count);
    if (count) {
        const uint32_t begin = ext.Allocate(16, count * 8);
        ram.W32(stack + 4, begin);
        ram.W32(stack + 8, begin);
        ram.W32(stack + 12, begin + count * 8);
    }
}
void ValueRetain(const GuestRam &ram, uint32_t value) {
    const uint32_t tag = ram.U32(value), p = ram.U32(value + 4);
    if (tag == 3)
        ram.W16(p, static_cast<uint16_t>(ram.U16(p) + 1));
    else if (tag == 7 || tag == 13)
        ram.W32(p, ram.U32(p) + 1);
}
void ValueRelease(const GuestRam &ram, uint32_t value, Externals &ext) {
    const uint32_t tag = ram.U32(value), p = ram.U32(value + 4);
    if (tag == 3) {
        const uint16_t refs = static_cast<uint16_t>(ram.U16(p) - 1);
        ram.W16(p, refs);
        if (refs == 0xffffu)
            ext.Call(0x5c1648, {p});
    } else if (tag == 13 || tag == 7) {
        const uint32_t refs = ram.U32(p) - 1;
        ram.W32(p, refs);
        if (refs == 0xffffffffu) {
            ValueRelease(ram, p + (tag == 13 ? 20u : 24u), ext);
            if (tag == 7) {
                if (ram.U32(p + 12)) {
                    ext.Call(0x606258, {p + 4, ram.U32(ram.U32(p + 8) + 4)});
                    ram.W32(ram.U32(p + 8) + 8, ram.U32(p + 8));
                    ram.W32(ram.U32(p + 8) + 4, 0);
                    ram.W32(ram.U32(p + 8) + 12, ram.U32(p + 8));
                    ram.W32(p + 12, 0);
                }
                ext.Call(0x575da0, {ram.U32(p + 8)});
            }
            ext.Call(0x5c1628, {p});
        }
    }
    ram.W32(value, 1);
}
void ValueCopy(const GuestRam &ram, uint32_t output, uint32_t source) {
    ram.W32(output, ram.U32(source));
    ram.W32(output + 4, ram.U32(source + 4));
    ValueRetain(ram, output);
}
uint32_t ValueAssign(const GuestRam &ram, uint32_t output, uint32_t source, Externals &ext) {
    const uint32_t tag = ram.U32(source);
    ValueRelease(ram, output, ext);
    ram.W32(output, tag);
    ram.W32(output + 4, ram.U32(source + 4));
    ValueRetain(ram, output);
    return output;
}
void ValueSetTag(const GuestRam &ram, uint32_t value, uint32_t tag, Externals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value, tag);
}
void ValueSetString(const GuestRam &ram, uint32_t value, uint32_t text, Externals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value + 4, text);
    ram.W32(value, 4);
}
void ValueSetBoolean(const GuestRam &ram, uint32_t value, uint32_t boolean, Externals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value + 4, boolean);
    ram.W32(value, 5);
}
void ValueSetNumber(const GuestRam &ram, uint32_t value, uint32_t number, Externals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value + 4, number);
    ram.W32(value, 6);
}
void ValueSetInteger(const GuestRam &ram, uint32_t value, uint32_t integer, Externals &ext) {
    ValueSetNumber(ram, value, ee::FpuCvtSW(integer), ext);
}
uint32_t ValueNumber(const GuestRam &ram, uint32_t value) {
    const uint32_t tag = ram.U32(value);
    if (tag == 6)
        return ram.U32(value + 4);
    return tag == 5 && ram.U32(value + 4) ? 0x3f800000u : 0;
}
uint32_t ValueBoolean(const GuestRam &ram, uint32_t value) {
    return ram.U32(value) == 5 ? ram.U32(value + 4) : !ee::FpuEq(ValueNumber(ram, value), 0);
}
void StackClear(const GuestRam &ram, uint32_t stack, Externals &ext) {
    const uint32_t begin = ram.U32(stack + 4), end = ram.U32(stack + 8);
    for (uint32_t p = begin; p != end; p += 8)
        ValueRelease(ram, p, ext);
    ram.W32(stack + 8, ram.U32(stack + 8) - (end - begin));
}
void StackPush(const GuestRam &ram, uint32_t stack, uint32_t value, Externals &ext) {
    const uint32_t end = ram.U32(stack + 8);
    if (end == ram.U32(stack + 12)) {
        ext.Call(0x6090e8, {stack, end, value});
        return;
    }
    if (end)
        ValueCopy(ram, end, value);
    ram.W32(stack + 8, ram.U32(stack + 8) + 8);
}
void StackPop(const GuestRam &ram, uint32_t stack, Externals &ext) {
    const uint32_t value = ram.U32(stack + 8) - 8;
    ram.W32(stack + 8, value);
    ValueRelease(ram, value, ext);
}
void StackDrop(const GuestRam &ram, uint32_t stack, int32_t count, Externals &ext) {
    for (int32_t i = 0; i < count; ++i)
        StackPop(ram, stack, ext);
}
bool ValueEqualBits(const GuestRam &ram, uint32_t left, uint32_t right) {
    return ram.U32(left) == ram.U32(right) && ram.U32(left + 4) == ram.U32(right + 4);
}
void ValueNumeric(const GuestRam &ram, NumericOp op, uint32_t left, uint32_t right, Externals &ext) {
    const uint32_t x = ValueNumber(ram, left);
    if (op == NumericOp::Not) {
        if (ram.U32(left) == 5)
            ram.W32(left + 4, ram.U32(left + 4) != 1);
        else
            ValueSetInteger(ram, left, ee::FpuEq(x, 0) ? 1u : 0u, ext);
        return;
    }
    if (op == NumericOp::Increment || op == NumericOp::Decrement) {
        ValueSetNumber(ram, left,
                       op == NumericOp::Increment ? ee::FpuAdd(x, 0x3f800000u, nullptr)
                                                  : ee::FpuSub(x, 0x3f800000u, nullptr),
                       ext);
        return;
    }
    const uint32_t y = ValueNumber(ram, right), a = ee::FpuCvtWS(x), b = ee::FpuCvtWS(y);
    uint32_t result = 0;
    switch (op) {
    case NumericOp::Subtract:
        ValueSetNumber(ram, left, ee::FpuSub(x, y, nullptr), ext);
        return;
    case NumericOp::Multiply:
        ValueSetNumber(ram, left, ee::FpuMul(x, y, nullptr), ext);
        return;
    case NumericOp::Divide:
        ValueSetNumber(ram, left, ee::FpuDiv(x, y, nullptr), ext);
        return;
    case NumericOp::Remainder:
        if (!b) {
            ValueSetNumber(ram, left, 0x7fc00000u, ext);
            return;
        }
        result = static_cast<uint32_t>(static_cast<int64_t>(static_cast<int32_t>(a)) % static_cast<int32_t>(b));
        break;
    case NumericOp::BitAnd:
        result = a & b;
        break;
    case NumericOp::LogicalAnd:
        ValueSetBoolean(ram, left, a != 0 && b != 0, ext);
        return;
    case NumericOp::BitOr:
        result = a | b;
        break;
    case NumericOp::BitXor:
        result = a ^ b;
        break;
    case NumericOp::ShiftLeft:
        result = a << (b & 31);
        break;
    case NumericOp::ShiftRight:
        result = static_cast<uint32_t>(static_cast<int32_t>(a) >> (b & 31));
        break;
    case NumericOp::ShiftUnsigned: {
        const uint32_t bits =
            ee::FpuLe(0x4f000000u, x) ? ee::FpuCvtWS(ee::FpuSub(x, 0x4f000000u, nullptr)) | 0x80000000u : a;
        result = bits >> (b & 31);
        break;
    }
    default:
        return;
    }
    ValueSetInteger(ram, left, result, ext);
}
uint32_t ValueCopyRange(const GuestRam &ram, uint32_t begin, uint32_t end, uint32_t output) {
    for (uint32_t p = begin; p != end; p += 8, output += 8)
        if (output)
            ValueCopy(ram, output, p);
    return output;
}
void StackInsert(const GuestRam &ram, uint32_t stack, uint32_t position, uint32_t value, uint32_t sp,
                 StorageExternals &ext) {
    uint32_t end = ram.U32(stack + 8);
    if (end == ram.U32(stack + 12)) {
        const uint32_t oldBegin = ram.U32(stack + 4), oldCount = (end - oldBegin) / 8;
        const uint32_t newCount = oldCount ? oldCount * 2 : 1, bytes = newCount * 8;
        const uint32_t allocation = newCount ? ext.Allocate(16, bytes) : 0;
        uint32_t output = ValueCopyRange(ram, ram.U32(stack + 4), position, allocation);
        if (output)
            ValueCopy(ram, output, value);
        output = ValueCopyRange(ram, position, ram.U32(stack + 8), output + 8);
        const uint32_t begin = ram.U32(stack + 4);
        end = ram.U32(stack + 8);
        for (uint32_t p = begin; p != end; p += 8)
            ValueRelease(ram, p, ext);
        if (ram.U32(stack + 4))
            ext.Call(0x575da0, {ram.U32(stack + 4)});
        ram.W32(stack + 8, output);
        ram.W32(stack + 12, allocation + bytes);
        ram.W32(stack + 4, allocation);
    } else {
        if (end) {
            ValueCopy(ram, end, end - 8);
            end = ram.U32(stack + 8);
        }
        ram.W32(stack + 8, end + 8);
        const uint32_t temporary = sp - 96;
        ValueCopy(ram, temporary, value);
        uint32_t p = ram.U32(stack + 8) - 16;
        const int32_t count = static_cast<int32_t>(p - position) / 8;
        for (int32_t i = 0; i < count; ++i) {
            ValueAssign(ram, p, p - 8, ext);
            p -= 8;
        }
        ValueAssign(ram, position, temporary, ext);
        ValueRelease(ram, temporary, ext);
    }
}
} // namespace gt4::game::strobe
