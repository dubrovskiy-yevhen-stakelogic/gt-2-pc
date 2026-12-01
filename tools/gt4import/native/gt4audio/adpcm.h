#pragma once
// PS-ADPCM (SPU2 sample format) decoder. Format and evidence: docs/formats/audio.md.
// 16-byte blocks: byte 0 = filter << 4 | shift, byte 1 = flags (bit 0 loop end, bit 1 repeat, bit 2 loop start),
// bytes 2..15 = 28 signed 4-bit samples, low nibble first.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gt4::audio {

constexpr size_t kAdpcmBlockBytes = 16;
constexpr size_t kAdpcmBlockSamples = 28;
constexpr uint8_t kFlagLoopEnd = 1, kFlagRepeat = 2, kFlagLoopStart = 4;

struct AdpcmState {
    int32_t h1 = 0, h2 = 0;   // previous two output samples
};

// Decodes `blocks` blocks from `src` and appends 28 samples per block to `out`. Returns false (decoding stops at
// that block) if a block uses filter > 4 or shift > 12 - neither occurs on the GT4 disc.
bool DecodeAdpcm(const uint8_t* src, size_t blocks, AdpcmState* state, std::vector<int16_t>* out);

// Offset (relative to `src`) just past the first block in [0, limit) whose loop-end flag is set; `limit` if none.
size_t AdpcmSampleEnd(const uint8_t* src, size_t limit);

struct AdpcmLoop {
    uint32_t startSample = 0;   // last loop-start block before the end, in samples (0 if none)
    bool looping = false;       // end block has loop end + repeat
};
AdpcmLoop AdpcmLoopInfo(const uint8_t* src, size_t bytes);

} // namespace gt4::audio
