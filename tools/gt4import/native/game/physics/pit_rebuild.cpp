// Tyre model rebuild frame of the pit stop 0x0035c0b8 (CORE.GT4 US 1.01), transcribed from 0x0035c244..0x0035c37c and
// the callees 0x004441b8, 0x0035c6d8, 0x004468f8, 0x0034c968, 0x00444210. 0x003f3b68 and 0x00361570 reuse their ports
// (setup::RaceCarParams, carparams::PhysTyreSetup).
#include "game/physics/pit_rebuild.h"

#include "game/physics/carparams_init.h"
#include "game/race/race_carparams.h"

#include <cstdio>
#include <cstdlib>

namespace gt4::game::physics {

namespace {

constexpr uint32_t kFrame = 2000;          // addiu sp,sp,-2000
constexpr uint32_t kParamAt = 0x600;       // CarParameter (s6 = sp + 1536)
constexpr uint32_t kParamCopy = 0x178;     // 0x004441b8: 11 x 32 bytes + 24 bytes
constexpr uint32_t kTyreFrame = 96;        // 0x00361570: addiu sp,sp,-96; per-axle-slot counters at its sp + 0..5
constexpr uint64_t kNoKey = ~0ull;

// A byte the original has already written when it reads memory again (front install before the rear lookup).
struct Patch {
    uint32_t address = 0;
    uint8_t value = 0;
    bool set = false;
};

uint8_t Rd8(const GuestRam& g, uint32_t a, const Patch& p) { return p.set && a == p.address ? p.value : g.U8(a); }

// 0x0035c6d8
uint64_t TyreKey(const GuestRam& g, uint32_t cond, uint32_t idx, uint32_t axle, uint32_t compound, const Patch& p) {
    if (static_cast<int32_t>(idx) < 0) return kNoKey;
    if (!(static_cast<int32_t>(idx) < static_cast<int32_t>(g.U32(cond + 0xf8a0u)))) return kNoKey;
    if (static_cast<int32_t>(axle) < 0 || !(static_cast<int32_t>(axle) < 2)) return kNoKey;
    const uint32_t range = cond + 0xf928u + 4u * idx + 2u * axle;
    const int32_t lo = Rd8(g, range, p), hi = Rd8(g, range + 1, p);
    const int32_t c = static_cast<int32_t>(compound);
    if (c < lo || hi < c) return kNoKey;
    const uint32_t at = cond + 0xf940u + 8u * (5u * axle + 10u * idx + static_cast<uint32_t>(c - lo));
    uint64_t key = 0;
    for (uint32_t b = 0; b < 8; ++b) key |= static_cast<uint64_t>(Rd8(g, at + b, p)) << (8 * b);
    return key;
}

// 0x004468f8 jump table 0x006a6de0 (table id 1..31). Store-only cases: slot offset; table 31: byte +0x168 = 1.
enum class Case { None, Store, Flag, Unported };
Case InstallCase(uint64_t key, uint32_t* offset) {
    const uint32_t t = static_cast<uint32_t>(static_cast<int64_t>(key) >> 32);   // dsra32
    if (!(t - 1u < 31u)) return Case::None;
    switch (t) {
    case 1: *offset = 0x20; return Case::Store;
    case 6: *offset = 0x30; return Case::Store;
    case 8: *offset = 0x78; return Case::Store;
    case 9: *offset = 0x70; return Case::Store;
    case 12: *offset = 0x38; return Case::Store;
    case 13: *offset = 0xa8; return Case::Store;
    case 15: *offset = 0x88; return Case::Store;
    case 16: *offset = 0x90; return Case::Store;
    case 17: *offset = 0x98; return Case::Store;
    case 18: *offset = 0xa0; return Case::Store;
    case 19: *offset = 0xd8; return Case::Store;
    case 20: *offset = 0xd0; return Case::Store;
    case 21: *offset = 0xc0; return Case::Store;
    case 22: *offset = 0xb8; return Case::Store;
    case 23: *offset = 0xc8; return Case::Store;
    case 25: *offset = 0x60; return Case::Store;
    case 26: *offset = 0x68; return Case::Store;
    case 28: *offset = 0x108; return Case::Store;
    case 29: *offset = 0xf0; return Case::Store;
    case 30: *offset = 0x100; return Case::Store;
    case 31: return Case::Flag;
    default: return Case::Unported;   // 2 (0x444c08), 3 (0x444dd0), 4 (0x4450d8), 5 (0x4451a0), 7 (0x444ca0),
                                      // 10 (0x444b88), 11 (0x444a88 + 0x443240), 14 (0x444d38), 24 (0x444fe0),
                                      // 27 (0x445230)
    }
}

// 0x0034c968(cond)
int32_t RaceKind(const GuestRam& g, uint32_t cond) {
    const uint8_t v = g.U8(cond + 0xcbddu);
    return v == 255 ? 0 : v;
}

} // namespace

uint64_t PitTyreKey(const GuestRam& g, uint32_t cond, uint32_t idx, uint32_t axle, uint32_t compound) {
    return TyreKey(g, cond, idx, axle, compound, Patch{});
}

bool PitInstallPartAccepts(uint64_t key) {
    uint32_t offset = 0;
    return InstallCase(key, &offset) != Case::Unported;
}

void PitInstallPart(const GuestRam& g, uint32_t param, uint64_t key) {
    uint32_t offset = 0;
    switch (InstallCase(key, &offset)) {
    case Case::Store:
        g.SetU32(param + offset, static_cast<uint32_t>(key));
        g.SetU32(param + offset + 4, static_cast<uint32_t>(key >> 32));
        break;
    case Case::Flag:
        g.SetU8(param + 0x168, 1);
        break;
    case Case::None:
    case Case::Unported:
        break;
    }
}

bool GuestPitRebuild::Accepts(uint32_t car) const {
    const GuestRam& g = g_;
    if (!setup::RaceCarParamsAccepts(g)) return false;
    const uint32_t cond = g.U32(car + 4);
    const uint32_t idx = g.U8(car + 0x544);
    Patch p;
    const uint8_t front = g.U8(car + 0x752);
    if (front != 255) {
        const uint64_t key = TyreKey(g, cond, idx, 0, front, p);
        if (key != kNoKey) {
            if (!PitInstallPartAccepts(key)) return false;
            p = Patch{cond + 0xfb20u + 2u * idx, front, true};   // the only front write the rear lookup can read
        }
    }
    const uint8_t rear = g.U8(car + 0x753);
    if (rear != 255) {
        const uint64_t key = TyreKey(g, cond, idx, 1, rear, p);
        if (key != kNoKey && !PitInstallPartAccepts(key)) return false;
    }
    return true;
}

void GuestPitRebuild::Run(uint32_t car, uint32_t axles) const {
    const GuestRam& g = g_;
    const uint32_t sp = sp_ - kFrame, cprm = sp, param = sp + kParamAt;
    const uint32_t cond = g.U32(car + 4);
    const uint32_t idx = g.U8(car + 0x544);
    const uint32_t spec = g.U32(car + 0x10);
    static const bool log = std::getenv("GT4_PIT_LOG") != nullptr;   // DEV diagnostic: one line per rebuild frame
    if (log)
        std::printf("pit rebuild: car %08x idx %u axles %u compounds %u / %u\n", car, idx, axles, g.U8(car + 0x752),
                    g.U8(car + 0x753));
    // 0x004441b8(param, garage car entry + 0x20)
    const uint32_t entry = g.U32(g.U32(g.U32(g.U32(car) + 0x60) + 8) + 4u * idx) + 0x20u;
    for (uint32_t b = 0; b < kParamCopy; ++b) g.SetU8(param + b, g.U8(entry + b));
    for (uint32_t axle = 0; axle < 2; ++axle) {
        const uint8_t compound = g.U8(car + 0x752 + axle);
        if (compound == 255) continue;
        const uint64_t key = TyreKey(g, cond, idx, axle, compound, Patch{});
        if (key == kNoKey) continue;
        PitInstallPart(g, param, key);
        g.SetU8(cond + 0xda20u + 8u * idx + axle, compound);
        g.SetU8(cond + 0xfb20u + 2u * idx + axle, compound);
    }
    // 0x003f3b68(sp, param, 0, 0x0034c968(cond), 0, 0x0069f6c0)
    setup::RaceCarParams(g, cprm, param, RaceKind(g, cond), sp);
    // 0x00361570(spec, sp, axles, 0): its stack counters (memset 6, then +1 per wheel byte for v and v + 3) are left
    // at its frame like in the original; the records go through the shared port.
    {
        const uint32_t counts = sp - kTyreFrame;
        uint8_t n[6] = {};
        for (uint32_t i = 0; i < 24; ++i) {
            uint32_t v = g.U8(cprm + 0x1f0 + i);
            if (v >= 3) v = 0;
            ++n[v];
            ++n[v + 3];
        }
        for (uint32_t k = 0; k < 6; ++k) g.SetU8(counts + k, n[k]);
    }
    carparams::PhysTyreSetup(carparams::Guest{g.ram}, spec, cprm, static_cast<int32_t>(axles));
    // 0x00444210(param, 2): flag bit 0 clear, nothing to free.
}

} // namespace gt4::game::physics
