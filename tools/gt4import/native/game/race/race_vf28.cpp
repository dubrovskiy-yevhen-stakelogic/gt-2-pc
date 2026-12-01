#include "game/race/race_vf28.h"

#include <cstring>
#include <vector>

#include "ee/fpu.h"
#include "game/physics/ai_driver.h"
#include "game/physics/ai_line_build.h"
#include "game/physics/car_step.h"
#include "game/physics/carsetup.h"
#include "game/physics/dynamics_step.h"
#include "game/physics/step_misc.h"
#include "game/race/car_setup_host.h"
#include "game/race/race_carparams.h"
#include "game/race/race_setup.h"
#include "game/race/race_vf27.h"

namespace gt4::game::setup {

namespace {

using gt4::game::physics::CondVirtualIs;

uint32_t Car(uint32_t cond, uint32_t i) { return cond + i * 0x10a0u + 0x6698u; }   // 0x0034c190
int32_t Count(const GuestRam& g, uint32_t cond) { return static_cast<int32_t>(g.U32(cond + 0xf8a0u)); }

bool Run(const GuestRam& g, uint32_t cond, uint32_t a1, uint32_t sp, const VolReader& read, HeapJournal* journal,
         std::string* why) {
    const auto no = [&](const char* w) { if (why) *why = w; return false; };
    const uint32_t f = sp - 1712;   // the original's frame
    const uint32_t shell = g.U32(cond);
    const uint32_t a = a1 & 0xffu;
    g.SetU8(cond + 0xcbdc, static_cast<uint8_t>(a));
    g.SetU32(cond + 0xcbd8, g.U32(shell + 128));
    if (a == 1) g.SetU8(cond + 0xcbdc, 0);
    else if (a == 3) g.SetU8(cond + 0xcbdc, 2);
    if (!SetupDriveFlagsAccepts(g, cond)) return no("0x0034c7e0 refused");
    SetupDriveFlags(g, cond);
    if (g.U8(cond + 0xcbe6) != 0) {
        const uint32_t v = DriveTable(g, cond, CondDriveKind(g, cond), 0);   // 0x00466b90(cond, 0x0034c968, 0)
        const int32_t t = -10 * static_cast<int32_t>(g.U8(v + 35));
        g.SetU16(cond + 0xf884, static_cast<uint16_t>(t));
        g.SetU8(cond + 0xf886, g.U8(v + 36));
        g.SetU8(cond + 0xf887, g.U8(v + 37));
        if (t == 0) g.SetU16(cond + 0xf884, static_cast<uint16_t>(-400));
        if (g.U8(cond + 0xf886) == 0) g.SetU8(cond + 0xf886, 80);
        if (g.U8(cond + 0xf887) == 0) g.SetU8(cond + 0xf887, 20);
        const uint32_t n = g.U8(cond + 0xf858) + 1u;
        for (uint32_t k = 0; k < n; ++k)
            if (g.S16(cond + 0xf878 + 2 * k) != 0 || g.S16(cond + 0xf86c + 2 * k) != 0 || g.U8(cond + 0xf866 + k) != 0)
                g.SetU8(cond + 0xf886, 0);
        // vf06: SinglePlayer 0x00358248 returns 0; FreeRun 0x003f5518 returns 1 -> +0xf886 = 0
        if (CondVirtualIs(g, cond, 0x30, 0x003f5518u) || CondVirtualIs(g, cond, 0x30, 0x003f5fa0u))
            g.SetU8(cond + 0xf886, 0);
        else if (!CondVirtualIs(g, cond, 0x30, 0x00358248u)) return no("conductor vtable +0x30");
    }
    g.SetU8(cond + 0xcbe4, 0);
    g.SetU8(cond + 0xcbe3, 0);
    g.SetU16(cond + 0xcbf4, 0);
    g.SetU32(cond + 0xcd7c, cond);   // 0x00414658
    if (!physics::AiLineBuild(g, cond + 0xda50, g.U32(cond + 0xcbd8))) return no("0x0046b0a8 refused");
    ClearLine5Flags(g, cond + 0xda50);
    CourseLayoutFlags(g, cond);
    ResetStartGlobals(g);
    // vf26: DynamicsConductor 0x0034ca20 or DynamicsConductorFreeRun 0x003f5530 (CondRaceSettings handles both)
    if ((!CondVirtualIs(g, cond, 0xd0, 0x0034ca20u) && !CondVirtualIs(g, cond, 0xd0, 0x003f5530u)) ||
        !CondRaceSettingsAccepts(g, cond)) return no("vf26 refused");
    CondRaceSettings(g, cond);
    for (int32_t i = 0; i < Count(g, cond); ++i) {
        const uint32_t iu = static_cast<uint32_t>(i);
        const uint32_t info = g.U32(g.U32(g.U32(shell + 96) + 8) + 4 * iu);
        const uint32_t car = Car(cond, iu);
        g.SetU32(cond + 0xf910 + 4 * iu, 0);
        g.SetU32(cond + 0xf8f8 + 4 * iu, 0);
        CarEntryInit(g, car, cond, shell, cond + 152 + 4352 * iu);
        if (!CondEntrySlotAccepts(g, cond)) return no("vf29 refused");
        CondEntrySlot(g, cond, iu, f + 76, f + 68, f + 64, f + 72);
        if (!RaceCarParamsAccepts(g)) return no("0x003f3b68 refused");
        RaceCarParams(g, f + 80, info + 32, static_cast<int32_t>(CondDriveKind(g, cond)), f);
        const uint32_t course = g.U32(shell + 128), slotIndex = g.U32(info + 13380);
        const uint32_t slot = CourseGridSlot(g, course, slotIndex);   // 0x003952c0: 128-bit record
        g.SetU32(f + 32, g.U32(slot));
        g.SetU32(f + 40, g.U32(slot + 4));
        g.SetU32(f + 36, gt4::ee::FpuNeg(g.U32(slot + 8)));
        g.SetU32(f + 56, CourseGridYaw(g, course, slotIndex));
        g.SetU32(f + 1616, 0);
        g.SetU32(f + 1620, 0);
        g.SetU32(f + 1624, 0);
        if (!CondStartSlotAccepts(g, cond)) return no("vf30 refused");
        CondStartSlot(g, cond, iu, f + 1616, f + 1620, f + 1624);
        g.SetU32(f + 0, g.U32(f + 1620));
        g.SetU32(f + 8, g.U32(f + 1624));
        g.SetU32(f + 16, info + 13416);
        gt4::game::carparams::RaceCarArgs args;
        args.dyn = car;
        args.cprm = f + 80;
        args.a2 = 0xffffffffu;
        args.mode = g.U32(f + 64);
        args.t0 = g.U32(f + 68);
        args.t1 = g.U32(f + 72);
        args.index = iu;
        args.start = g.U32(f + 1616);
        args.pose[0] = g.U32(f + 32);
        args.pose[1] = g.U32(f + 36);
        args.pose[2] = g.U32(f + 40);
        args.pose[3] = g.U32(f + 56);
        args.sp = f;
        {
            std::string w;
            if (!NativeCarSetupAccepts(g, args, &w)) {
                if (why) *why = "0x00363b10 refused: " + w;
                return false;
            }
        }
        NativeRaceHost host(g);
        gt4::game::carparams::RaceCarSetup(gt4::game::carparams::Guest{g.ram}, args, host);
        if (!host.error.empty()) {
            if (why) *why = "0x00363b10 host: " + host.error;
            return false;
        }
        g.SetU32(cond + 0xcbfc + 4 * iu, 0);
        if (g.U32(f + 1624) == 0)
            g.SetU32(cond + 0xcbfc + 4 * iu, static_cast<uint32_t>(static_cast<int32_t>(g.S16(cond + 0xf878 + 2 * iu)) * 60));
        CarTyreSettle(g, car);
        const uint32_t prm = g.U32(car + 16);
        g.SetU8(prm + 4305, 0);
        if (!SpecRowPresent(g, info + 32)) return no("0x004462a0 refused");
        if (SpecByte34(g, info + 32) != 0) g.SetU8(prm + 4305, 1);
        else if (g.U8(prm + 50) == 2) g.SetU8(prm + 4305, 1);
        CarSpecColumns(g, info + 32, car + 2464);
        CarClearTimers(g, car);
        physics::PhysStepSnapshot(g, car);   // 0x00343ed0
        {   // 0x00344040
            uint8_t* c = g.At(car);
            const uint8_t* spec = g.At(g.U32(car + 0x10));
            const uint8_t* entry = g.At(0x00620478u + 84u * spec[0x30]);
            const uint8_t sel = spec[51];
            if (!PhysPoseHistory(c, spec, entry, g.At(0x006205c8u + 120u * (sel < 3 ? sel : 0)), g.At(0x0062075cu)))
                return no("0x00344040 spin wrap");
        }
    }
    if (!AiSkillAllAccepts(g, cond)) return no("0x003f1e60 refused");
    AiSkillAll(g, cond);
    // vf27 0x003477c8: 0x0034cd60, then the start-signal flags and 0x00353570.
    // DynamicsConductorFreeRun::vf27 0x003f5580: 0x0034cd60, 0x00353570, then (setup mode 0) the best-lap page of
    // RaceFreeRun::vf72(race, 0x100) (stream manager +0x144, 0x00346a28) gets lap time 359999999 when it has none,
    // and with two cars car 1 (the ghost) goes to 0x00345520.
    const bool freeRun = CondVirtualIs(g, cond, 0xd8, 0x003f5580u);
    const bool license = g.U32(cond + 0x10140u) == 0x00685a40u && CondVirtualIs(g, cond, 0xd8, 0x0034cd60u);
    if (!freeRun && !license && !CondVirtualIs(g, cond, 0xd8, 0x003477c8u)) return no("conductor vtable +0xd8");
    if (!CarFiles(g, cond, read, journal)) return no("0x0035c4d8 refused");
    if (!CondVf27TailAccepts(g, cond)) return no("vf27 tail refused");
    CondVf27Tail(g, cond);
    if (freeRun) {
        if (g.U8(cond + 0xcbdc) == 0) {
            const uint32_t race = g.U32(shell + 0x84);
            if (g.U32(race + 100) != 0x00680140u) return no("FreeRun vf27: race is not RaceFreeRun");
            const bool alt = g.U32(race + 0xf054) != 0 || g.U32(shell + 0xe0) != 0;
            const uint32_t mgr = g.U32(race + (alt ? 0xe84cu : 0xe48cu) + 0x144);
            const uint32_t page = g.U32(mgr + 4) != 0 ? g.U32(mgr + 0x60) : 0u;
            if (page == 0) return no("FreeRun vf27: best-lap page missing");
            if (g.U32(page + 0x10) == 0) g.SetU32(page + 0x10, 359999999u);
        }
        if (Count(g, cond) == 2) (void)physics::CarStateRetire(g, Car(cond, 1));   // 0x00345520
    } else if (!license && g.U8(cond + 0xf886) != 0 && g.S16(cond + 0xf884) < 0 && g.U8(cond + 0xf887) != 0) {
        g.SetU8(cond + 0xcbe4, 1);
    }
    if (!license) // 0x00353570 belongs to the SP/FreeRun overrides, not the base vf27 used by License.
        for (uint32_t k = 0; k < 4; ++k)
            if (g.U8(cond + 0xf830 + k) == 0) g.SetU8(cond + 0xf830 + k, 20);
    for (int32_t i = 0; i < Count(g, cond); ++i) {
        const uint32_t car = Car(cond, static_cast<uint32_t>(i));
        if (!ControllersReset(g, car, 0)) return no("0x003f71a0 refused");
    }
    return true;
}

} // namespace

bool CondVf28(const GuestRam& g, uint32_t cond, uint32_t a1, uint32_t sp, const VolReader& read, HeapJournal* journal,
              std::string* why) {
    std::vector<uint8_t> ram(g.ram, g.ram + 0x02000000u), spr(g.spr, g.spr + 0x4000u);
    GuestRam copy;
    copy.ram = ram.data();
    copy.spr = spr.data();
    HeapJournal j;
    if (!Run(copy, cond, a1, sp, read, &j, why)) return false;
    std::memcpy(g.ram, ram.data(), ram.size());
    std::memcpy(g.spr, spr.data(), spr.size());
    if (journal) journal->insert(journal->end(), j.begin(), j.end());
    return true;
}

} // namespace gt4::game::setup
