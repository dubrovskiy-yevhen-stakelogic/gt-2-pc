#pragma once
// Software SPU2: the native voice mixer of the port. 2 MB sample RAM holding PS-ADPCM exactly as the game uploads it
// (so bank/ENGN addresses keep their meaning), 48 voices (the two SPU2 cores), output 48 kHz stereo float.
//
// Semantics implemented (docs/formats/audio.md, "Native runtime"):
//   * pitch register: 0x1000 = one sample per output sample (48 kHz), clamped to 0x3fff like the hardware field;
//   * ADPCM decode with block flags: loop start latches the repeat address, loop end jumps to it, end without
//     repeat releases the voice (same rule as DecodeAdpcm in adpcm.h);
//   * ADSR envelope from raw ADSR1/ADSR2 (attack lin/exp, decay exp, sustain level, sustain lin/exp
//     increase/decrease, release lin/exp), stepped once per output sample;
//   * volumes: signed Q14 per side (0x4000 = 1.0, negative = phase inverted), as the driver's VOLL/VOLR values;
//   * 4-tap interpolation with a gaussian kernel. UNVERIFIED: the kernel is a gaussian fitted to the centre taps
//     of the hardware's interpolation table (public SPU documentation, used as a hint); it is not the ROM table.
//   * reverb: one unit per core (voices 0..23 core 0, 24..47 core 1), the public SPU reverb algorithm (as in the GT2
//     port) run at half the output rate on the preset registers the driver selects (presets read from the user's
//     LIBSD.IRX by the SDDRV runtime). UNVERIFIED against SPU2 hardware (rate, address units, filters).
// Not implemented: noise generator and pitch modulation (no GT4 bank uses them - docs/formats/audio.md).
//
// Envelope stepping adapted from the author's own GT2 port (C:\Dev\gt2-play\src\game\audio\mixer.cpp, MIT,
// Copyright (c) 2026 Gran Turismo 2 PC & VR contributors) - see THIRD_PARTY.md.
//
// Thread safety: all methods lock one recursive mutex; Render runs registered sources' Tick() at the driver tick
// rate (59.94 Hz by default, see SetTickRate) so sequencers and the engine player see the original's clock.
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace gt4::audio {

constexpr uint32_t kSpuRamSize = 2u * 1024 * 1024;
constexpr int kSpuVoices = 48;
constexpr int kOutputRate = 48000;
constexpr int kTickFrames = kOutputRate / 60;   // render block size used by the tools (~one driver tick)

struct VoiceParams {
    uint32_t address = 0;        // start address in SPU RAM (bytes, 16-aligned)
    uint32_t pitch = 0x1000;
    int16_t volumeLeft = 0x3fff, volumeRight = 0x3fff;
    uint16_t adsr1 = 0x80ff, adsr2 = 0x5fc0;   // instant attack, max sustain, slow release
    int priority = 0;            // larger = more important when voices must be stolen
    bool reverb = false;         // send to the core's reverb unit
};

// SPU reverb unit settings: the 32 registers in the order dAPF1, dAPF2, vIIR, vCOMB1..4, vWALL, vAPF1, vAPF2,
// mLSAME, mRSAME, mLCOMB1, mRCOMB1, mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4,
// mRCOMB4, dLDIFF, dRDIFF, mLAPF1, mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN (addresses in 8-byte units), the work area
// size in bytes and the output volumes.
struct ReverbSettings {
    std::array<uint16_t, 32> registers{};
    uint32_t workBytes = 0;
    int16_t outLeft = 0, outRight = 0;
    bool enabled = false;
};

using VoiceHandle = int32_t;     // -1 = none; otherwise generation << 8 | index

// Something the mixer drives: Tick() at 60 Hz (sequencers, engine player), Mix() adds stereo frames (streams).
class SpuSource {
public:
    virtual ~SpuSource() = default;
    virtual void Tick() {}
    virtual void Mix(float* /*out*/, size_t /*frames*/) {}
};

// 4-tap interpolation weights for phase 0..255 (shared with the stream player).
const std::array<std::array<float, 4>, 256>& InterpolationKernel();

class Spu {
public:
    Spu();

    bool Upload(uint32_t address, const uint8_t* data, size_t size);
    const uint8_t* Ram() const { return ram_.data(); }

    VoiceHandle KeyOn(const VoiceParams& params);
    VoiceHandle KeyOnAt(int index, const VoiceParams& params);   // a fixed hardware voice (replaces it)
    void SetReverb(int core, const ReverbSettings& settings);
    // Effect return volume only (EVOLL / EVOLR, 1.15): keeps the work area and the unit's state.
    void SetReverbVolume(int core, int16_t left, int16_t right);
    void KeyOff(VoiceHandle voice);      // enter release
    void Stop(VoiceHandle voice);        // silence immediately
    void SetPitch(VoiceHandle voice, uint32_t pitch);
    void SetVolume(VoiceHandle voice, int16_t left, int16_t right);
    bool Playing(VoiceHandle voice) const;
    int ActiveVoices() const;
    int32_t Envelope(VoiceHandle voice) const;   // 0..0x7fff, -1 if not playing
    // SPU2 ENDX for this voice: a block with the loop-end flag was played since the key-on (also true once the voice
    // has ended). Used by the IOP HLE status replies (src/interp/iop_sound_hle.h).
    bool EndFlag(VoiceHandle voice) const;

    void AddSource(SpuSource* source);
    void RemoveSource(SpuSource* source);

    // Adds `frames` stereo frames (interleaved float, 1.0 = full scale) to `out`.
    void Render(float* out, size_t frames);
    // Driver tick rate in Hz as num/den. Default 60000/1001 (NTSC vblank): a PCSX2 capture of the arcade menu
    // song drifts against a 60.000 Hz render by ~0.08 % (docs/formats/audio.md section 9), so the original's
    // sequencer clock is the 59.94 Hz vblank although the driver's rate constant says 60.0.
    void SetTickRate(uint32_t num, uint32_t den);
    float masterVolume = 1.0f;

private:
    struct Voice {
        bool active = false;
        uint32_t generation = 0;
        int priority = 0;
        uint32_t pitch = 0, start = 0, repeat = 0, next = 0;
        int16_t volL = 0, volR = 0;
        uint16_t adsr1 = 0, adsr2 = 0;
        int32_t h1 = 0, h2 = 0;          // ADPCM history
        int16_t block[28] = {};
        int blockPos = 28;
        bool endAfterBlock = false;
        int16_t hist[4] = {};            // last 4 decoded samples for interpolation (hist[3] newest)
        uint32_t counter = 0;            // 12-bit fractional position
        enum Phase { kOff, kAttack, kDecay, kSustain, kRelease } phase = kOff;
        int32_t level = 0;
        uint32_t envCounter = 0;
        bool reverb = false;
        bool endSeen = false;            // ENDX
    };
    struct Reverb {
        ReverbSettings settings;
        std::vector<int16_t> work;
        size_t current = 0;
        float pendingIn[2] = {0, 0}, lastOut[2] = {0, 0}, out[2] = {0, 0};
        bool odd = false;
    };
    void ReverbTick(Reverb& r, int32_t inLeft, int32_t inRight);
    void ReverbFrame(Reverb& r, float inLeft, float inRight, float* outLeft, float* outRight);
    VoiceHandle Start(int index, const VoiceParams& params);
    Voice* Find(VoiceHandle h);
    const Voice* Find(VoiceHandle h) const;
    void DecodeBlock(Voice& v);
    void StepEnvelope(Voice& v);
    void MixVoices(float* out, size_t frames);

    std::vector<uint8_t> ram_;
    std::array<Voice, kSpuVoices> voices_{};
    std::vector<SpuSource*> sources_;
    Reverb reverb_[2];
    std::vector<float> wet_[2];
    size_t tickPhase_ = 0, tickLen_ = 800;
    uint64_t tickAcc_ = 0;
    uint32_t tickNum_ = 60000, tickDen_ = 1001;
    mutable std::recursive_mutex mutex_;
};

} // namespace gt4::audio
