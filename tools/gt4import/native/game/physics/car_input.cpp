#include "game/physics/car_input.h"
#include "game/physics/car_request.h"

#include <cstring>

#include "ee/fpu.h"
#include "game/course/runway.h"
#include "game/math/geom.h"
#include "game/physics/ai_driver.h"
#include "game/physics/player_input.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;

uint32_t VTargetAt(const GuestRam& g, uint32_t vtable, uint32_t offset) { return g.U32(vtable + offset + 4); }

// 0x00395760(courseObject, record): drop from (x, y + 5, z); on a hit 0x003956f8 fills the record.
bool Drop(const GuestRam& g, uint32_t courseObject, uint8_t* rec) {
    const uint32_t runway = g.U32(g.U32(courseObject + 4) + 220);   // 0x00396800
    course::Runway r;
    if (runway >= 0x02000000u || !r.Attach(g.At(runway), 0x02000000u - runway)) return false;
    uint32_t point[3];
    std::memcpy(point, rec, 12);
    point[1] = FpuAdd(point[1], 0x40a00000u, nullptr);
    course::HitRecord hit;
    std::memset(hit.w, 0, sizeof hit.w);
    hit.w[11] = 0xffffffffu;
    if (!course::RaycastDown(r, &hit, point)) {
        rec[48] = 1;
        return false;
    }
    std::memcpy(rec + 16, &hit.w[1], 4);
    std::memcpy(rec + 28, &hit.w[7], 16);
    std::memcpy(rec + 12, &hit.w[11], 4);
    rec[50] = 0;
    rec[49] = static_cast<uint8_t>(hit.w[3]);
    rec[51] = static_cast<uint8_t>(hit.w[4]);
    std::memcpy(rec + 20, &hit.w[5], 4);
    std::memcpy(rec + 24, &hit.w[6], 4);
    rec[48] = 0;
    return true;
}
} // namespace

bool CourseDropRecord(const GuestRam& g, uint32_t courseObject, uint8_t rec[52]) { return Drop(g, courseObject, rec); }

bool CourseDrop(const GuestRam& g, uint32_t courseObject, uint32_t rec) {
    uint8_t r[52];
    std::memcpy(r, g.At(rec), 52);
    const bool hit = Drop(g, courseObject, r);
    for (uint32_t k = 0; k < 52; ++k) g.SetU8(rec + k, r[k]);
    return hit;
}

void CarGroundPoint(const GuestRam& g, uint32_t car) {
    g.SetU32(car + 0x728, g.U32(car + 0x10c));
    uint8_t rec[64];
    std::memset(rec, 0, sizeof rec);
    const uint32_t x = g.U32(car + 0x720), y = g.U32(car + 0x728), z = FpuNeg(g.U32(car + 0x724));
    std::memcpy(rec + 0, &x, 4);
    std::memcpy(rec + 4, &y, 4);
    std::memcpy(rec + 8, &z, 4);
    uint32_t cell = g.U32(car + 0x72c);
    std::memcpy(rec + 12, &cell, 4);
    const uint32_t courseObject = g.U32(g.U32(car + 4) + 0xcbd8u);
    bool hit = Drop(g, courseObject, rec);
    if (!hit) {
        cell = g.U32(car + 0x5ac);
        std::memcpy(rec + 12, &cell, 4);
        hit = Drop(g, courseObject, rec);
    }
    if (hit) {
        uint32_t v;
        std::memcpy(&v, rec + 16, 4);
        g.SetU32(car + 0x728, v);
        std::memcpy(&v, rec + 12, 4);
        g.SetU32(car + 0x72c, v);
    } else {
        g.SetU32(car + 0x72c, 0u - g.U32(car + 0x72c));
    }
}

namespace {
// Virtual slot `offset` of `vtable`: target `fn` with a zero this-adjustment.
bool VIs(const GuestRam& g, uint32_t vtable, uint32_t offset, uint32_t fn) {
    return g.U32(vtable + offset + 4) == fn && g.S16(vtable + offset) == 0;
}

// 0x00349f80(car): 0x00464f38(car + 20); p[+1127] == 8 -> clutch p[+1168] = 1.
void CarApplyOutputs(const GuestRam& g, uint32_t car) {
    AiApplyOutputs(g, car + 20);
    if (g.U8(car + 0x56b) == 8) g.SetU32(car + 0x594, 0x3f800000u);
}
} // namespace

bool CarInputAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t drv = g.U32(car + 12);
    const uint32_t vt = g.U32(drv + 208);
    if (!VIs(g, vt, 40, 0x00426d50u)) return false;
    const bool player = g.U32(drv + 460) != 0;
    if (!InputControllerAccepts(g,drv)) return false;
    const uint32_t cond = g.U32(car + 4);
    const uint32_t cvt = g.U32(cond + 0x10140);
    // SinglePlayer: vf200 0x00349fc8 (empty), vf06 0x00358248 (0); time trial (DynamicsConductorFreeRun): vf200
    // 0x003f59a0 (lap input record), vf06 0x003f5518 (1, read by the AI parts through ai_driver ConductorVf06)
    const uint32_t v200 = VTargetAt(g, cvt, 200), v06 = VTargetAt(g, cvt, 0x30);
    if ((v200 != 0x00349fc8u && v200 != 0x003f59a0u) ||
        (v06 != 0x00358248u && v06 != 0x003f5518u && v06 != 0x003f5fa0u) ||
        (VTargetAt(g, cvt, 0x190) != 0x0035fcc8u && VTargetAt(g, cvt, 0x190) != 0x003f6938u))
        return false;
    if (v200 == 0x003f59a0u && g.U32(drv + 0x1cc) != 0) {   // the record target: RaceFreeRun::vf72(race, 0x100) +0x148
        const uint32_t race = g.U32(g.U32(cond) + 0x84);
        if (g.U32(race + 100) != 0x00680140u) return false;
    }
    const uint32_t rvt = g.U32(g.U32(g.U32(car) + 132) + 100);
    if (VTargetAt(g, rvt, 656) != 0x00389df0u || VTargetAt(g, rvt, 792) != 0x0038a3b0u) return false;
    if (g.U8(g.U32(car + 0x10) + 50) == 6) return false;   // 0x0035a540(car, 1) -> 0x0035a498 (not ported)
    // Request handler 0x003f19e0 (not ported): a pending second request slot of a kind 0 / 1 player car.
    if (player && g.U8(car + 0x56a) < 2 && g.U8(cond + 0xf8f8u + 4u * g.U8(car + 0x544)) != 0) return false;
    return true;
}

bool CarInput(const GuestRam& g, uint32_t car, uint32_t sp) {
    if (!CarInputAccepts(g, car)) return false;
    const uint32_t cond = g.U32(car + 4);
    const uint32_t p = car + 260;
    const uint32_t kindU = g.U8(car + 0x56a);
    const uint32_t out = sp - 128, req = sp - 96;   // records in the dead frame of 0x00349fd0
    // Request record (0x003557e8 + memset): request slots of this car (conductor +0xf910 / +0xf8f8 + 4 index).
    uint8_t rq[32] = {};
    const uint32_t slot = cond + 0xf910u + 4u * g.U8(car + 0x544);
    if (g.U8(slot) != 0) {
        for (uint32_t k = 0; k < 4; ++k) rq[16 + k] = g.U8(slot + k);
        g.SetU8(slot + 3, 0);
        g.SetU8(slot + 0, 0);
        g.SetU8(slot + 1, 0);
        g.SetU8(slot + 2, 0);
    }
    rq[3] = 4;
    if (kindU < 2) {
        const uint32_t slot2 = cond + 0xf8f8u + 4u * g.U8(car + 0x544);
        if (g.U8(slot2) != 0) {
            rq[20] = g.U8(slot2);
            rq[21] = g.U8(slot2 + 1);
            g.SetU8(slot2 + 1, 0);
            g.SetU8(slot2 + 0, 0);
        }
        rq[3] = 6;
    }
    for (uint32_t k = 0; k < 32; ++k) g.SetU8(req + k, rq[k]);
    // Controller vf40 0x00426d50 selects original stream playback or live input recording.
    const uint32_t drv = g.U32(car + 12);
    InputController(g,drv,out,req);
    if (g.U8(out + 16) != 0) CarRequestFlags(g, car, out + 16);
    // 0x0034a0f4: request handler 0x003f19e0 for kind 0 / 1 cars (out[20] from a replay stream; car_request.h)
    if (g.U8(car + 0x56a) < 2 && g.U8(out + 20) != 0 && !CarRequestHandler(g, car, g.U8(out + 20), g.U8(out + 21))) return false;
    // p[+1089] (car +0x545) == 0 -> conductor vf200: SinglePlayer 0x00349fc8 is empty; FreeRun 0x003f59a0(cond,
    // controller, out): when controller +0x1cc is set, the record goes into the lap stream of RaceFreeRun::vf72(race,
    // 0x100) (0x003ea8c8) via 0x00426c50 -> 0x00346138.
    if (g.U8(car + 0x545) == 0 && VTargetAt(g, g.U32(cond + 0x10140), 200) == 0x003f59a0u && g.U32(drv + 0x1cc) != 0) {
        const uint32_t race = g.U32(g.U32(cond) + 0x84);
        const bool alt = g.U32(race + 0xf054) != 0 || g.U32(g.U32(race + 0x6c) + 0xe0) != 0;
        const uint32_t target = race + (alt ? 0xe84cu : 0xe48cu);
        if (const uint32_t m = g.U32(target + 0x148)) InputRecord(g, m + 8, out);
    }
    const uint32_t spec = g.U32(car + 0x10);
    // Boost request (out[7]); the smoothing table is chosen by out[1] (reloaded in every path).
    if (g.U8(out + 7) != 0 && g.U8(p + 1127) == 0) {
        const uint32_t boost = g.U32(spec + 4308);
        if (FpuLt(0, boost) && FpuLt(0, g.U32(p + 1248))) {
            g.SetU8(p + 1252, 6);
            g.SetU32(p + 1256, FpuMul(g.U32(p + 1256), FpuAdd(boost, 0x3f800000u, nullptr), nullptr));
        }
    }
    const uint32_t mode = g.U8(out + 1);
    g.SetU8(car + 0x565, 1);
    const uint32_t table = 0x00622110u + 112u + 32u * (mode == 6 ? (g.U8(spec + 4307) != 0 ? 2u : 1u) : 0u);
    // Input smoothing (race vf656 0x00389df0 and vf792 0x0038a3b0 return 0).
    const uint32_t s3 = g.U8(table + 26);
    const int32_t s0 = g.U8(table + 27);
    const int32_t in = static_cast<int16_t>(g.U16(out + 4));
    const int32_t prev = static_cast<int16_t>(g.U16(car + 0x558)), prev2 = static_cast<int16_t>(g.U16(car + 0x55a));
    const int32_t s4 = in - prev, s5 = prev - prev2;
    g.SetU16(car + 0x558, static_cast<uint16_t>(in));
    g.SetU16(car + 0x55a, static_cast<uint16_t>(prev));
    if (s3 != 0) {
        int32_t v = in + s0 * s4;
        if (s3 >= 2) v += s0 * s0 * (s4 - s5);
        if (v < -4096) v = -4096;
        if (!(in + s0 * s4 + (s3 >= 2 ? s0 * s0 * (s4 - s5) : 0) < 4097)) v = 4096;
        g.SetU16(out + 4, static_cast<uint16_t>(v));
    }
    bool s6 = false;
    switch (static_cast<int8_t>(g.U8(car + 0x56a))) {
    case 0:
        CarPadButtons(g, p, out);
        if (g.U8(p + 1127) != 0) {
            AiCarControl(g, car, out);
            AiGearHint(g, car + 20);
            CarApplyOutputs(g, car);
            s6 = true;
        } else {
            AiDrive(g, car + 20);
            CarPlayerInput(g, car, out);
            AiGearHint(g, car + 20);
        }
        break;
    case 1:
        CarPadButtons(g, p, out);
        AiCarControl(g, car, out);
        CarApplyOutputs(g, car);
        s6 = true;
        break;
    case 2:
        AiCarControl(g, car, out);
        CarApplyOutputs(g, car);
        s6 = true;
        break;
    default:
        break;
    }
    const uint32_t spec2 = g.U32(car + 0x10);
    if (g.U8(spec2 + 50) == 4 && g.U8(car + 0x626) == 3) {
        g.SetU32(car + 0x58c, 0);
        g.SetU32(car + 0x590, 0);
        CarSetWheelInput(g, car, g.U32(car + 0x58c));
    }
    CarGroundPoint(g, car);
    if (s6) g.SetU32(car + 0x560, FpuMul(GeoClampScaled(g.U32(car + 0x56c)), 0x3f2aacd9u, nullptr));
    return true;
}

} // namespace gt4::game::physics
