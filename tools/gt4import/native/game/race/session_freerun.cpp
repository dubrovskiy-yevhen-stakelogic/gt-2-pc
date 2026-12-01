#include "game/race/session_freerun.h"

#include <stdexcept>

#include "ee/fpu.h"
#include "game/physics/ai_driver.h"
#include "game/physics/player_input.h"
#include "game/race/race_vf27.h"
#include "game/race/replay_helpers.h"
#include "game/race/session_finish.h"

namespace gt4::game::race {

namespace {
constexpr uint32_t kTimeCap = 359999999u;
constexpr uint32_t kOptionsPtr = 0x00622f4cu;
constexpr uint32_t kCarSize = 0x10a0u;          // 0x003f8540 / 0x003f85f0: 0x214 doublewords
constexpr uint32_t kSolverSave = 0x228u;        // 0x0045d0d8
constexpr uint32_t kSolverBlocks = 0xda6cu;     // conductor +0xda6c: {+0 conductor, +4 count, +8 a2, blocks +12}

physics::GuestRam Phys(const GuestRam& ram) {
    physics::GuestRam g;
    g.ram = ram.base;
    return g;
}

// 0x00346a28(manager): the selected page (+0x60) while the manager has a buffer (+4), else 0.
uint32_t ManagerPage(const GuestRam& ram, uint32_t manager) { return ram.U32(manager + 4) != 0 ? ram.U32(manager + 0x60) : 0u; }

// 0x00396800(pack) = pack +0xdc (runway); the solver block's course object at +0x488 holds the pack at +4.
uint32_t BlockRunway(const GuestRam& ram, uint32_t block) { return ram.U32(ram.U32(ram.U32(block + 0x488) + 4) + 0xdc); }

// 0x0045cdc8(block, out): {+0 0, +4 0x228, 8 outline points of 0x44 bytes}; the point's runway pointer (+0x34 in the
// block, +0x2c in the copy) is stored as an index: (p - runway +0x84) >> 4 (sra).
void SolverSave(const GuestRam& ram, uint32_t block, uint32_t out) {
    ram.W32(out + 4, kSolverSave);
    ram.W32(out + 0, 0);
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t src = block + 8 + 0x44 * k, dst = out + 8 + 0x44 * k;
        for (uint32_t w = 0; w < 0x44; w += 4) ram.W32(dst + w, ram.U32(src + w));
        const uint32_t base = ram.U32(BlockRunway(ram, block) + 0x84);
        ram.W32(dst + 0x2c, static_cast<uint32_t>(static_cast<int32_t>(ram.U32(dst + 0x2c) - base) >> 4));
    }
}

// 0x0045cf18(block, in): only for a record of kind 0 (+0); the first 16 bytes of every point (+8..+0x17) keep their
// values, the runway pointer is rebuilt from the index.
void SolverRestore(const GuestRam& ram, uint32_t block, uint32_t in) {
    if (ram.U32(in) != 0) return;
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t pt = block + 0x44 * k, src = in + 8 + 0x44 * k, dst = block + 8 + 0x44 * k;
        uint32_t keep[4];
        for (uint32_t w = 0; w < 4; ++w) keep[w] = ram.U32(pt + 8 + 4 * w);
        for (uint32_t w = 0; w < 0x44; w += 4) ram.W32(dst + w, ram.U32(src + w));
        const uint32_t base = ram.U32(BlockRunway(ram, block) + 0x84);
        ram.W32(pt + 0x34, base + ram.U32(src + 0x2c) * 16u);
        for (uint32_t w = 0; w < 4; ++w) ram.W32(pt + 8 + 4 * w, keep[w]);
    }
}

// 0x003455f0(car): yaw / pitch history slot of the car (conductor +0xcab8 + 0x30 * index).
void HistoryReset(const GuestRam& ram, uint32_t car) {
    ram.W32(car + 0x700, 0);
    ram.W32(car + 0x704, 0);
    const uint32_t h = ram.U32(car + 4) + ram.U8(car + 0x544) * 0x30u + 0xcab8u;
    ram.W32(h + 0x00, ram.U32(car + 0x674));
    ram.W32(h + 0x08, 0);
    ram.W32(h + 0x04, 0);
    ram.W32(h + 0x2c, 0);
    ram.W32(h + 0x0c, ram.U32(car + 0x66c));
    for (uint32_t o = 0x10; o <= 0x28; o += 4) ram.W32(h + o, 0);
}

void ClearCourseOut(const GuestRam& ram, uint32_t car) {   // 0x00363528
    ram.W8(car + 0x5ba, 0);
    ram.W8(car + 0x5b7, 0);
}

// 0x0035e740(conductor, entry, lapTime): time difference to the session best lap (race +0x968).
void LapTimeDiff(const GuestRam& ram, uint32_t cond, int32_t entry, int32_t lapTime, SessionExternals& ext) {
    if (ram.U8(cond + 0xcbdc) != 0 || ram.U8(ConductorEntry(cond, entry) + 0x5b7) != 0) return;
    const uint32_t race = ram.U32(cond);
    const uint32_t best = ram.U32(race + 0x968);
    if (best != kTimeCap) PushTimeDiff(ram, race, entry, lapTime - static_cast<int32_t>(best), ext);
}

// The race object of the organisation (+0x84) must be a RaceFreeRun for the vf72 calls.
bool FreeRunRace(const GuestRam& ram, uint32_t race, FreeRunExternals& ext) {
    if (ram.U32(race + 100) == kVtRaceFreeRun) return true;
    ext.Unsupported("FreeRun handler: race +100 is not RaceFreeRun (vf72 0x003ea970)");
    return false;
}
} // namespace

uint32_t FreeRunInput(const GuestRam& ram, uint32_t race, uint32_t which) {
    if (ram.U32(race + 100) != kVtRaceFreeRun) return 0;
    const bool alt = ram.U32(race + 0xf054) != 0 || ram.U32(ram.U32(race + 0x6c) + 0xe0) != 0;
    if (which == 0x100) return race + (alt ? 0xe84cu : 0xe48cu);   // 0x003ea8c8
    if (which == 1) return race + (alt ? 0xea2cu : 0xe66cu);       // 0x003ea908
    return 0;
}

void GhostSnapshot(const GuestRam& ram, uint32_t cond, uint32_t rec, uint32_t index) {
    const uint32_t car = ConductorEntry(cond, static_cast<int32_t>(index));
    for (uint32_t w = 0; w < kCarSize; w += 4) ram.W32(rec + 0x54 + w, ram.U32(car + w));   // 0x003f8540
    for (uint32_t w = 0; w < 0x400; w += 4) ram.W32(rec + 0x10f4 + w, 0);
    const uint32_t block = cond + index * 0x4f0u + 0xda78u;
    static_assert(kSolverSave < 0x401u, "0x0035ab08 saves the solver block only when 0x0045d0d8 fits the 1 KiB area");
    SolverSave(ram, block, rec + 0x10f4);
}

void GhostRestore(const GuestRam& ram, uint32_t cond, uint32_t index, uint32_t rec) {
    const uint32_t car = ConductorEntry(cond, static_cast<int32_t>(index));
    const uint8_t noEvents = ram.U8(car + 0x545), slot = ram.U8(car + 0x544);
    // 0x003f85f0: the first five words of the entry survive the copy; 0x00463930(car +0x14, conductor, car)
    uint32_t head[5];
    for (uint32_t k = 0; k < 5; ++k) head[k] = ram.U32(car + 4 * k);
    for (uint32_t w = 0; w < kCarSize; w += 4) ram.W32(car + w, ram.U32(rec + 0x54 + w));
    for (uint32_t k = 0; k < 5; ++k) ram.W32(car + 4 * k, head[k]);
    {
        const uint32_t c = ram.U32(car + 4);
        ram.W32(car + 0x14 + 0xe8, car);
        ram.W32(car + 0x14 + 0xec, c + 0xda50u);
        ram.W32(car + 0x14 + 0xe4, c);
    }
    ram.W8(car + 0x545, noEvents);
    ram.W8(car + 0x544, slot);
    HistoryReset(ram, car);
    ram.W32(car + 0x718, (ram.U32(cond + 0xf898) + (50u - ram.U8(rec + 2))) / 3u);   // 0x003584a0 (divu)
    setup::SolverBlockReset(Phys(ram), cond + kSolverBlocks, index);
    uint32_t sum = 0;
    for (uint32_t k = 0; k < 0x400; ++k) sum += ram.U8(rec + 0x10f4 + k);
    if (sum != 0) SolverRestore(ram, cond + kSolverBlocks + index * 0x4f0u + 12, rec + 0x10f4);
}

void GhostRecordStart(const GuestRam& ram, uint32_t frac, uint32_t ctrl, uint32_t car, uint32_t rest) {
    const uint32_t rec = ManagerPage(ram, ram.U32(ctrl + 0x148));
    const uint32_t cond = ram.U32(car + 4);
    GhostSnapshot(ram, cond, rec, ram.U8(car + 0x544));
    ram.W32(rec + 0xc, frac);
    ram.W8(rec + 2, static_cast<uint8_t>(rest));
    ram.W8(rec + 3, static_cast<uint8_t>((ram.U32(cond + 0xf898) + 50u) % 3u));   // 0x00358468 (divu)
    if (const uint32_t m = ram.U32(ctrl + 0x148)) ResetReplayManager(ram, m);   // 0x00426c10 -> 0x00346b70
}

bool GhostStart(const GuestRam& ram, uint32_t frac, uint32_t ctrl, uint32_t car, int32_t lap, FreeRunExternals& ext) {
    if (ram.U32(ctrl + 0x1d0) != 0) return true;
    const uint32_t manager = ctrl + 0xd4;
    const uint32_t rec = ManagerPage(ram, manager);
    const uint32_t cond = ram.U32(car + 4);
    GhostRestore(ram, cond, ram.U8(car + 0x544), rec);
    ram.W16(car + 0x5b0, static_cast<uint16_t>(lap + 1));
    ResetReplayManager(ram, manager);
    const uint32_t f = ee::FpuSub(frac, ram.U32(rec + 0xc), nullptr);
    if (ee::FpuLt(f, 0)) {
        if (ram.U32(ram.U32(cond) + 0xe0) == 0 && ram.U8(car + 0x544) == 1 && !ext.GhostCatchUpStep(cond)) return false;
        ram.W32(car + 0x554, ee::FpuAdd(f, 0x3f800000u, nullptr));
    } else {
        ram.W32(car + 0x554, f);
    }
    return true;
}

bool FreeRunFirstCrossing(const GuestRam& ram, uint32_t cond, int32_t entry, int32_t time, int32_t rest, uint32_t frac,
                          FreeRunExternals& ext) {
    const uint32_t car = ConductorEntry(cond, entry);
    const uint32_t org = ram.U32(cond);
    if (entry == 0) {
        const uint32_t race = ram.U32(org + 0x84);
        if (!FreeRunRace(ram, race, ext)) return false;
        if (ram.U8(car + 0x56b) == 1) {
            ext.CarStartLine(car);          // 0x00345228
            ram.W16(car + 0x694, 0);        // 0x003f37b8
            PushTyped(ram, org, 4, 0, 0, ext);
        }
        if (ram.U32(org + 0xe0) == 0 && ram.S32(cond + 0xf8a0) == 2 &&
            !GhostStart(ram, frac, FreeRunInput(ram, race, 1), ConductorEntry(cond, 1), 0, ext))
            return false;
        if (ram.U8(cond + 0xcbdc) == 0)
            GhostRecordStart(ram, frac, FreeRunInput(ram, race, 0x100), car, static_cast<uint32_t>(rest));
    }
    if (ram.U8(car + 0x545) != 0 || ram.U32(org + 0xe4) != 0) ext.CarStateRetire(car);   // 0x00345520
    ClearCourseOut(ram, car);
    ram.W32(car + 0x718, static_cast<uint32_t>(time));
    return true;
}

bool FreeRunLap(const GuestRam& ram, uint32_t cond, int32_t entry, int32_t lap, int32_t sum, int32_t time, int32_t delta,
                int32_t rest, uint32_t frac, FreeRunExternals& ext) {
    (void)sum;   // a3, passed on to 0x0035e550, which does not read it
    const uint32_t car = ConductorEntry(cond, entry);
    LapTimeDiff(ram, cond, entry, delta, ext);
    LapEvent(ram, cond, entry, lap, static_cast<uint32_t>(delta), ram.U8(car + 0x5b7), ext);   // 0x0035e550
    const uint32_t org = ram.U32(cond);
    if (entry == 0) {
        const uint32_t race = ram.U32(org + 0x84);
        if (!FreeRunRace(ram, race, ext)) return false;
        const uint32_t ctrl = FreeRunInput(ram, race, 0x100);
        if (ram.U8(cond + 0xcbdc) == 0) {
            const uint32_t m = ram.U32(ctrl + 0x148);
            const uint32_t closed = m != 0 ? ram.U32(m + 0x40) : 0u;                      // 0x00426c38
            if (m != 0) physics::InputRecordClose(Phys(ram), m + 8);                       // 0x00426c78 -> 0x00346498
            if (closed == 0) {
                ram.W32(ManagerPage(ram, ram.U32(ctrl + 0x148)) + 0x10, static_cast<uint32_t>(delta));
                const uint32_t best = ManagerPage(ram, ram.U32(ctrl + 0x144));
                const bool faster = ram.U8(car + 0x5b7) == 0 && static_cast<uint32_t>(delta) < ram.U32(best + 0x10);
                if (faster) {
                    // 0x00426ca0 -> 0x00346a90: the lap's page becomes the best page (64 KiB)
                    const uint32_t a = ram.U32(ctrl + 0x144), b = ram.U32(ctrl + 0x148);
                    if (a != 0 && b != 0 && ram.U32(ctrl + 0x1c8) == 0 && ram.U32(a + 4) != 0 && ram.U32(b + 4) != 0) {
                        const uint32_t dst = ram.U32(a + 0x60), src = ram.U32(b + 0x60);
                        for (uint32_t w = 0; w < 0x10000u; w += 4) ram.W32(dst + w, ram.U32(src + w));
                    }
                    ram.W32(org + 0x98, 1);
                    const uint32_t c1 = FreeRunInput(ram, race, 1);
                    bool newer = true;
                    if (ram.U32(c1 + 0x1d0) == 0)
                        newer = static_cast<uint32_t>(delta) < ram.U32(ManagerPage(ram, c1 + 0xd4) + 0x10);
                    if (newer) {
                        ram.W32(org + 0x94, 1);
                        // 0x003c08c0(org, 1, 1) (replay_transition PrepareReplay, row replay_transition): with save
                        // = 1 it acts only in a live race with the option word +0x39d7c set: entry 1 becomes a copy
                        // of entry 0 (0x003b5070 with the model clone), page 0 of input slot 1 = page 2, the ghost
                        // controller's +0x1d0 = 0, entry 1 rebound to car 1 (0x003b6ae8, 0x003bba30, +0x343c, stream
                        // rewind)
                        try {
                            PrepareReplay(ram, org, 1, 1, ext.Replay());
                        } catch (const std::exception& e) {
                            ext.Unsupported(e.what());
                            return false;
                        }
                        if (ram.U32(ram.U32(kOptionsPtr) + 0x39d7c) != 0) {
                            // car 1 takes car 0's parameter object; conductor +0x10028 = +0x10024
                            ram.W32(ConductorEntry(cond, 1) + 0x10, ram.U32(ConductorEntry(cond, 0) + 0x10));
                            ram.W32(cond + 0x10028, ram.U32(cond + 0x10024));
                        }
                    }
                }
            }
        }
        if (ram.U32(org + 0xe0) == 0 && ram.S32(cond + 0xf8a0) == 2 &&
            !GhostStart(ram, frac, FreeRunInput(ram, race, 1), ConductorEntry(cond, 1), lap, ext))
            return false;
        if (ram.U8(cond + 0xcbdc) == 0)
            GhostRecordStart(ram, frac, FreeRunInput(ram, race, 0x100), car, static_cast<uint32_t>(rest));
    }
    if (ram.U8(car + 0x545) != 0 || ram.U32(org + 0xe4) != 0) ext.CarStateRetire(car);   // 0x00345520
    const uint32_t race = ram.U32(org + 0x84);
    if (ram.U32(race + 0xd54) != 0) {
        // 0x003454a8 and race vf (+0xb0)(-1): exit pending; not ported
        ext.Unsupported("0x003f5b80: race +0xd54 set (finish + race vf 0xb0)");
        return false;
    }
    ClearCourseOut(ram, car);
    ram.W32(car + 0x718, static_cast<uint32_t>(time));
    return true;
}

void FreeRunStartTrigger(const GuestRam& ram, uint32_t cond, FreeRunExternals& ext) {
    const uint32_t car = ConductorEntry(cond, 0);
    const int16_t n = ram.S16(car + 0x694);   // 0x003f37c0
    if (n <= 0) return;
    ram.W16(car + 0x694, static_cast<uint16_t>(n - 1));
    if (n != 1) return;
    ext.CarStartLine(car);
    PushTyped(ram, ram.U32(cond), 4, 0, 0, ext);
}

} // namespace gt4::game::race
