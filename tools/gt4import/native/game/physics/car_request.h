#pragma once
// CORE.GT4 US1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
// Car request handler 0x003f19e0(car, p[+1088], kind, value), called by the car input 0x00349fd0 (call site
// 0x0034a118) for kind 0 / 1 cars (p[+1126] < 2) when the controller output byte +20 is set - in replays the
// recorded stream supplies it (Rdemo3, mode 3, step 405: kind 5). p = car + 260, s2 = car + 20.
//   kind 4: car +129 != value -> car +129 = value, car +136 = f32 table 0x006220c8[value], car +132 = 0x006220b0[value],
//           0x00354e38(car) (0 < car +1488) -> car +131 = byte table 0x006220a8[value].
//   kind 5: car +130 != value -> car +130 = value; value 0, p[+1127] == 0 and car +48 in {1, 2} -> tail call
//           0x00463c28(car + 20, 6, 0) = AiChangeLine (ai_driver.h; the car's embedded driver block at car +20).
//   kind 6: p[+1196] (s16) != 0 and 0x00343c20(car) == 0 (CarLapState, step_misc.h; conductor vf296 must be
//           0x003577f0) -> b = p[+1201]: value 0: b & 8 -> p[+1201] = b & 0xf7, then b & 4 -> p[+1473] = 1;
//           value != 0: !(b & 8) -> p[+1473] = 0, p[+1201] = b | 8 (0x003f1af8..0x003f1b58).
//   kind 10: 0x00387d38 / 0x00469e48 (not ported: refused).
//   other kinds: nothing.
// Returns false when the original would enter a path that is not ported (nothing written in that case except what
// the original writes before that call, which is the same here).
#include <cstdint>

#include "ee/fpu.h"
#include "game/physics/ai_driver.h"
#include "game/physics/ai_guest.h"
#include "game/physics/step_misc.h"

namespace gt4::game::physics {

// The line change of kind 5 (0x00463c28); `lineChange` replaces it (gate boundary: menu_replay_codec part H records
// the call and compares its arguments with the original's), default AiChangeLine. Its result is not used (the call
// site 0x0034a118 reloads v0).
using CarLineChange = void (*)(const GuestRam& g, uint32_t drv, uint32_t line, uint32_t immediate);
inline void CarLineChangeDefault(const GuestRam& g, uint32_t drv, uint32_t line, uint32_t immediate) {
    AiChangeLine(g, drv, line, immediate);
}

inline bool CarRequestHandler(const GuestRam& g, uint32_t car, uint32_t kind, uint32_t value,
                              CarLineChange lineChange = CarLineChangeDefault) {
    const uint32_t p = car + 260;
    value &= 0xffu;
    if (kind == 5) {
        if (g.U8(car + 130) == value) return true;
        g.SetU8(car + 130, static_cast<uint8_t>(value));
        if (value != 0 || g.U8(p + 1127) != 0) return true;
        const uint32_t b = g.U8(car + 48);
        if (b == 1 || b == 2) lineChange(g, car + 20, 6, 0);   // tail call 0x00463c28
        return true;
    }
    if (kind == 4) {
        if (g.U8(car + 129) == value) return true;
        g.SetU8(car + 129, static_cast<uint8_t>(value));
        g.SetU32(car + 136, g.U32(0x006220c8u + 4 * value));
        g.SetU32(car + 132, g.U32(0x006220b0u + 4 * value));
        if (ee::FpuLt(0, g.U32(car + 1488))) g.SetU8(car + 131, g.U8(0x006220a8u + value));   // 0x00354e38
        return true;
    }
    if (kind == 6) {
        if (g.S16(p + 1196) == 0) return true;
        const uint32_t cvt = g.U32(g.U32(car + 4) + 0x10140u);
        if (g.S16(cvt + 296) != 0 || g.U32(cvt + 300) != 0x003577f0u) return false;   // CarLapState's vf296
        if (CarLapState(g, car) != 0) return true;
        const uint8_t b = g.U8(p + 1201);
        if (value == 0) {
            if (b & 8) {
                g.SetU8(p + 1201, static_cast<uint8_t>(b & 0xf7));
                if (b & 4) g.SetU8(p + 1473, 1);
            }
        } else if ((b & 8) == 0) {
            g.SetU8(p + 1473, 0);
            g.SetU8(p + 1201, static_cast<uint8_t>(b | 8));
        }
        return true;
    }
    if (kind == 10) return false;                 // 0x00387d38 / 0x00469e48 not ported
    return true;
}

}  // namespace gt4::game::physics
