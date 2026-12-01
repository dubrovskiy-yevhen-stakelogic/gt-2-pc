#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
#include "game/race/replay_transition.h"
#include "game/math/vu0_regs.h"
namespace gt4::game::race {
struct CarAudioCamera {
    uint32_t active = 1, type = 3, heading = 0, player = 0;
    uint32_t position[3] = {}, previous[3] = {};
};
// CameraManager queries used by 003b5e80 (373718..373930, 3739f0, 373aa0, 373c00, 373dd8).
CarAudioCamera ReadCarAudioCamera(const GuestRam &ram, uint32_t manager, uint32_t entry);
void ResetRaceAudioGain(const GuestRam &ram);                                        // 00391d28
void SetRaceAudioGainTarget(const GuestRam &ram, uint32_t target, uint32_t seconds); // 00391d58
void FadeRaceAudioIn(const GuestRam &ram, uint32_t seconds);                         // 00391d98
void FadeRaceAudioOut(const GuestRam &ram, uint32_t seconds);                        // 00391dc8
void RefreshRaceAudioGainTarget(const GuestRam &ram);                                // 00391df0
void SetRaceAudioAttenuation(const GuestRam &ram, bool second, uint32_t enabled);    // 00391e50/00391e80
void UpdateRaceAudioVolume(const GuestRam &ram, uint32_t mode);                      // 00391ed0
// 0033fc60: exit fade and camera-switch suppression, also updates RaceBGM's gain.
void UpdateRaceAudioFade(const GuestRam &ram, uint32_t race);
uint32_t RaceAudioCameraAttenuation(const GuestRam &ram,uint32_t manager,uint32_t view); // 00373da0
// 003b5fd8..003b6990: builds the frame after the initial audio reset/view-selection prefix.
// parameters is the original 0x3c0-byte local frame; its unwritten bytes retain their input.
void PrepareCarAudioParameters(const GuestRam &ram, Vu0Regs &vu, uint32_t entry, uint32_t manager, bool replay,
                               uint32_t parameters, uint32_t clock);
// 003b5e80: full per-entry producer and consumer, including reset and multi-view selection.
// The caller owns RAM/VU lifetimes; discard the image on an unsupported native boundary.
void UpdateCarAudio(const GuestRam &ram, Vu0Regs &vu, uint8_t *scratchpad, uint8_t *vuData, uint32_t tid,
                    uint32_t entry, uint32_t manager, bool replay, uint32_t scratchTop, uint32_t clock,
                    ReplayExternals &ext);
// 003b6340..003b652c: engine/road/transmission/wind levels before transient and wheel channels.
// scratch points to the original producer's rpm/pitch locals (frame+0x2e0, eight bytes).
void BuildCarAudioLevels(const GuestRam &ram, uint32_t car, uint32_t viewType, uint32_t doppler, uint32_t parameters,
                         uint32_t scratch);
// 003b652c..003b66a8: consumes afterfire latch/RNG and live-player collision category 2 once.
void BuildCarAudioTransients(const GuestRam &ram, uint32_t entry, uint32_t viewType, bool replay, uint32_t parameters,
                             uint32_t clock);
void CarAudioFrame(const GuestRam &ram, uint32_t self, uint32_t parameters, uint32_t scratchTop,
                   ReplayExternals &ext);           // 00392640, includes transient effects 00392eb8
void ConfigureRaceMicrophones(const GuestRam &ram); // 00391a60 -> 0039a7a0
void DirectivityMicrophone(const GuestRam &ram, uint32_t microphone, uint32_t position, uint32_t distance,
                           uint32_t gain, uint32_t left, uint32_t right); // 0039a7b0
uint32_t SpatializeRaceSound(const GuestRam &ram, uint32_t position, uint32_t state, uint32_t left, uint32_t right,
                             uint32_t microphone, uint32_t scratchTop); // 00391af0, raw f0
} // namespace gt4::game::race
