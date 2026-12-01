// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/runtime.h"
#include "ee/fpu.h"

namespace gt4::game::strobe {
bool RuntimeTick(const GuestRam &ram, uint32_t runtime, uint32_t dt, uint32_t sp, PropertyExternals &ext,
                 uint32_t stepBudget) {
    if (!ram.U32(runtime))
        return true;
    uint32_t fraction =
        ee::FpuAdd(ram.U32(runtime + 0x1c), ee::FpuMul(dt, ram.U32(ram.U32(runtime + 12) + 0x1c), nullptr), nullptr);
    ram.W32(runtime + 0x1c, fraction);
    const uint32_t frame = sp - 64;
    while (ee::FpuLe(0x3f800000, fraction)) {
        if (!stepBudget--)
            return false;
        ram.W32(runtime + 0x20, ram.U32(runtime + 0x20) + 1);
        ext.InvokeAt(frame, 0x4756c0, {runtime});
        if (!ram.U32(runtime + 0x24))
            ram.W32(runtime + 0x2c, 0);
        else {
            if (!ram.U32(runtime + 0x2c) && ram.U32(runtime + 0x10)) {
                const uint32_t name = runtime + 0x168;
                uint32_t data = ram.U32(name), length = ram.U32(data - 16);
                if (length)
                    ram.W8(data + length, 0);
                ext.InvokeAt(frame, 0x4757d0, {runtime, length ? data : 0x6ad4b0});
                auto writable = [&]() {
                    uint32_t p = ram.U32(name);
                    if (ram.U32(p - 8) > 1) {
                        StringReserve(ram, name, ram.U32(p - 16), true, ext);
                        p = ram.U32(name);
                    }
                    ram.W32(p - 4, 1);
                };
                writable();
                writable();
                const uint32_t begin = ram.U32(name);
                writable();
                data = ram.U32(name);
                length = ram.U32(data - 16);
                writable();
                data = ram.U32(name);
                StringReplace(ram, name, begin - data, data + length - begin, 0, 0, ext);
                writable();
            }
            ram.W32(runtime + 0x2c, 1);
        }
        fraction = ee::FpuSub(ram.U32(runtime + 0x1c), 0x3f800000, nullptr);
        ram.W32(runtime + 0x1c, fraction);
    }
    ext.InvokeAt(frame, 0x47d1b8, {runtime + 0x40});
    return true;
}
} // namespace gt4::game::strobe
