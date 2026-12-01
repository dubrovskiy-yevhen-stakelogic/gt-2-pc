#pragma once
// DynamicsConductor::vf28 0x0034d490(cond, a1) of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// the per-race conductor setup, composed natively from the disassembly at 0x0034d490 (body order kept) and the
// ported callees: 0x0034c7e0, drive table 0x00466b90 branch (cond +0xcbe6), 0x00414658, AI lines 0x0046b0a8 /
// 0x0046b9f0, 0x00360348, 0x003f0100, vf26 0x0034ca20; per car 0x00343ab8, vf29 0x00347838, 0x003f3b68,
// 0x003952c0 / 0x00395228, vf30 0x00347618, 0x00363b10 (NativeRaceHost), 0x003f2560, 0x004462a0, 0x00385410,
// 0x0035dcf0, 0x00343ed0, 0x00344040; then 0x003f1e60, vf27 0x003477c8 (0x0034cd60 = car files 0x0035c4d8 +
// race_vf27 tail, 0x00353570) and 0x003f71a0 per car. The original's 1712-byte frame below the entry sp holds the
// out-parameters and the car parameter block (sp +80) exactly as in the original (dead stack after return).
// The whole call first runs on a copy of guest RAM; any refused step leaves guest RAM untouched.
// Verified by the machine-level gate gt4hybrid --setup-gate (docs/research/game_shell.md section 5).
#include <cstdint>
#include <string>

#include "game/race/race_car_files.h"

namespace gt4::game::setup {

// 0x0034d490(cond, a1) with the entry stack pointer `sp`. False (guest RAM unchanged, `why` set) when a step is not
// supported; heap calls of the car files are appended to `journal` only on success.
bool CondVf28(const GuestRam& g, uint32_t cond, uint32_t a1, uint32_t sp, const VolReader& read, HeapJournal* journal,
              std::string* why);

} // namespace gt4::game::setup
