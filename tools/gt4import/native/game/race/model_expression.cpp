#include "game/race/model_expression.h"
#include "ee/fpu.h"
#include "game/math/libm.h"
#include <array>
#include <stdexcept>

namespace gt4::game::race {
static void RunExpression(const GuestRam &r, uint32_t banks, uint32_t codeBase, uint32_t offset, uint32_t callback,
                          ReplayExternals &ext, const std::array<uint32_t, 3> *mapped) {
    std::array<uint32_t, 257> values{};
    std::array<bool, 257> initialized{};
    int32_t top = 1, frame = 0;
    uint32_t pc = codeBase + offset;
    const auto load = [&](int32_t at) {
        if (at < 0 || at >= 257 || !initialized[at])
            throw std::logic_error("MDLS expression reads undefined stack");
        return values[at];
    };
    const auto store = [&](int32_t at, uint32_t v) {
        if (at < 0 || at >= 257)
            throw std::logic_error("MDLS expression writes outside stack");
        values[at] = v;
        initialized[at] = true;
    };
    const auto push = [&](uint32_t v) { store(++top, v); };
    const auto pop = [&]() { return load(top--); };
    const auto word = [&]() {
        const uint32_t v = r.U16(pc);
        pc += 2;
        return v;
    };
    const auto variable = [&](uint32_t index) {
        if (mapped && (index >> 14) >= mapped->size())
            throw std::logic_error("MDLS expression bank out of range");
        const uint32_t bank = mapped ? (*mapped)[index >> 14] : r.U32(banks + (index >> 14) * 4);
        return bank ? bank + (index & 0x3fff) * 4 : 0;
    };
    using namespace ee;
    for (uint32_t count = 0; count < 10000 && top >= 0 && top < 256; ++count) {
        const uint8_t op = r.U8(pc++);
        switch (op) {
        case 0x10: {
            const int32_t i = static_cast<int16_t>(word());
            push(load(frame + i));
            break;
        }
        case 0x11: {
            const uint32_t v = r.U32(pc);
            pc += 4;
            push(v);
            break;
        }
        case 0x12: {
            const uint32_t p = variable(word());
            push(p ? r.U32(p) : 0);
            break;
        }
        case 0x13: {
            const int32_t i = static_cast<int16_t>(word());
            const uint32_t v = pop();
            store(frame + i, v);
            break;
        }
        case 0x14: {
            const uint32_t p = variable(word()), v = pop();
            if (p)
                r.W32(p, v);
            break;
        }
        case 0x20:
            top += r.U8(pc++);
            break;
        case 0x21:
            push(static_cast<uint32_t>(frame));
            ++top;
            break;
        case 0x22: {
            const uint32_t args = r.U8(pc++), target = word();
            store(top - static_cast<int32_t>(args), pc);
            frame = top - static_cast<int32_t>(args) - 1;
            pc = codeBase + target;
            break;
        }
        case 0x23: {
            if (!frame)
                return;
            const uint32_t args = r.U8(pc), result = load(top);
            top = frame - 1;
            store(frame - 1 - static_cast<int32_t>(args), result);
            pc = load(frame + 1);
            frame = static_cast<int32_t>(load(frame));
            break;
        }
        case 0x24:
            pc = codeBase + word();
            break;
        case 0x25: {
            const int32_t delta = static_cast<int16_t>(word());
            pc += static_cast<uint32_t>(delta);
            break;
        }
        case 0x26:
        case 0x27: {
            const int32_t delta = static_cast<int16_t>(word());
            const uint32_t v = pop();
            if ((v == 0) == (op == 0x26))
                pc += static_cast<uint32_t>(delta);
            break;
        }
        case 0x28:
            --top;
            break;
        case 0x30:
        case 0x31:
        case 0x32:
        case 0x33:
        case 0x34:
        case 0x35:
        case 0x36:
        case 0x37:
        case 0x38:
        case 0x39:
        case 0x3a:
        case 0x40:
        case 0x41:
        case 0x42:
        case 0x80:
        case 0x81:
        case 0x82:
        case 0x83:
        case 0x84:
        case 0x85:
        case 0x86:
        case 0x87:
        case 0x88:
        case 0x89:
        case 0x8a:
        case 0xb0:
        case 0xb1:
        case 0xb2: {
            const uint32_t b = pop(), a = load(top);
            const int32_t sa = static_cast<int32_t>(a), sb = static_cast<int32_t>(b);
            uint32_t v = a;
            switch (op) {
            case 0x30:
                v = a + b;
                break;
            case 0x31:
                v = a - b;
                break;
            case 0x32:
                v = a * b;
                break;
            case 0x33:
                if (b)
                    v = a == 0x80000000 && b == 0xffffffff ? a : static_cast<uint32_t>(sa / sb);
                break;
            case 0x34:
                if (!b)
                    throw std::logic_error("MDLS integer remainder by zero");
                v = a == 0x80000000 && b == 0xffffffff ? 0 : static_cast<uint32_t>(sa % sb);
                break;
            case 0x35:
                v = sa < sb;
                break;
            case 0x36:
                v = sa <= sb;
                break;
            case 0x37:
                v = sa > sb;
                break;
            case 0x38:
                v = sa >= sb;
                break;
            case 0x39:
                v = a == b;
                break;
            case 0x3a:
                v = a != b;
                break;
            case 0x40:
                v = a & b;
                break;
            case 0x41:
                v = a | b;
                break;
            case 0x42:
                v = a ^ b;
                break;
            case 0x80:
                v = FpuAdd(a, b, nullptr);
                break;
            case 0x81:
                v = FpuSub(a, b, nullptr);
                break;
            case 0x82:
                v = FpuMul(a, b, nullptr);
                break;
            case 0x83:
                v = FpuDiv(a, b, nullptr);
                break;
            case 0x84:
                v = ext.Call(0x57d788, {a, b});
                break;
            case 0x85:
                v = !FpuLe(b, a);
                break;
            case 0x86:
                v = !FpuLt(b, a);
                break;
            case 0x87:
                v = !FpuLe(a, b);
                break;
            case 0x88:
                v = !FpuLt(a, b);
                break;
            case 0x89:
                v = FpuEq(a, b);
                break;
            case 0x8a:
                v = !FpuEq(a, b);
                break;
            case 0xb0:
                v = LibmPow(a, b);
                break;
            case 0xb1:
                v = LibmAtan2(a, b);
                break;
            case 0xb2: {
                const uint32_t inverse = FpuDiv(0x3f800000, b, nullptr);
                const uint32_t integer = FpuCvtSW(FpuCvtWS(FpuMul(a, inverse, nullptr)));
                v = FpuMul(FpuSub(a, FpuMul(integer, b, nullptr), nullptr), inverse, nullptr);
                break;
            }
            }
            store(top, v);
            break;
        }
        case 0x3b:
            store(top, 0u - load(top));
            break;
        case 0x3c:
            store(top, FpuCvtSW(load(top)));
            break;
        case 0x44:
            store(top, load(top) << 1);
            break;
        case 0x45:
            store(top, static_cast<uint32_t>(static_cast<int32_t>(load(top)) >> 1));
            break;
        case 0x46:
            store(top, ~load(top));
            break;
        case 0x8b:
            store(top, FpuNeg(load(top)));
            break;
        case 0x8c:
            store(top, FpuCvtWS(load(top)));
            break;
        case 0xa0: {
            const uint32_t random = ext.Call(0x5a5600, {});
            store(top, FpuMul(FpuDiv(load(top), 0x4effffff, nullptr), FpuCvtSW(random), nullptr));
            break;
        }
        case 0xa1:
            store(top, LibmSin(load(top)));
            break;
        case 0xa2:
            store(top, LibmCos(load(top)));
            break;
        case 0xa3:
            store(top, LibmTan(load(top)));
            break;
        case 0xa4:
            store(top, FpuSqrt(load(top), nullptr));
            break;
        case 0xa5:
            store(top, FpuSub(0x3f000000, FpuMul(LibmCos(load(top)), 0x3f000000, nullptr), nullptr));
            break;
        case 0xc0:
        case 0xc1: {
            const uint32_t id = word(), index = word();
            if (!callback)
                push(0);
            else {
                const uint32_t slot = r.U32(callback) + (op == 0xc0 ? 0x20 : 0x28);
                push(ext.Call(r.U32(slot + 4), {callback + static_cast<uint32_t>(r.S16(slot)), id, variable(index)}));
            }
            break;
        }
        default:
            break; // Original unknown bytecodes consume one byte.
        }
    }
}
void ModelExpression(const GuestRam &r, uint32_t banks, uint32_t codeBase, uint32_t offset, uint32_t callback,
                     ReplayExternals &ext) {
    RunExpression(r, banks, codeBase, offset, callback, ext, nullptr);
}
void ModelExpression(const GuestRam &r, const std::array<uint32_t, 3> &banks, uint32_t codeBase, uint32_t offset,
                     uint32_t callback, ReplayExternals &ext) {
    RunExpression(r, 0, codeBase, offset, callback, ext, &banks);
}
} // namespace gt4::game::race
