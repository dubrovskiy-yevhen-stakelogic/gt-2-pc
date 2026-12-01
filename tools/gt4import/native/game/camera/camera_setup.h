#pragma once
// Native construction and reset of the race camera system of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): CameraManager ctor 0x003721d8 (RaceBase ctor 0x00387b98, manager at
// race + 128) with its 6 x 15 camera objects, the camera part of RaceBase::vf47 0x003889e0 (flags 0x00388958, RNG seed
// 0x00371f20 from the clock + global RNG, CameraManager::vf21 0x00372970, projection 0x00388a80 -> vf24 0x00371f38),
// RaceBase::vf40's 0x00372088 and the non-update part of RaceBase vf 0x180 0x00388b50 (0x00372050, 0x00388c00).
// Every unsupported case refuses before any write (cam_core.h journal). docs/research/game_shell.md section 6.
#include <cstdint>
#include <string>

#include "game/physics/ai_guest.h"

namespace gt4::game::camera {

// Camera objects of the manager: objects[k][j] = payload of the new() block whose pointer the ctor stores at
// manager + 412 k + 344 + 4 j (j 0..14; j 14 = the 20-byte block).
struct CameraObjects {
    uint32_t at[6][15] = {};
};

// 0x003721d8(race + 128) followed by its tail 0x00372970(manager, 0).
bool CameraManagerBuild(const gt4::game::physics::GuestRam& g, uint32_t manager, const CameraObjects& objects,
                        std::string* why);

// Hardware timer model (product decision, game_shell.md section 6 step 16): 0x005b8450 reads RCNT2 as bus cycles
// (count | overflow << 16, shifted by the clock source); the native frame clock replaces the hardware counter:
// cycles = frame * 147456000 * 1001 / 60000 (bus clock 147.456 MHz, NTSC field 60000/1001 Hz), low 32 bits.
uint32_t ClockModel(uint64_t frame);

// Camera part of RaceArcade::vf40 0x003872f0 -> RaceBase::vf40 0x00388880 at the race start: vf47 (0x00388958,
// seed = clock + 0x00579330(global RNG 0x00874d50) -> manager + 4, vf21 0x00372970(manager, race + 108), 0x00388a80)
// and, when race + 0xd48 != 0, 0x00372088(manager, 0). The global RNG step is applied here.
bool CameraRaceStartVf40(const gt4::game::physics::GuestRam& g, uint32_t race, uint32_t clock, std::string* why);

// RaceBase vf 0x180 0x00388b50 after its CameraManager::vf22 call: 0x00372050(manager, 0, race vf +552) and race vf
// +392 0x00388c00.
bool CameraRaceStartVf180Tail(const gt4::game::physics::GuestRam& g, uint32_t race, std::string* why);

// RaceBGM (RacePS2Base member at race + 0xcf88, ctor 0x0033cf58), the parts the camera's sound levels 0x00400a18
// read: +4 vtable 0x00679828, +8 / +12 / +16 function words, +20 / +48 / +52 = 0, 0x0033d110(1.0): +444 = 1.0, +56 = 0,
// channel words +60 / +188 / +316 (32 each) = 0. The play lists (+456, +2520, 0x004379f0) and 0x00460368(+24) are
// sound state and not built.
void RaceBgmBuild(const gt4::game::physics::GuestRam& g, uint32_t bgm);

// Beat tracker 0x0033d170 (sound thread, once per frame) when no BGM track is current (+12 = 0x004601a8 returns 0;
// product decision: the native race plays no BGM stream): +20 = 0, the 32 channel levels +188.. = the word at
// 0x0069f3b8, the 32 flags +316.. = 0. The stream query (+16) and its +56 bookkeeping are not run.
void RaceBgmTrackNoTrack(const gt4::game::physics::GuestRam& g, uint32_t bgm);

} // namespace gt4::game::camera
