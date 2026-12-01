#pragma once
// Tyre model rebuild frame of the pit stop step 0x0035c0b8 (CORE.GT4 US 1.01, SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): timer 646 -> 645 with a new compound requested in car +0x752 (front) /
// +0x753 (rear) (254 = keep, 255 = none, else the tyre category). Original sequence (0x0035c244..0x0035c37c):
//   0x004441b8(param, garage car entry + 0x20)    copy 0x178 bytes into the CarParameter at sp + 0x600
//   0x0035c6d8(cond, idx, axle, compound)         tyre part key of the axle / compound, -1 = none
//   0x004468f8(param, key)                        install the key into the part slot of its table
//   cond +0xda20 + 8 idx (+axle), +0xfb20 + 2 idx (+axle) = compound (only when installed)
//   0x003f3b68(sp, param, 0, 0x0034c968(cond), 0, 0x0069f6c0)   car parameter block at sp + 0
//   0x00361570(car +0x10 spec, sp, axles, 0)     per-wheel tyre records of the changed axles
//   0x00444210(param, 2)                          destructor, flag bit 0 clear: no free
// The two large locals live on the guest stack of 0x0035c0b8 (frame 2000 bytes) like in the original.
//
// gt4game (pit_stop.cpp) cannot link the rebuild (it needs race_carparams in gt4ai and carparams_init in
// gt4carparams), so PhysPitStop reaches it through the PitRebuild interface.
#include <cstdint>

#include "game/guest/bytes.h"
#include "game/physics/ai_guest.h"

namespace gt4::game {

class PitRebuild {
public:
    virtual ~PitRebuild() = default;
    // Side-effect free: true when Run(car, -) would complete (it is called only on the rebuild frame).
    virtual bool Accepts(uint32_t car) const = 0;
    // The rebuild for the axles bit mask (1 front, 2 rear, 3 both) of the pit flags.
    virtual void Run(uint32_t car, uint32_t axles) const = 0;
};

// pit_stop.h entry points with the rebuild hook; `rebuild` nullptr = the rebuild frame is refused (as the two-argument
// overloads do).
bool PhysPitStopAccepts(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild);
bool PhysPitStop(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild);

namespace physics {

// 0x0035c6d8(cond, idx, axle, compound): the 64-bit part key of the conductor's per-car tyre table
// (cond +0xf940 + 8 (10 idx + 5 axle + compound - lo)) when idx < car count (cond +0xf8a0), axle < 2 and
// lo <= compound <= hi (bytes cond +0xf928 + 4 idx + 2 axle, +1); else -1.
uint64_t PitTyreKey(const GuestRam& g, uint32_t cond, uint32_t idx, uint32_t axle, uint32_t compound);

// 0x004468f8(param, key) for the tables whose case only stores (the key into the slot of table key >> 32, or byte
// +0x168 = 1 for table 31; tables outside 1..31 do nothing). Returns false (and writes nothing) for the tables whose
// case also tail-calls a garage recompute (2, 3, 4, 5, 7, 10, 11, 14, 24, 27), which is not ported.
bool PitInstallPartAccepts(uint64_t key);
void PitInstallPart(const GuestRam& g, uint32_t param, uint64_t key);

// The rebuild on guest memory; `sp` = the entry sp of 0x0035c0b8 (its frame is sp - 2000: the car parameter block at
// sp - 2000, the CarParameter at sp - 2000 + 0x600). Refused when 0x003f3b68 is refused (RaceCarParamsAccepts) or a
// tyre key belongs to a part table PitInstallPart does not accept.
class GuestPitRebuild final : public PitRebuild {
public:
    GuestPitRebuild(const GuestRam& g, uint32_t sp) : g_(g), sp_(sp) {}
    bool Accepts(uint32_t car) const override;
    void Run(uint32_t car, uint32_t axles) const override;

private:
    GuestRam g_;
    uint32_t sp_;
};

} // namespace physics
} // namespace gt4::game
