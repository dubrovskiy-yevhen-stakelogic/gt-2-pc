// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/text.h"
#include "ee/fpu.h"
#include "game/math/decimal_text.h"
#include <algorithm>
#include <charconv>

namespace gt4::game::strobe {
namespace {
char *FixedSix(const GuestRam &ram, uint32_t raw, char *output) {
    std::array<uint64_t,633> powers{};
    for(uint32_t i=0;i<633;++i){const auto address=0x6ccbd8+i*8;powers[i]=uint64_t(ram.U32(address))|(uint64_t(ram.U32(address+4))<<32);}
    const auto text=FloatFixedSixText(raw,powers);
    std::copy(text.begin(),text.end(),output);return output+text.size();
}
} // namespace
bool ValueTextAccepts(const GuestRam &ram, uint32_t value) {
    if (ram.U32(value) != 6)
        return true;
    const uint32_t raw = ram.U32(value + 4);
    if (ee::FpuEq(raw, ee::FpuCvtSW(ee::FpuCvtWS(raw))))
        return true;
    if (((raw >> 23) & 255u) >= 158)
        return false;
    char buffer[128];
    return FixedSix(ram, raw, buffer) - buffer < 16;
}
bool ValueText(const GuestRam &ram, uint32_t value, uint32_t sp, StorageExternals &ext, uint32_t *text) {
    const uint32_t tag = ram.U32(value);
    uint32_t literal = 0x6ad600;
    switch (tag) {
    case 3:
    case 4:
        *text = ram.U32(value + 4) + (tag == 3 ? 2u : 0u);
        return true;
    case 0:
        literal = 0x6ad5b8;
        break;
    case 1:
        literal = 0x6ad5c0;
        break;
    case 5:
        literal = ram.U32(value + 4) ? 0x6ad5c8 : 0x6ad5d0;
        break;
    case 7:
        literal = 0x6ad5f0;
        break;
    case 13:
        literal = 0x6ad5e0;
        break;
    case 6: {
        const uint32_t raw = ram.U32(value + 4), integer = ee::FpuCvtWS(raw);
        char buffer[128];
        std::to_chars_result result;
        if (ee::FpuEq(raw, ee::FpuCvtSW(integer)))
            result = std::to_chars(buffer, buffer + sizeof buffer, static_cast<int32_t>(integer));
        else {
            const uint32_t exponent = (raw >> 23) & 255u;
            if (exponent >= 158)
                return false;
            result = {FixedSix(ram, raw, buffer), std::errc{}};
        }
        if (result.ec != std::errc{} || result.ptr - buffer >= 16)
            return false;
        const uint32_t scratch = sp - 48;
        for (uint32_t i = 0; i < static_cast<uint32_t>(result.ptr - buffer); ++i)
            ram.W8(scratch + i, static_cast<uint8_t>(buffer[i]));
        ram.W8(scratch + static_cast<uint32_t>(result.ptr - buffer), 0);
        ValueSetOwnedString(ram, value, scratch, ext);
        *text = ram.U32(value + 4) + 2;
        return true;
    }
    default:
        break;
    }
    ValueSetString(ram, value, literal, ext);
    *text = ram.U32(value + 4) + (ram.U32(value) == 3 ? 2u : 0u);
    return true;
}
bool ValueAdd(const GuestRam &ram, uint32_t left, uint32_t right, uint32_t sp, StorageExternals &ext) {
    if (ram.U32(left) - 3u >= 2 && ram.U32(right) - 3u >= 2) {
        ValueSetNumber(ram, left, ee::FpuAdd(ValueNumber(ram, left), ValueNumber(ram, right), nullptr), ext);
        return true;
    }
    if (!ValueTextAccepts(ram, left) || !ValueTextAccepts(ram, right))
        return false;
    const uint32_t a = sp - 112, b = sp - 96;
    ValueCopy(ram, a, left);
    ValueCopy(ram, b, right);
    uint32_t first = 0, second = 0;
    ValueText(ram, a, sp - 112, ext, &first);
    ValueText(ram, b, sp - 112, ext, &second);
    uint32_t n = 0, m = 0;
    while (ram.U8(first + n))
        ++n;
    while (ram.U8(second + m))
        ++m;
    ValueRelease(ram, left, ext);
    ram.W32(left, 3);
    const uint32_t joined = ext.Allocate(16, n + m + 4);
    ram.W16(joined, 0);
    ram.W32(left + 4, joined);
    for (uint32_t i = 0; i <= n; ++i)
        ram.W8(joined + 2 + i, ram.U8(first + i));
    for (uint32_t i = 0; i <= m; ++i)
        ram.W8(joined + 2 + n + i, ram.U8(second + i));
    ValueRelease(ram, b, ext);
    ValueRelease(ram, a, ext);
    return true;
}
bool ValueCompare(const GuestRam &ram, CompareOp op, uint32_t left, uint32_t right, uint32_t sp, StorageExternals &ext,
                  bool *result) {
    const uint32_t a = ram.U32(left), b = ram.U32(right);
    if (op != CompareOp::TextGreater && a - 3u >= 2 && b - 3u >= 2) {
        if (op == CompareOp::Less)
            *result = !ee::FpuLe(ValueNumber(ram, right), ValueNumber(ram, left));
        else
            *result = (a == 0 && b == 0) || (a == 1 && b == 1) || ValueEqualBits(ram, left, right);
        return true;
    }
    if (!ValueTextAccepts(ram, left) || !ValueTextAccepts(ram, right))
        return false;
    const uint32_t temporaryLeft = sp - 64, temporaryRight = sp - 48;
    ValueCopy(ram, temporaryLeft, left);
    ValueCopy(ram, temporaryRight, right);
    uint32_t textLeft = 0, textRight = 0;
    ValueText(ram, temporaryLeft, sp - 64, ext, &textLeft);
    ValueText(ram, temporaryRight, sp - 64, ext, &textRight);
    uint32_t i = 0;
    while (ram.U8(textLeft + i) && ram.U8(textLeft + i) == ram.U8(textRight + i))
        ++i;
    const int32_t difference = static_cast<int32_t>(ram.U8(textLeft + i)) - ram.U8(textRight + i);
    *result = op == CompareOp::Equal ? difference == 0 : (op == CompareOp::Less ? difference < 0 : difference > 0);
    ValueRelease(ram, temporaryRight, ext);
    ValueRelease(ram, temporaryLeft, ext);
    return true;
}
} // namespace gt4::game::strobe
