#include "gt4audio/adpcm.h"

namespace gt4::audio {

namespace {
// Prediction filter pairs in 1/64 units.
constexpr int32_t kFilters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
} // namespace

bool DecodeAdpcm(const uint8_t* src, size_t blocks, AdpcmState* state, std::vector<int16_t>* out) {
    int32_t h1 = state->h1, h2 = state->h2;
    out->reserve(out->size() + blocks * kAdpcmBlockSamples);
    bool ok = true;
    for (size_t b = 0; b < blocks; ++b, src += kAdpcmBlockBytes) {
        const int shift = src[0] & 15;
        const int filter = src[0] >> 4;
        if (filter > 4 || shift > 12) {
            ok = false;
            break;
        }
        const int32_t f0 = kFilters[filter][0], f1 = kFilters[filter][1];
        for (size_t i = 0; i < kAdpcmBlockSamples; ++i) {
            const int nibble = (src[2 + i / 2] >> ((i & 1) * 4)) & 15;
            const int32_t t = (nibble ^ 8) - 8;   // sign-extend 4 bits
            int32_t s = ((t * 4096) >> shift) + ((h1 * f0 + h2 * f1 + 32) >> 6);
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out->push_back(static_cast<int16_t>(s));
            h2 = h1;
            h1 = s;
        }
    }
    state->h1 = h1;
    state->h2 = h2;
    return ok;
}

size_t AdpcmSampleEnd(const uint8_t* src, size_t limit) {
    for (size_t pos = 0; pos + kAdpcmBlockBytes <= limit; pos += kAdpcmBlockBytes) {
        if (src[pos + 1] & kFlagLoopEnd) return pos + kAdpcmBlockBytes;
    }
    return limit;
}

AdpcmLoop AdpcmLoopInfo(const uint8_t* src, size_t bytes) {
    AdpcmLoop loop;
    if (bytes < kAdpcmBlockBytes) return loop;
    for (size_t pos = 0; pos + kAdpcmBlockBytes <= bytes; pos += kAdpcmBlockBytes) {
        if (src[pos + 1] & kFlagLoopStart) loop.startSample = static_cast<uint32_t>(pos / kAdpcmBlockBytes * kAdpcmBlockSamples);
    }
    loop.looping = (src[bytes - kAdpcmBlockBytes + 1] & 3) == 3;
    return loop;
}

} // namespace gt4::audio
