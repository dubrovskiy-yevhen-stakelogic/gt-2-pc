#include "game/race/display_instruments.h"
#include "game/race/display_options.h"
#include "game/race/display_timing.h"
#include "game/math/libm.h"
#include "ee/fpu.h"
#include <array>
#include <vector>
#include <stdexcept>
namespace gt4::game::race {
namespace {
void BuildTachometerWarning(const GuestRam &ram, uint32_t meter) {
    const uint32_t radius = ram.U32(meter + 0x88c);
    if (ee::FpuLe(radius, 0))
        return;
    const auto sub = [](uint32_t a, uint32_t b) { return ee::FpuSub(a, b, nullptr); };
    const auto mul = [](uint32_t a, uint32_t b) { return ee::FpuMul(a, b, nullptr); };
    const auto add = [](uint32_t a, uint32_t b) { return ee::FpuAdd(a, b, nullptr); };
    const auto div = [](uint32_t a, uint32_t b) { return ee::FpuDiv(a, b, nullptr); };
    const uint32_t last = ram.U32(meter + 0x4c), first = ram.U32(meter + 0x48), low = ram.U32(meter + 0x1c),
                   warning = add(first, div(mul(sub(last, first), sub(ram.U32(meter + 0x894), low)),
                                            sub(ram.U32(meter + 0x20), low))),
                   span = sub(last, warning), outer = add(radius, ram.U32(meter + 0x890));
    int32_t segments = static_cast<int32_t>(ee::FpuCvtWS(div(mul(span, 0x42100000), 0x43b40000)));
    uint32_t angle = 0, step = 0;
    if (ee::FpuLe(last, warning))
        segments = 0;
    else {
        if (segments < 2)
            segments = 2;
        angle = mul(warning, 0x3c8efa34);
        step = div(mul(span, 0x3c8efa34), ee::FpuCvtSW(static_cast<uint32_t>(segments)));
    }
    const uint32_t bank = (ram.U32(meter + 0x85c) + 1) & 1;
    ram.W32(meter + 0x85c, bank);
    const uint32_t begin = ram.U32(meter + 0x864 + bank * 4), color = ram.U32(meter + 0x898);
    uint32_t cursor = begin, vertices = 0, triangles = 0;
    std::vector<std::array<uint32_t, 3>> strip;
    std::vector<std::array<uint32_t, 3>> blocks;
    const auto flush = [&] {
        if (strip.size() < 3) {
            strip.clear();
            return;
        }
        const uint32_t n = static_cast<uint32_t>(strip.size()), block = cursor;
        ram.W32(block + 0x10, 0x6c01c0c0);
        ram.W32(block + 0x14, n | 0x8000);
        ram.W32(block + 0x18, (0x44 << 15) | 0x30004000);
        ram.W32(block + 0x1c, 0x412);
        ram.W32(block + 0x20, 0);
        ram.W32(block + 0x24, 0x6202c040);
        ram.W8(block + 0x28, 1);
        ram.W8(block + 0x29, static_cast<uint8_t>(n * 3 - 6));
        ram.W8(block + 0x2a, 0);
        ram.W8(block + 0x2b, 0);
        ram.W32(block + 0x2c, (n << 16) | 0x6800c000);
        cursor = block + 0x30;
        for (const auto &v : strip)
            for (uint32_t component : v) {
                ram.W32(cursor, component);
                cursor += 4;
            }
        ram.W32(cursor, (n << 16) | 0x6e00c080);
        cursor += 4;
        for (uint32_t i = 0; i < n; ++i) {
            ram.W32(cursor, color);
            cursor += 4;
        }
        while (cursor & 15) {
            ram.W32(cursor, 0);
            cursor += 4;
        }
        const uint32_t qwords = (cursor - block - 16) / 16;
        ram.W32(block, cursor);
        ram.W32(block + 4, qwords);
        ram.W32(block + 8, 0);
        blocks.push_back({block + 16, qwords, 0});
        vertices += n;
        triangles += n - 2;
        strip.clear();
    };
    const auto push = [&](const std::array<uint32_t, 3> &v) {
        strip.push_back(v);
        if (strip.size() == 64) {
            const auto penultimate = strip[62], lastVertex = strip[63];
            flush();
            strip.push_back(penultimate);
            strip.push_back(lastVertex);
        }
    };
    const int32_t points = static_cast<int32_t>(static_cast<uint32_t>(segments) + 1);
    if (segments > 0 && points > 0)
        for (int32_t i = 0; i < points; ++i) {
            uint32_t sine, cosine;
            LibmSinCos(angle, &sine, &cosine);
            angle = add(angle, step);
            push({mul(cosine, radius), mul(sine, radius), 0});
            push({mul(cosine, outer), mul(sine, outer), 0});
        }
    flush();
    ram.W32(cursor, 0);
    ram.W8(cursor + 8, 0);
    ram.W8(cursor + 9, 0);
    ram.W16(cursor + 10, static_cast<uint16_t>(blocks.size()));
    ram.W16(cursor + 12, static_cast<uint16_t>(vertices));
    ram.W16(cursor + 14, static_cast<uint16_t>(triangles));
    for (uint32_t i = 0; i < blocks.size(); ++i) {
        ram.W32(cursor + 16 + i * 8, blocks[i][0]);
        ram.W16(cursor + 20 + i * 8, static_cast<uint16_t>(blocks[i][1]));
        ram.W16(cursor + 22 + i * 8, static_cast<uint16_t>(blocks[i][2]));
    }
    ram.W32(meter + 0x860, cursor);
}
} // namespace
void ConfigureDisplayInstrumentLimits(const GuestRam &ram, uint32_t display, int32_t entry, uint32_t sp,
                                      DisplayMessageExternals &ext) {
    const uint32_t org = ram.U32(display + 4), list = ram.U32(org + 0x60),
                   car = ram.U32(ram.U32(ram.U32(list + 8) + static_cast<uint32_t>(entry) * 4) + 0x18),
                   physics = ram.U32(car + 0x10), units = ram.U32(0x6244d8);
    const uint32_t scaled = ee::FpuDiv(ee::FpuMul(ram.U32(physics + 0xfd8), 0x3f8ccccc, nullptr), 0x41b1c71b, nullptr);
    int32_t sections = static_cast<int32_t>(ee::FpuCvtWS(scaled) + 1);
    if (sections > 4)
        sections = 4;
    if (sections < 2)
        sections = 2;
    const uint32_t speed = static_cast<uint32_t>(sections) * (units ? 50 : 80),
                   warning = ram.U8(physics + 0x1074) * 100u, limit = ram.U8(physics + 0x1075) * 1000u;
    ram.W32(sp - 48, units);
    ram.W32(sp - 44, speed);
    ram.W32(sp - 40, limit);
    ram.W32(sp - 36, warning);
    if (!ram.U32(display + 0x14))
        return;
    const auto call = [&](uint32_t slot, uint32_t value, uint32_t f12 = 0, uint32_t f13 = 0) {
        const uint32_t panel = ram.U32(display + 0x14), vt = ram.U32(panel + 0x14),
                       target = panel + static_cast<uint32_t>(ram.S16(vt + slot));
        if (!SetDisplayInstrumentProperty(ram, ram.U32(vt + slot + 4), target, value, 0, 0, 0, f12, f13, ext, sp - 48))
            throw std::logic_error("Unbound instrument limit virtual");
    };
    call(0x80, 0, 0, ee::FpuCvtSW(limit));
    call(0x88, warning);
    call(0x70, units != 0, ee::FpuCvtSW(speed));
    const uint32_t panel = ram.U32(display + 0x14);
    ram.W8(panel + 0x1a, ee::FpuEq(ram.U32(physics + 0x230), 0) ? 0 : 1);
    call(0x128, ram.U32(0x6244e8));
    call(0xa8, ram.U8(physics + 0x246) == 1 ? 1 : 0);
    call(0x60, 0);
}
bool StepDisplayInstrument(const GuestRam &ram, uint32_t function, uint32_t object, uint32_t dt) {
    switch (function) {
    case 0x3ab458:
        ram.W32(object + 0x1c, ram.U32(object + 0x18));
        return true;
    case 0x3a54f8: {
        ram.W32(object + 0x38, ram.U32(object + 0x18));
        ram.W32(object + 0x68, ram.U32(object + 0x1c));
        const auto aligned = [&](int32_t position, int32_t size, uint32_t flags) {
            if ((flags & 4) && ram.U32(0x6184f0))
                position += (flags & 8) ? 96 : -96;
            return position - ((flags & 3) == 0 ? 0 : (flags & 3) == 1 ? size : size >> 1);
        };
        const int32_t x = aligned(ram.S16(object + 4), ram.S16(object + 8), ram.U8(object + 1)),
                      y = aligned(ram.S16(object + 6), ram.S16(object + 10), ram.U8(object + 2));
        for (uint32_t slot : {0x38u, 0x40u, 0x20u})
            for (uint32_t i = 0; i < 2; ++i) {
                const uint32_t child = object + 0x20 + i * 0x30, vt = ram.U32(child + 0x14),
                               target = child + static_cast<uint32_t>(ram.S16(vt + slot));
                if (ram.U32(vt + slot + 4) != (slot == 0x38 ? 0x3aec80u : slot == 0x40 ? 0x3aec90u : 0x3ab458u))
                    throw std::logic_error("Unbound pedal meter virtual");
                if (slot == 0x20)
                    StepDisplayInstrument(ram, 0x3ab458, target, dt);
                else {
                    const uint32_t offset = slot == 0x38 ? 4 : 8;
                    ram.W16(target + offset + 2, static_cast<uint16_t>(slot == 0x38 ? y + 4 : 56));
                    ram.W16(target + offset,
                            static_cast<uint16_t>(slot == 0x38 ? x + (i ? 1 : ram.S16(object + 8) - 5) : 4));
                }
            }
        return true;
    }
    case 0x3a77f0:
        if (!ram.U8(object + 0x18)) {
            for (uint32_t i = 0; i < 3; ++i) {
                const uint32_t indicator = object + 0x2bc + i * 0x44;
                ram.W8(indicator + 0x40, ram.U8(object + (i == 0 ? 0x1e : i == 1 ? 0x22 : 0x20)));
                StepDisplayInstrument(ram, 0x3a6c08, indicator, dt);
            }
            StepDisplayInstrument(ram, 0x3a6d60, object + 0x124, dt);
            StepDisplayInstrument(ram, 0x3a7048, object + 0x17c, dt);
            StepDisplayInstrument(ram, 0x3a72f0, object + 0x1d4, dt);
            ram.W32(object + 0x228, ram.U32(object + 0x24));
            ram.W32(object + 0x22c, ram.U32(object + 0x28));
            StepDisplayInstrument(ram, 0x3a54f8, object + 0x210, dt);
        }
        return true;
    case 0x3aec68:
        return true;
    case 0x3a4338:
        DisplayEnvelopeStep(ram, object + 0x28, 0x3c888888);
        return true;
    case 0x3a6c08:
        StepDisplayBlink(ram, object + 0x18, dt);
        return true;
    case 0x3a6d60:
        if (ram.U8(object + 0x57) && ram.U8(object + 0x54) != ram.U8(object + 0x55)) {
            ram.W8(object + 0x55, ram.U8(object + 0x54));
            DisplayEnvelopeSchedule(ram, object + 0x38, 0, 0, 0, 0x3e199999);
        }
        DisplayEnvelopeStep(ram, object + 0x38, dt);
        return true;
    case 0x3a7048:
        SetDisplayBlinkRepeat(ram, object + 0x18, ram.U8(object + 0x57) || ram.S8(object + 0x54) <= 0 ? 0xffffffff : 0,
                              1);
        if (ram.S8(object + 0x54) <= 0)
            DisplayEnvelopeFall(ram, object + 0x38, 0x3e4ccccc);
        else {
            ram.W8(object + 0x55, ram.U8(object + 0x54));
            DisplayEnvelopeRise(ram, object + 0x38, 0x3e4ccccc);
        }
        StepDisplayBlink(ram, object + 0x18, dt);
        DisplayEnvelopeStep(ram, object + 0x38, dt);
        return true;
    case 0x3a72f0:
        StepDisplayBlink(ram, object + 0x1c, dt);
        SetDisplayBlinkRepeat(ram, object + 0x1c, ram.U8(object + 0x18) ? 0xffffffff : 0, 0);
        return true;
    case 0x3aa2a8: {
        const uint32_t value = ee::FpuAdd(ram.U32(object + 8), ee::FpuMul(ram.U32(object + 4), dt, nullptr), nullptr);
        ram.W32(object + 8, ee::FpuSub(value, ee::FpuCvtSW(ee::FpuCvtWS(value)), nullptr));
        return true;
    }
    case 0x3aa488:
        for (uint32_t i = 0; i < 5; ++i)
            StepDisplayInstrument(ram, 0x3aa2a8, object + 0x28 + i * 0x24, dt);
        return true;
    case 0x3aa058:
        StepDisplayBlink(ram, object + 0x22c, dt);
        StepDisplayInstrument(ram, 0x3a4338, object + 0x74, dt);
        StepDisplayInstrument(ram, 0x3a4338, object + 0xe0, dt);
        StepDisplayInstrument(ram, 0x3aa488, object + 0x150, dt);
        return true;
    case 0x3a8668:
        StepDisplayInstrument(ram, 0x3a6d60, object + 0xa20, dt);
        StepDisplayInstrument(ram, 0x3a72f0, object + 0xad0, dt);
        StepDisplayInstrument(ram, 0x3a7048, object + 0xa78, dt);
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t indicator = object + 0xb3c + i * 0x44;
            ram.W8(indicator + 0x40, ram.U8(object + (i == 0 ? 0x1e : i == 1 ? 0x22 : 0x20)));
            StepDisplayInstrument(ram, 0x3a6c08, indicator, dt);
        }
        return true;
    default:
        return false;
    }
}
bool SetDisplayInstrumentProperty(const GuestRam &ram, uint32_t function, uint32_t panel, uint32_t a1, uint32_t a2,
                                  uint32_t a3, uint32_t a4, uint32_t f12, uint32_t f13, DisplayMessageExternals &ext,
                                  uint32_t sp) {
    if (function >= 0x3a7468 && function <= 0x3a7530 && (function - 0x3a7468) % 8 == 0)
        return true; // Each of these original base virtuals is exactly jr ra; nop.
    struct Store {
        uint32_t function, offset;
    };
    constexpr Store floats[] = {{0x3a8378, 0x118}, {0x3a84a0, 0x2ac}, {0x3a84d0, 0xa0}, {0x3a84d8, 0xa4},
                                {0x3a84e0, 0xc8},  {0x3a84e8, 0xcc},  {0x3a94a0, 0xe0}, {0x3a94a8, 0x97c},
                                {0x3a95b0, 0xc40}, {0x3a95e8, 0x2c},  {0x3a95f0, 0x30}, {0x3a95f8, 0x34},
                                {0x3a9600, 0x38},  {0x3aa250, 0xdc},  {0x3aa258, 0x148}};
    for (const auto &field : floats)
        if (function == field.function) {
            ram.W32(panel + field.offset, f12);
            return true;
        }
    constexpr Store words[] = {{0x3a84a8, 0xe8}, {0x3a95b8, 0x9d8}, {0x3a95c0, 0xb24}, {0x3aa260, 0x14c}};
    for (const auto &field : words)
        if (function == field.function) {
            ram.W32(panel + field.offset, a1);
            return true;
        }
    constexpr Store bytes[] = {{0x3a83a0, 0x1ec}, {0x3a83c0, 0x178}, {0x3a83c8, 0x17b}, {0x3a8430, 0x17c},
                               {0x3a8450, 0x1d0}, {0x3a8458, 0x1d3}, {0x3a8480, 0x290}, {0x3a94b0, 0xa74},
                               {0x3a94b8, 0xa77}, {0x3a9520, 0xae8}, {0x3a9540, 0xa78}, {0x3a9560, 0xacc},
                               {0x3a9568, 0xacf}, {0x3a9590, 0xc24}};
    for (const auto &field : bytes)
        if (function == field.function) {
            ram.W8(panel + field.offset, static_cast<uint8_t>(a1));
            return true;
        }
    switch (function) {
    case 0x3a8380:
    case 0x3a9418:
    case 0x3aa230:
        if (function == 0x3a9418)
            ram.W32(panel + 0x84, f12);
        ram.W16(panel + (function == 0x3a8380   ? 0x7a
                         : function == 0x3a9418 ? 0xa1a
                                                : 0x6e),
                static_cast<uint16_t>(ee::FpuCvtWS(ee::FpuAdd(f12, 0x3f000000, nullptr))));
        return true;
    case 0x3a83f0:
    case 0x3a94e0:
        ram.W8(panel + (function == 0x3a83f0 ? 0x17a : 0xa76), static_cast<uint8_t>(a1));
        ram.W8(panel + (function == 0x3a83f0 ? 0x1d2 : 0xace), static_cast<uint8_t>(a1));
        return true;
    case 0x3a84b0:
    case 0x3a95c8:
        if (static_cast<int32_t>(a1) < 4)
            ram.W32(panel + (function == 0x3a84b0 ? 0xf0 : 0xb2c) + a1 * 4, (a4 << 16) | a2 | (a3 << 8) | 0x80000000);
        return true;
    case 0x3a77b8:
    case 0x3a8630: {
        const uint32_t counter = panel + (function == 0x3a77b8 ? 0x48 : 0x9e8);
        ram.W16(counter + 0x30, 0);
        ram.W32(counter + 0x28, 0);
        for (uint32_t off = 0x32; off <= 0x36; off += 2)
            ram.W16(counter + off, 0);
        const uint32_t gear = panel + (function == 0x3a77b8 ? 0x178 : 0xa74);
        ram.W8(gear + 1, ram.U8(gear));
        return true;
    }
    case 0x3a8318:
        ram.W32(panel + 0x120, f13);
        ram.W32(panel + 0x11c, f12);
        return true;
    case 0x3a8338: {
        const uint32_t vt = ram.U32(panel + 0x114);
        if (ram.U32(vt + 0x54) != 0x3be228)
            throw std::logic_error("Unbound simple tachometer range virtual");
        const uint32_t meter = panel + 0x100 + static_cast<uint32_t>(ram.S16(vt + 0x50));
        ram.W32(meter + 0x20, ee::FpuCvtSW(a1));
        ram.W32(meter + 0x1c, 0);
        return true;
    }
    case 0x3aa850:
    case 0x3aa8d0:
    case 0x3aa9b8:
    case 0x3aaa38: {
        const auto channel = [&](uint32_t offset, uint32_t kind, uint32_t direction) {
            if (kind) {
                ram.W8(panel + offset, static_cast<uint8_t>(direction));
                ram.W32(panel + offset + 4, 0x40400000);
            }
            ram.W32(panel + offset + 12, kind == 1 ? 0x3f7d70a3 : kind == 2 ? 0x3e4ccccc : kind == 3 ? 0x3f7ae147 : 0);
            ram.W32(panel + offset + 16, kind == 1 ? 0x3ec7ae14 : kind == 2 ? 0x3f6e147a : kind == 3 ? 0x3f63d70a : 0);
            ram.W32(panel + offset + 20, kind == 1 ? 0x3c23d70a : kind == 2 ? 0x3de147ae : 0);
        };
        if (function == 0x3aa850 || function == 0x3aa9b8)
            channel(function == 0x3aa850 ? 0x28 : 0x70, a1 == 1 ? 1 : 0, 0);
        else if (function == 0x3aa8d0)
            channel(0x4c, a1 == 1 ? 2 : a1 == 2 ? 3 : 0, a1 == 1 ? 1 : 0);
        else {
            channel(0x94, a1 == 1 ? 2 : a1 == 3 ? 3 : 0, 0);
            channel(0xb8, a1 == 2 ? 3 : 0, 0);
        }
        return true;
    }
    case 0x3a9478: {
        const uint32_t meter = panel + 0xc8, warning = ee::FpuCvtSW(a1);
        if (!ee::FpuEq(ram.U32(meter + 0x894), warning) || !ram.U32(meter + 0x860)) {
            ram.W32(meter + 0x894, warning);
            BuildTachometerWarning(ram, meter);
        }
        return true;
    }
    case 0x3a9458: {
        if (!sp)
            throw std::logic_error("Onboard tachometer requires caller stack scratch");
        const uint32_t meter = panel + 0xc8, text = sp - 16 - 176;
        uint32_t lower = f12, upper = 0;
        for (uint32_t i = 0; i < 9; ++i) {
            const uint32_t row = 0x6a3d38 + i * 16;
            if (!ee::FpuLe(f13, ram.U32(row)))
                continue;
            ram.W32(meter + 0x890, 0x3e9f317a);
            upper = ram.U32(row + 4);
            lower = ram.U32(row + 8);
            uint32_t size = 0;
            for (uint32_t source : {meter + 0x86c, ram.U32(row + 12)})
                for (uint32_t k = 0;; ++k) {
                    const uint8_t ch = ram.U8(source + k);
                    if (size >= 128)
                        throw std::logic_error("Onboard tachometer picture name overflow");
                    ram.W8(text + size, ch);
                    if (!ch)
                        break;
                    ++size;
                }
            SetDisplayPicture(ram, meter, text, ext);
            break;
        }
        ram.W32(meter + 0x20, upper);
        ram.W32(meter + 0x1c, lower);
        ram.W32(meter + 0x24, 0);
        return true;
    }
    case 0x3a9438: {
        const uint32_t meter = panel + 0x6c, table = a1 ? 0x6a3c50 : 0x6a3c88, count = a1 ? 3 : 4;
        uint32_t upper = 0;
        for (uint32_t i = 0; i < count; ++i)
            if (ee::FpuLe(f12, ram.U32(table + i * 12))) {
                upper = ram.U32(table + i * 12 + 4);
                SetDisplayPicture(ram, meter, ram.U32(table + i * 12 + 8), ext);
                break;
            }
        ram.W32(meter + 0x20, upper);
        ram.W32(meter + 0x1c, 0);
        ram.W32(meter + 0x24, 0);
        return true;
    }
    default:
        return false;
    }
}
} // namespace gt4::game::race
