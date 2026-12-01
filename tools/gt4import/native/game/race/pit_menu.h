#pragma once
// Pit menu of the arcade race, CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2), transcribed from
// the R5900 code. The menu object is embedded in RaceArcade at race +0x23fb0 (race +0xe408 = owner pointer,
// race +0xe40c = active menu set by 0x0038b990) and drives the Strobe page menu/common/pitmenu.strb.
//
// Menu layout (bytes): +0 STRB asset, +4 Strobe runtime (0x19c bytes), +8 Strobe input stack (race +0xe350),
// +0x10 tyre item list (below), +0xd8 entry info (car entry = info +0x18, info +0x20 = car spec keys), +0xdc open,
// +0xe0 progress, +0xe4 done, +0xe8 tyre change offered, +0xec refuel offered, +0xf0 front choice (rank, count =
// "no change"), +0xf4 rear choice, +0xf8 refuel, +0xfc spec-mode flag, +0x100 organization +0x970.
// Item list (menu +0x10): +0x44 front count, +0x48 front mask (bit = tyre category 0..12), +0x4c cleared word,
// +0x90 rear count, +0x94 rear mask, +0x98 / +0xa0 64-bit front / rear tyre keys of the car, +0xa8 parts file loaded,
// +0xb0 PartsInformation (+0 64-bit car key, +8 file buffer, +12 TOC size field, +16 vtable 0x00688338).
//
// Conventions: `sp` is the stack pointer at the entry of the original function (its own frame is below it, as in
// pause_flow.h); floats are raw words with EE semantics (ee/fpu.h). Unported callees go through
// ext.Invoke/InvokeAt with their original address, so an unbound one refuses at the exact point the original would
// run it. Requires the full 32 MiB guest image (origin 0, no second window): SpecDB row caches and the pit request
// are written through the shared physics / GuestBytes views, which bypass GuestRam::journal.
#include "game/strobe/properties.h"

namespace gt4::game::race {

// 0x003dca28: menu ctor (+0x004076a0 item list reset, +0x00449d58 PartsInformation ctor).
void PitMenuConstruct(const GuestRam &ram, uint32_t menu);
// 0x003dd4b8(menu, stack): stores the input stack and, when no asset/runtime exists yet, loads
// "menu/common/pitmenu.strb" (0x003ec2b8 -> 0x004ae230), relocates it (0x00473cc0), localizes it (0x003ebe80) and
// creates its textures (0x00472de8 settings, 0x004741b0 -> 0x004790e8 -> 0x00473718).
void PitMenuLoad(const GuestRam &ram, uint32_t menu, uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext);
// 0x003dcc50(menu, entry, flag): tyre lists from the car's tyre categories, parts file, default choices, runtime
// 0x005c1498(0x19c) + 0x00474f38 + 0x00475d78(runtime, 0x003dcc28, menu).
void PitMenuStart(const GuestRam &ram, uint32_t menu, uint32_t entry, uint32_t flag, uint32_t sp,
                  strobe::PropertyExternals &ext);
// 0x003dcd88: destroys the runtime (inlined runtime destructor + 0x005c1628 = strobe::RuntimeDestroy) and closes
// the parts file (0x004078a0 -> 0x0044a2a8).
void PitMenuStop(const GuestRam &ram, uint32_t menu, uint32_t sp, strobe::PropertyExternals &ext);
// 0x0038b990(race, menu): RaceArcade selection of the active pit menu (stop the old one, start the new one with
// the player's entry and flag = 3 <= race vf +0x2f8 < 19).
void PitMenuSelect(const GuestRam &ram, uint32_t race, uint32_t menu, uint32_t sp, strobe::PropertyExternals &ext);
// 0x003dd540(menu, tyre, fuel, organizationFlag): opens the menu unless it is open.
void PitMenuOpen(const GuestRam &ram, uint32_t menu, uint32_t tyre, uint32_t fuel, uint32_t organizationFlag,
                 uint32_t sp, strobe::PropertyExternals &ext);
// 0x003dd5c8: closes the menu.
void PitMenuClose(const GuestRam &ram, uint32_t menu);
// 0x003dd5d8(menu, controller): Strobe tick (dt 1/60) + input 0x003ebf40; first input of an open menu ends the
// car's menu wait (0x0035bcc8).
void PitMenuTick(const GuestRam &ram, uint32_t menu, uint32_t controller, uint32_t sp, strobe::PropertyExternals &ext);
// 0x003dcfb0(output, menu, method, argc, stack), reached through 0x003dcc28 (sp there = this sp + 16): commands
// PLAY_SOUND / PROGRESS / EXIT / ITEM / NITEM / DEFAULTVAL / RETURNVAL. Returns output.
uint32_t PitMenuCommand(const GuestRam &ram, uint32_t output, uint32_t menu, uint32_t method, uint32_t argc,
                        uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext);
// RaceBasic::vf74 0x0038ab98(race), the pit menu part 0x0038ad58..0x0038ae98 (`sp` = entry sp of 0x0038ab98).
// Before it the original runs 0x0038ab98..0x0038ad54 (RacePS2Base::vf74 0x0033c4f0, the race +0xe41c object frame,
// the race +0xe424 director block); after it 0x0038ae9c.. (race +0xe414 penalty block and the rest of vf74).
void PitMenuFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext);

// Refuel prompt of the arcade race (race +0x240b8, built by the RaceArcade ctor 0x00386e08 through 0x003bab90;
// race +0xe410 = it, race +0xe414 = it when race +3280 == 0, set by RaceArcade::vf38 0x003870e8 -> 0x0038ba90):
// +0 / +4 / +12 words (+12 < 2 lets it react), byte +8 active, byte +9 pressed, +16 sound to play (-1 none).
void RefuelPromptConstruct(const GuestRam &ram, uint32_t prompt); // 0x003bab90
// RaceBasic::vf74 0x0038ab98, the race +0xe414 part 0x0038ae9c..0x0038af7c (`sp` = entry sp of 0x0038ab98): the
// player car's work flag 0x20 (set at pit timer 645 with a refuel, 0x0035be10) activates the prompt (0x003babf8), the
// end of refuelling (0x0035beb0) deactivates it (0x003bac20), a newly pressed button 0x30 of the race controller
// (vf +0x230, 0x00426a08) while it is active ends it with sound 6 queued (0x003bac40 / 0x003bac80) and the press
// (0x003bace0) posts the conductor request 2 of the car (0x0035bfc0: stop refuelling). Nothing without the prompt.
void RefuelPromptFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext);

// Car / organization leaves.
uint32_t CarPitMenuOptions(const GuestRam &ram, uint32_t car); // 0x0035bc70: consumes car +0x5bc bit 0
uint32_t CarPitWorkDone(const GuestRam &ram, uint32_t car);    // 0x0035bce8
void CarPitMenuDone(const GuestRam &ram, uint32_t car);        // 0x0035bcc8: car +0x750 = 0 or -1
uint32_t OrganizationPitFlag(const GuestRam &ram, uint32_t organization); // 0x003c12a8: organization +0x970

// Item list pieces (list = menu +0x10, info = entry +0x20).
void PitItemsReset(const GuestRam &ram, uint32_t list); // 0x004076a0 (+0x00449d58)
void PitItemsBuild(const GuestRam &ram, uint32_t list, uint32_t info, uint32_t sp,
                   strobe::PropertyExternals &ext); // 0x004076e0
void PitItemsOwned(const GuestRam &ram, uint32_t list, uint32_t info, uint32_t garage, uint32_t sp,
                   strobe::PropertyExternals &ext);                                  // 0x004078d0
void PitItemsRelease(const GuestRam &ram, uint32_t list, strobe::PropertyExternals &ext); // 0x004078a0
int32_t PitItemAt(const GuestRam &ram, uint32_t list, int32_t rank, bool rear);   // 0x00407a60 / 0x00407b10
int32_t PitItemRank(const GuestRam &ram, uint32_t list, int32_t category, bool rear); // 0x00407bc0 / 0x00407c40
// 0x00407ac0 / 0x00407b70: localized "Tire_%02d" of the item with that rank, 0 when none.
uint32_t PitItemName(const GuestRam &ram, uint32_t list, int32_t rank, bool rear, uint32_t sp);
int32_t PitTyreClass(uint32_t category); // 0x00441300
// 0x004462e0 (front, byte 58) / 0x00446320 (rear, byte 56) of the SpecDB row of info +0x60 / +0x68; -1 for key -1.
int32_t PitTyreCategory(const GuestRam &ram, uint32_t info, bool front, uint32_t sp);
// 0x00449e10(parts, key): "<SpecDB path>CARS/<key %016lX>" through 0x004ae230; 0 / 1.
uint32_t PitPartsOpen(const GuestRam &ram, uint32_t parts, uint64_t key, uint32_t sp, strobe::PropertyExternals &ext);
void PitPartsClose(const GuestRam &ram, uint32_t parts, strobe::PropertyExternals &ext); // 0x0044a2a8

} // namespace gt4::game::race
