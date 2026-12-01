#pragma once
// GT4 audio containers: ENGN engine sample sets, INST instrument banks, SShd/SSbd streams and the small tables
// (MADS, MSEQ, GTSE, SDVL, BMRK, NARR, Ssqt). Layouts and the CORE.GT4 US 1.01 code that reads them:
// docs/formats/audio.md. The Python scout scripts/gt4_audio.py implements the same rules; tools/gt4audio
// checks both produce identical PCM.
#include <cstdint>
#include <string>
#include <vector>

#include "gt4audio/adpcm.h"

namespace gt4::audio {

// One PS-ADPCM sample inside a container (offset/size in bytes from the file start, whole blocks).
struct SampleRef {
    std::string name;
    uint32_t offset = 0, size = 0;
    uint32_t rate = 0;          // playback rate in Hz at the sample's native pitch (see audio.md per container)
    AdpcmLoop loop;
};

// Interleaved multi-channel PS-ADPCM stream (SShd/SSbd).
struct StreamRef {
    uint32_t offset = 0, size = 0;   // body
    uint32_t rate = 0, channels = 0, interleave = 0;
    int32_t loopStart = -1, loopEnd = -1;
    std::string name = "stream";     // PSS: "track<tag hex>"
    int track = -1;                  // PSS: index into Container::tracks (the demuxed SShd stream), else -1
};

struct EngnEntry {               // 16 bytes; read by 0x00558fd8 / 0x00558db0 / 0x00558e28
    int16_t baseRpm = 0;         // rpm the sample was recorded at
    int16_t rpmLow = 0, rpmHigh = 0;   // plays alone in [rpmLow, rpmHigh]; crossfades in the gaps
    int16_t volume = 0;          // Q14 gain (0x4000 = 1.0)
    uint32_t pitch = 0;          // SPU2 pitch at baseRpm (0x1000 = 48 kHz)
    uint32_t offset = 0;         // relative to the sample data
};

// SPU2 pitch register value -> sample rate in Hz, rounded (same rule as scripts/gt4_audio.py).
inline uint32_t PitchToRate(uint32_t pitch) { return static_cast<uint32_t>((static_cast<uint64_t>(pitch) * 48000 + 2048) / 4096); }

struct TableRecord {             // MADS / MSEQ record: string fields + trailing u32
    std::vector<std::string> strings;
    uint32_t value = 0;
};

// INST bank split (16 bytes) and program (8-byte header + splits); FUN_00559b10 / FUN_00559ac0 / FUN_0055d890.
struct InstSplit {
    uint8_t loKey = 0, hiKey = 0, rootKey = 0;   // SE banks: loKey = exclusive group, hiKey = priority
    int8_t fine = 0;                             // 1/16 semitone
    uint8_t flags = 0;                           // 0x80 reverb, 0x40 LFO from P5, 0x20 auto LFO, 0x10 bend from P4, 0x02 noise
    uint32_t addr24 = 0, offset = 0;             // offset = addr24 << shift, relative to the sample body
    uint16_t adsr1 = 0, adsr2 = 0;               // raw SPU2 ADSR registers
    uint8_t volume = 0, pan = 0, bendRange = 0, lfo = 0;
    int sample = -1;                             // index into Container::samples; -1 for the dummy 0xffffff split
};
struct InstProgram {
    bool se = false;                             // false: music table (ptr0), true: SE table (ptr5)
    uint32_t index = 0;
    uint8_t mode = 0, volume = 0, p2 = 0, p3 = 0, altBend = 0, altLfo = 0, loKey = 0, hiKey = 0;
    std::vector<InstSplit> splits;
};

// Sequence event (Sssq song or SE sequence). status 0xff: args[0] = meta type, meta = data.
struct SeqEvent {
    uint32_t time = 0;                           // ticks from the start
    uint8_t status = 0;
    uint8_t nargs = 0;
    uint8_t args[5] = {};
    std::vector<uint8_t> meta;
};
struct Sequence {
    uint32_t tpqn = 0;                           // Sssq: ticks per quarter note; SE sequences run at 240
    uint32_t group = 0, index = 0;               // SE sequences: ptr3[group][index]
    bool oddOffset = false;                      // SE: offset stored odd, read from offset & ~1 (FUN_00559a18)
    uint32_t offset = 0;                         // file offset of the 'Sssq' magic / first SE event byte
    std::vector<SeqEvent> events;
};

struct Container {
    std::string kind;            // magic as text: "ENGN", "INST", "SShd", "MADS", ...
    std::vector<SampleRef> samples;
    std::vector<StreamRef> streams;
    std::vector<EngnEntry> engine;                         // ENGN
    std::vector<std::vector<TableRecord>> groups;          // MADS / MSEQ
    std::vector<std::pair<std::string, uint32_t>> named;   // GTSE: name -> id
    std::vector<std::vector<float>> rows;                  // SDVL
    std::vector<uint32_t> words;                           // NARR raw words after the magic
    uint32_t markerRate = 0, markerSamples = 0;            // BMRK: rate, samples per channel of the .ads
    std::vector<std::vector<uint32_t>> markers;            // BMRK: 32 tracks of positions in samples
    uint32_t version = 0;
    uint32_t addrShift = 0;                                // INST: split address unit (3 SE banks, 4 music)
    std::vector<InstProgram> programs;                     // INST
    std::vector<Sequence> sequences;                       // Ssqt songs / INST SE sequences
    std::vector<std::vector<uint8_t>> tracks;              // PSS: demuxed SShd/SSbd streams
};

// Parses any supported audio file. Returns false with `error` on malformed or unknown input.
bool ParseContainer(const std::vector<uint8_t>& data, Container* out, std::string* error);

// Decodes one sample to mono PCM.
bool DecodeSample(const std::vector<uint8_t>& data, const SampleRef& sample, std::vector<int16_t>* pcm,
                  std::string* error);
// The bytes a stream refers to: the file itself, or a demuxed PSS track.
inline const std::vector<uint8_t>& StreamData(const Container& c, const std::vector<uint8_t>& file, const StreamRef& s) {
    return s.track >= 0 ? c.tracks[static_cast<size_t>(s.track)] : file;
}
// Decodes a stream to interleaved PCM (frame = one sample per channel); `data` = StreamData(...).
bool DecodeStream(const std::vector<uint8_t>& data, const StreamRef& stream, std::vector<int16_t>* pcm,
                  std::string* error);

// Writes a 16-bit PCM WAV; loopEnd > loopStart adds a 'smpl' loop.
bool WriteWav(const std::string& path, const std::vector<int16_t>& pcm, uint32_t rate, uint32_t channels,
              int64_t loopStart, int64_t loopEnd);

} // namespace gt4::audio
