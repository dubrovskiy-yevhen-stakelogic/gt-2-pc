#pragma once
// Native ports of the race-start setup of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2) called by
// DynamicsConductor::vf28 0x0034d490 (cars of the conductor `cond`; car entries cond + 0x6698 + 0x10a0 i). Guest
// memory in, guest memory out; the *Accepts predicates are checked before anything is written.
// Verified by gt4verify rows cap_setup_* (docs/research/game_shell.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// 0x0034c7e0(cond): drive settings of the race request (SpecDB table 34 row of race +120): cond +0xcbdd..+0xcbe1,
// and the 8 code characters cond +0xcbe6.. (decimal at 0 / 3, hex at 1 / 2). Refused when the row is absent.
bool SetupDriveFlagsAccepts(const GuestRam& g, uint32_t cond);
void SetupDriveFlags(const GuestRam& g, uint32_t cond);
// 0x0034c968(cond): cond +0xcbdd, 0 when 255.
uint32_t CondDriveKind(const GuestRam& g, uint32_t cond);
// 0x00466b90(cond, kind, slot): course drive table (course +160 + 4 slot) or the default 0x00623dc0 + 64 * (kind 2/3).
uint32_t DriveTable(const GuestRam& g, uint32_t cond, uint32_t kind, uint32_t slot);
// 0x0046b9f0(lineSet): bytes +56..+63 of every point of line 5 cleared; returns 1 (0 without line 5).
uint32_t ClearLine5Flags(const GuestRam& g, uint32_t lineSet);
// 0x00360348(cond): course layout flag word cond +0xcbf0 from runway +148 / +152.
void CourseLayoutFlags(const GuestRam& g, uint32_t cond);
// 0x003f0100: grid / start globals 0x008456c0..0x008459ff (with 0x003eff28).
void ResetStartGlobals(const GuestRam& g);
// 0x00343ab8(car, cond, race, phys): clears the 0x10a0 car entry and the 0x1100 physics block, links them, and the
// AI driver links (0x00463930).
void CarEntryInit(const GuestRam& g, uint32_t car, uint32_t cond, uint32_t race, uint32_t phys);
// 0x0034ce48(cond, i, &a, &b, &kind, &c) via DynamicsConductorSinglePlayer::vf29.
bool CondEntrySlotAccepts(const GuestRam& g, uint32_t cond);
void CondEntrySlot(const GuestRam& g, uint32_t cond, uint32_t i, uint32_t outA, uint32_t outB, uint32_t outKind,
                   uint32_t outC);
// DynamicsConductorSinglePlayer::vf30 0x00347618(cond, i, &kind, &lap, &count).
bool CondStartSlotAccepts(const GuestRam& g, uint32_t cond);
void CondStartSlot(const GuestRam& g, uint32_t cond, uint32_t i, uint32_t outKind, uint32_t outLap, uint32_t outCount);
// 0x0034c3e0(cond): start offset (trunc of the course start distance) when it is inside the course, else 0.
int32_t CondStartOffset(const GuestRam& g, uint32_t cond);
// 0x003952c0(course, i): grid slot record (16 bytes); 0x00395228(course, i): slot yaw + pi.
uint32_t CourseGridSlot(const GuestRam& g, uint32_t course, uint32_t i);
uint32_t CourseGridYaw(const GuestRam& g, uint32_t course, uint32_t i);
// 0x003f2560(car): tyre-type settle of the wheels, then 0x00345a20 (wheel mounts).
void CarTyreSettle(const GuestRam& g, uint32_t car);
// 0x004462a0(info): byte +34 of the table row of info +72 (-1 when the key is -1). Refused when the row is absent.
bool SpecRowPresent(const GuestRam& g, uint32_t info);
uint32_t SpecByte34(const GuestRam& g, uint32_t info);
// 0x00385410(info, dst): dst +1760..+1775 from the row of info +72 (bytes 44, s8 42, s8 43, 36).
void CarSpecColumns(const GuestRam& g, uint32_t info, uint32_t dst);
// 0x0035dcf0(car)
void CarClearTimers(const GuestRam& g, uint32_t car);
// 0x003f1e60(cond): race-object tables into the AI cars, AI skill floats (0x00468c50). Refused when a skill
// divisor is zero (the original traps).
bool AiSkillAllAccepts(const GuestRam& g, uint32_t cond);
void AiSkillAll(const GuestRam& g, uint32_t cond);

// ---- settings-table unpackers called by DynamicsConductor::vf26 0x0034ca20 (race_setup_tables.cpp) ----
void SetupGripTables(const GuestRam& g);                                                     // 0x003f7be0
void SetupSteerTable(const GuestRam& g, uint32_t dst, uint32_t src, int32_t a2, int32_t a3);   // 0x00366100
void SetupTyreTypes(const GuestRam& g);                                                      // 0x003f2390
void SetupSurfaceTables(const GuestRam& g, uint32_t cond);                                   // 0x00350a40
void SetupSoundTables(const GuestRam& g);   // 0x00366d68 (0x003faa10, 0x00366b28 / 0x00366bc8 / 0x00366cd8, 0x0034f6a0)
void SetupSlipTables(const GuestRam& g);                                                     // 0x003f3ab8
void SetupBrakeConstants(const GuestRam& g);                                                 // 0x003f3808
void SetupGearAssist(const GuestRam& g, uint32_t cond);                                      // 0x0034a4b8
void SetupDraftTable(const GuestRam& g, uint32_t cond, bool on);                             // 0x00365480
void SetupChassisTables(const GuestRam& g, uint32_t cond);   // 0x00347a00 (+ 0x0035a818, 0x00353938)
void SetupRaceClocks(const GuestRam& g, uint32_t cond);      // 0x00358270 (+ 0x003f10e8)
void SetupPitTables(const GuestRam& g);                      // 0x003f1790

// DynamicsConductor::vf26 0x0034ca20(cond, a1): course layout, race mode bytes, all settings tables above, the race
// settings 0x0035f808 and the pit tables. Refused: unknown shell class for the dynamic cast 0x003bfd00, other
// conductor virtual targets, the 0x00367c90 draft path with a non-zero mode.
bool CondRaceSettingsAccepts(const GuestRam& g, uint32_t cond);
void CondRaceSettings(const GuestRam& g, uint32_t cond);

} // namespace gt4::game::setup
