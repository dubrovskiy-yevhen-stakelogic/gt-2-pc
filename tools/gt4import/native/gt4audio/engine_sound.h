#pragma once
// Native port of the GT4 engine-sound player (SDDRV engine player, 24 slots at 0x0064fbf8) and of the car-side
// helpers, from our disassembly of CORE.GT4 US 1.01:
//   EnginePitch   0x00558db0   pitch = pitch[i] * rpm / baseRpm[i] (32-bit wrap, unsigned divide), slew-limited
//   EngineVolume  0x00558e28   equal-power crossfade between the two sounding entries, slew-limited
//   EngineTick    0x00558fd8   entry selection for the rpm, voice reuse / key-off / key-on, voice programming
//   EngineFileIndex 0x00445548 normal0..3 / turbo0..3 directory index from MUFFLER / TURBINEKIT rows
//   RoadNoiseParams 0x0034f6a0 (road-noise subset), RoadNoise 0x0034fa90 (speed -> pseudo-rpm and volume)
// All integer code is reproduced bit for bit; float code uses gt4::ee::Fpu* (EE semantics, decision D2).
// Accepted by gt4verify rows engine_pitch, engine_volume, engine_select, engine_file_index, road_noise_params,
// road_noise (oracle comparison, 0 mismatches required). Layouts: docs/formats/audio.md section 3.
#include <cstdint>
#include <string>
#include <vector>

#include "gt4audio/containers.h"
#include "gt4audio/core_image.h"
#include "gt4audio/spu.h"

namespace gt4::audio {

// ENGN entry after relocation (0x005595c8): the sample offset has become an SPU byte address.
struct EngineEntry {
    int16_t baseRpm = 0, rpmLow = 0, rpmHigh = 0, volume = 0;
    uint32_t pitch = 0;
    uint32_t address = 0;
};

// One of the two voice slots of a player (player + slot * 0x18).
struct EngineSlot {
    uint32_t voice = 0;      // +0x00 voice record (0 = none)
    int32_t index = -1;      // +0x04 entry now selected (-1 none)
    int32_t previous = -1;   // +0x08 entry the voice was started for
    int16_t volumeLeft = 0;  // +0x0c
    int16_t volumeRight = 0; // +0x0e
    int32_t pitch = 0;       // +0x10
    uint32_t address3 = 0;   // +0x14 entry address >> 3
};

// Player state (0x58 bytes in the original); only the fields the tick reads or writes.
struct EnginePlayer {
    EngineSlot slot[2];
    const EngineEntry* entries = nullptr;   // +0x30
    int32_t count = 0;                      // +0x34
    uint32_t field38 = 0;                   // +0x38 copied to voice +0x3c
    int32_t priority = 0;                   // +0x3c
    int32_t pitchScale = 0x1000;            // +0x40 Q12 (doppler), copied to voice +0x74
    int32_t rpm = 0;                        // +0x48
    int16_t masterLeft = 0, masterRight = 0;// +0x4c / +0x4e Q14
    uint32_t flag = 0;                      // +0x50 (written inverted to voice +0x25)
    uint32_t self = 0;                      // address identity written to voice +0x10
};

// The voice record fields the tick writes (offsets of the original's voice structure).
struct EngineVoice {
    uint32_t owner = 0;        // +0x10
    uint8_t b1f = 0, b25 = 0, b2a = 0, b2c = 0, b2d = 0, b2e = 0;
    uint32_t w30 = 0, priority = 0 /* +0x34 */, w3c = 0, slot = 0 /* +0x44 */;
    int16_t volumeLeft = 0, volumeRight = 0;   // +0x64 / +0x66
    uint32_t pitchScale = 0;   // +0x74
    uint32_t address = 0;      // +0x8c
    uint16_t pitch = 0;        // +0x90
    uint16_t h92 = 0, h94 = 0; // 3 / 10 at key-on (meaning not traced)
};

// Voice services the tick calls: key-off FUN_0055d688(v, 0), allocation FUN_0055d0b0(request, priority),
// key-on FUN_0055d6d0(v). Voices are identified by a non-zero id.
class EngineVoiceHost {
public:
    virtual ~EngineVoiceHost() = default;
    virtual void KeyOff(uint32_t voice) = 0;
    virtual uint32_t Allocate(int32_t priority) = 0;
    virtual EngineVoice* Voice(uint32_t voice) = 0;
    virtual void KeyOn(uint32_t voice) = 0;
};

// Crossfade table 0x0064d3f8: 1025 s16 = round(4096 * sin(i/1024 * pi/2)) (checked against all entries).
const int16_t* EngineSineTable();
// Replaces the table with the game's own copy from the CORE image (0x0064d3f8); the built-in values are only the
// fallback when no image is loaded (they equal the data - checked by gt4verify engine_volume).
bool LoadEngineTables(const CoreImage& image);

void EnginePitch(EnginePlayer& p, int slot, int32_t rpm, bool keep);
void EngineVolume(EnginePlayer& p, int slot, int32_t rpm, bool keep);
void EngineTick(EnginePlayer& p, EngineVoiceHost& host);

// 0x00445518: engine file number = u16 at +0x18 of the decoded ENGINE row (sound/engine/%05d and sound/%s/%05d,
// FUN_003923d0). Not oracle-checked (a plain field read).
inline uint32_t EngineFileNumber(const uint8_t* engineRow) { return static_cast<uint32_t>(engineRow[0x18] | engineRow[0x19] << 8); }
// 0x00445548: MUFFLER row byte 6 (row may be null = id -1) + 4 when TURBINEKIT row byte 9 != 0.
uint32_t EngineFileIndex(const uint8_t* mufflerRow, const uint8_t* turbineRow);
const char* EngineFileDirectory(uint32_t index);   // table 0x006213f8: normal0..3, turbo0..3

// Road-noise constants (0x00843630..0x00843644), raw float bits.
struct RoadNoiseParams {
    uint32_t gain = 0, speedLow = 0, speedHigh = 0, rpmLow = 0, rpmHigh = 0, volumeMax = 0;
};
// 0x0034f6a0 subset: from the parameter block (0x006224b0) bytes 0x1ee..0x1f4.
RoadNoiseParams MakeRoadNoiseParams(const uint8_t* block);
// 0x0034fa90 after its mode check (FUN_00366678() == 3; otherwise the original returns 0.0 and writes nothing):
// returns the volume (float bits) and writes the pseudo-rpm. speed = car+0x640, surface = spec+0x1064,
// damp = car+0x6a0 (all float bits).
uint32_t RoadNoise(const RoadNoiseParams& k, uint32_t speed, uint32_t surface, uint32_t damp, int16_t* rpm);

// --- runtime glue: an ENGN set on the software SPU ---
class EngineSoundSet {
public:
    bool Load(const std::vector<uint8_t>& file, Spu& spu, uint32_t spuAddress, std::string* error);
    const std::vector<EngineEntry>& entries() const { return entries_; }
    uint32_t spuEnd() const { return spuEnd_; }

private:
    std::vector<EngineEntry> entries_;
    uint32_t spuEnd_ = 0;
};

// Runs EnginePlayers on the software SPU at the driver tick: EngineTick, then the voice records are pushed to the
// SPU (pitch = voice pitch * scale >> 12 as FUN_0055df70, volumes as VOLL/VOLR).
class EngineSoundHost : public EngineVoiceHost, public SpuSource {
public:
    explicit EngineSoundHost(Spu& spu) : spu_(spu) {}
    void Attach(EnginePlayer* player) { players_.push_back(player); }
    void Tick() override;

    void KeyOff(uint32_t voice) override;
    uint32_t Allocate(int32_t priority) override;
    EngineVoice* Voice(uint32_t voice) override;
    void KeyOn(uint32_t voice) override;

private:
    struct Rec {
        bool used = false;
        EngineVoice v;
        VoiceHandle handle = -1;
    };
    Spu& spu_;
    std::vector<EnginePlayer*> players_;
    Rec recs_[48];
};

} // namespace gt4::audio
