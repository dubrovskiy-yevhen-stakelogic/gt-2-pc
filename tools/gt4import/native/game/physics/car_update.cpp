#include "game/physics/car_update.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/car_step.h"
#include "game/physics/contact.h"
#include "game/physics/controller_feedback.h"
#include "game/physics/engine_sound.h"
#include "game/physics/motion.h"
#include "game/physics/speed_update.h"
#include "game/physics/suspension.h"
#include "game/physics/tyre_sound.h"
#include "game/physics/wheel_ground.h"
#include "game/race/dynamics.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;

constexpr uint32_t kCarSize = 0x10a0, kSpecSize = 0x10e0;

uint32_t VirtualTarget(const GuestBytes& mem, uint32_t object, uint32_t vptr, uint32_t offset) {
    return mem.U32(mem.U32(object + vptr) + offset + 4);
}

unsigned WheelsNeeded(uint8_t layout) {
    return layout == 0 ? 4 : layout == 1 ? 2 : (layout == 2 || layout == 3) ? 3 : 0;
}
} // namespace

bool PhysCarUpdateAccepts(const GuestBytes& mem, uint32_t car) {
    const uint8_t* c = mem.At(car, kCarSize);
    const uint8_t* spec = mem.At(Ld(c, 0x10), kSpecSize);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const int n = entry[1], axles = entry[2];
    const uint8_t layout = entry[0];
    // 0x0036a758 anti-roll array, 0x0035d990 axle array (via 0x0035de20).
    if (axles > 4 || n > 4) return false;
    for (int i = 0; i < n; ++i) {
        if (entry[36 + i] != 127 && entry[44 + i] >= axles) return false;
        if (entry[44 + i] > 3 || entry[20 + i] > 3) return false;
    }
    // 0x0036b0c8 / 0x0036ba88 / 0x0035d350 wheel heights and depths.
    if (layout == 1 && n < 2) return false;
    if (static_cast<unsigned>(n) < WheelsNeeded(layout)) return false;
    // 0x00344040 spin-angle wrap loops: the original subtracts 2pi per step.
    {
        const uint32_t dt = Ld(c, 0x54c);
        for (int i = 0; i < n; ++i) {
            const uint8_t* w = c + 356 + 236 * i;
            uint32_t step = FpuMul(FpuMul(Ld(w, 32), Ld(spec, 716 + 4 * entry[20 + i]), nullptr), dt, nullptr);
            if (c[0x5c0] != 0) step = 0;
            uint32_t a = FpuAdd(Ld(w, 36), step, nullptr);
            if (FpuLt(a, 0)) a = FpuNeg(a);
            if (!FpuLt(a, 0x46c35000u)) return false;   // 25000 rad: at most ~4000 wrap steps
        }
    }
    // 0x00353ee8 virtual calls.
    {
        const uint32_t input = Ld(c, 12);
        if (VirtualTarget(mem, input, 208, 32) != 0x00426ce0u) return false;
        const uint32_t self = input + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(
                                          mem.U16(mem.U32(input + 208) + 32))));
        int16_t flags[2];
        if (!PhysInputFeedbackFlags(mem, self, flags)) return false;
        const bool disabled = static_cast<uint8_t>(c[0x56a] - 1) < 2 || c[0x56b] != 0;
        if (!disabled && c[0x569] == 3 && flags[1] != 0) {
            const uint32_t fn = VirtualTarget(mem, mem.U32(Ld(c, 0) + 132), 100, 792);
            if (fn != 0x0038a3b0u && fn != 0x003385c0u) return false;
        }
    }
    return !mem.missing();
}

bool PhysCarUpdate(const GuestBytes& mem, uint32_t car, Vu0Random& rnd) {
    if (!PhysCarUpdateAccepts(mem, car)) return false;
    uint8_t* c = mem.At(car, kCarSize);
    const uint8_t* spec = mem.At(Ld(c, 0x10), kSpecSize);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const GuestWords words = mem.Words();

    PhysContactNormals(c, spec, entry);                                                   // 0x0036a490
    {
        const WheelGroundGlobals gl{mem.At(0x00620cb0u, 0x164), mem.At(0x00620288u, 256),
                                    mem.At(0x00622268u + 32u * spec[4214], 32)};
        PhysWheelGround(c, spec, entry, gl);                                               // 0x0036a758
    }
    PhysSuspension(c, spec, entry, mem.At(0x0062076cu, 24), mem.U8(0x00620decu), words);   // 0x0036b0c8
    PhysGroundContact(c, spec, entry);                                                    // 0x0036ba88
    PhysRumble(c, entry, mem.At(CarRecord16(mem, car), 16));                              // 0x0036cee8
    PhysControllerFeedback(mem, car);                                                     // 0x00353ee8
    PhysTyreSound(mem, car);                                                              // 0x00367148
    PhysEngineSoundInputs(c, spec, mem.At(0x00843694u, 16), words);                       // 0x00350080
    PhysSoundIdle(c, entry, words);                                                       // 0x00366718
    PhysViewLag(c, mem.At(CarRecord48(mem, car), 48));                                    // 0x00345658
    PhysWheelMountOffsets(c, spec, entry);                                                // 0x00345a20
    DynEulerToRows(c + 0x110, c + 0x11c, c + 0x128, Ld(c, 0x66c), Ld(c, 0x670), Ld(c, 0x674));   // 0x0036c9f8
    PhysChassisAttitude(c, spec, entry);                                                  // 0x0035d350
    {
        const DistanceBlocks blocks{mem.At(0x00620320u, 36), mem.At(0x00620cd8u, 0xdc), mem.U32(0x00620b18u)};
        PhysSpeedUpdate(c, spec, entry, mem.At(0x006205c8u, 360), mem.U32(0x00620784u), mem.U32(0x00620788u),
                        blocks);                                                          // 0x0035de20
    }
    {
        const uint8_t sel = spec[51];
        PhysPoseHistory(c, spec, entry, mem.At(0x006205c8u + 120u * (sel < 3 ? sel : 0), 120),
                        mem.At(0x0062075cu, 8));                                          // 0x00344040
    }
    PhysSurfaceEffects(mem, car, rnd);                                                    // 0x003668f0
    {
        const uint8_t* g = mem.At(0x006202c8u, 32);
        uint8_t* rec = mem.At(CarRecord48(mem, car), 48);
        PhysViewSpring(c, rec, g, 0, mem.U8(0x006202b0u));                                // 0x0034a668
        PhysViewSpring(c, rec, g, 1, mem.U8(0x006202b5u));                                // 0x0034a788
    }
    return !mem.missing();
}

} // namespace gt4::game
