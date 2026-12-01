#pragma once
#include "game/race/replay_transition.h"
#include "game/strobe/sound.h"

namespace gt4::game::race {
class RaceSoundTarget final : public strobe::SoundTarget {
  public:
    RaceSoundTarget(uint8_t *memory, uint32_t scratchTop) : ram_{memory}, scratchTop_(scratchTop) {}
    void Play(uint64_t id) override;
    void PlayAt(uint64_t id, uint32_t sp) override; // sp = entry sp of 0x00463560 instead of the fixed scratch top
    uint64_t Requests() const { return requests_; }

  private:
    GuestRam ram_;
    uint32_t scratchTop_;
    uint64_t requests_ = 0;
};
// MOption constructor region 00436404..0043643c, including the two interleaved general defaults.
void InitializeSoundOptionDefaults(const GuestRam &ram, uint32_t option);
uint32_t SoundVolume(const GuestRam &ram, uint32_t mode, uint32_t category); // 00462db0, raw EE bits
void PlaySoundEvent(const GuestRam &ram, uint32_t id, uint32_t pan, uint32_t priority, uint32_t volume, uint32_t pitch,
                    uint32_t scratchTop, ReplayExternals &ext);                                // 00463378
void PlayUiSound(const GuestRam &ram, uint32_t id, uint32_t scratchTop, ReplayExternals &ext); // 00463560
void PlayPersistentSoundEvent(const GuestRam &ram, uint32_t sound, uint32_t id, uint32_t pan, uint32_t priority,
                              uint32_t volume, uint32_t pitch, uint32_t scratchTop, ReplayExternals &ext); // 00463458
void PlayPitSound(const GuestRam &ram, uint32_t sound, uint32_t id, uint32_t pan, uint32_t volume, uint32_t pitch,
                  uint32_t scratchTop, ReplayExternals &ext); // 003934a0
// 00462a88. Float arguments are raw EE bits; scratchTop is the original call's stack top.
void PlayRaceSound(const GuestRam &ram, uint32_t sound, uint32_t priority, uint32_t reverb, uint32_t pan, uint32_t left,
                   uint32_t right, uint32_t pitch, uint32_t scratchTop, ReplayExternals &ext);
// 004630d8..004631cc: loaded GTSE table relocation, bank registration and name map.
void BindSoundIndex(const GuestRam &ram, uint32_t table, ReplayExternals &ext);
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
void ConstructCarAudio(const GuestRam &ram, uint32_t self);                       // 00391fd0, 00391878, 004629c8
void ConstructSoundBank(const GuestRam &ram, uint32_t self);                      // 004628c8
void RegisterSoundBank(const GuestRam &ram, uint32_t self, ReplayExternals &ext); // 00462900
void BindCarAudioSounds(const GuestRam &ram, uint32_t self);                      // 003921a8
void LoadSoundInstrument(const GuestRam &ram, uint32_t self, uint32_t buffer, bool relocate,
                         ReplayExternals &ext);                                               // 00462670 -> 004625a8
void StopRaceSound(const GuestRam &ram, uint32_t sound, uint32_t hard, ReplayExternals &ext); // 00462c50
void StartCarAudio(const GuestRam &ram, uint32_t self, ReplayExternals &ext);                 // 003924d0
void StopCarAudio(const GuestRam &ram, uint32_t self, uint32_t hard, ReplayExternals &ext);   // 00392fc8
void SetRaceAudioPaused(const GuestRam &ram, uint32_t race, bool paused, ReplayExternals &ext,
                        uint32_t scratchTop = 0);                                              // 0033c3e8/0033c3b0
void StopCourseAudio(const GuestRam &ram, uint32_t self, uint32_t hard, ReplayExternals &ext); // 00399300
} // namespace gt4::game::race
