#include "gt4audio/spu.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gt4::audio {

namespace {
constexpr int32_t kFilters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
} // namespace

const std::array<std::array<float, 4>, 256>& InterpolationKernel() {
    // Gaussian fitted to the centre of the hardware kernel (at phase 0 the neighbours weigh ~0.21 of the centre
    // tap): sigma = 0.565 samples. Normalised per phase so DC passes unchanged. UNVERIFIED approximation.
    static const auto table = [] {
        std::array<std::array<float, 4>, 256> t{};
        constexpr double kSigma = 0.565;
        for (int i = 0; i < 256; ++i) {
            const double f = i / 256.0;
            const double d[4] = {1.0 + f, f, 1.0 - f, 2.0 - f};
            double w[4], sum = 0;
            for (int k = 0; k < 4; ++k) {
                w[k] = std::exp(-d[k] * d[k] / (2 * kSigma * kSigma));
                sum += w[k];
            }
            for (int k = 0; k < 4; ++k) t[static_cast<size_t>(i)][static_cast<size_t>(k)] = static_cast<float>(w[k] / sum);
        }
        return t;
    }();
    return table;
}

Spu::Spu() : ram_(kSpuRamSize, 0) {}

bool Spu::Upload(uint32_t address, const uint8_t* data, size_t size) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (address > kSpuRamSize || size > kSpuRamSize - address) return false;
    std::memcpy(ram_.data() + address, data, size);
    return true;
}

Spu::Voice* Spu::Find(VoiceHandle h) {
    if (h < 0) return nullptr;
    const int index = h & 0xff;
    if (index >= kSpuVoices) return nullptr;
    Voice& v = voices_[static_cast<size_t>(index)];
    return v.active && v.generation == static_cast<uint32_t>(h >> 8) ? &v : nullptr;
}
const Spu::Voice* Spu::Find(VoiceHandle h) const { return const_cast<Spu*>(this)->Find(h); }

VoiceHandle Spu::KeyOn(const VoiceParams& p) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int index = -1;
    for (int i = 0; i < kSpuVoices && index < 0; ++i)
        if (!voices_[static_cast<size_t>(i)].active) index = i;
    if (index < 0) {   // steal: lowest priority, then quietest
        for (int i = 0; i < kSpuVoices; ++i) {
            const Voice& v = voices_[static_cast<size_t>(i)];
            if (v.priority > p.priority) continue;
            if (index < 0) { index = i; continue; }
            const Voice& w = voices_[static_cast<size_t>(index)];
            if (v.priority < w.priority || (v.priority == w.priority && v.level < w.level)) index = i;
        }
        if (index < 0) return -1;
    }
    return Start(index, p);
}

VoiceHandle Spu::KeyOnAt(int index, const VoiceParams& p) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (index < 0 || index >= kSpuVoices) return -1;
    return Start(index, p);
}

VoiceHandle Spu::Start(int index, const VoiceParams& p) {
    Voice& v = voices_[static_cast<size_t>(index)];
    const uint32_t generation = (v.generation + 1) & 0x7fffff;
    v = Voice();
    v.generation = generation;
    v.active = true;
    v.priority = p.priority;
    v.start = v.repeat = v.next = p.address & (kSpuRamSize - 1) & ~15u;
    v.pitch = std::min<uint32_t>(p.pitch, 0x3fff);
    v.volL = p.volumeLeft;
    v.volR = p.volumeRight;
    v.adsr1 = p.adsr1;
    v.adsr2 = p.adsr2;
    v.reverb = p.reverb;
    v.phase = Voice::kAttack;
    return static_cast<VoiceHandle>(generation << 8 | static_cast<uint32_t>(index));
}

void Spu::SetReverb(int core, const ReverbSettings& settings) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (core < 0 || core > 1) return;
    Reverb& r = reverb_[core];
    r = Reverb();
    r.settings = settings;
    r.work.assign(std::max<uint32_t>(settings.workBytes / 2, 4), 0);
}

void Spu::SetReverbVolume(int core, int16_t left, int16_t right) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (core < 0 || core > 1) return;
    reverb_[core].settings.outLeft = left;
    reverb_[core].settings.outRight = right;
}

// One step of the SPU reverb unit (public SPU documentation, "SPU Reverb Formula"); 16-bit sample values, volumes
// 1.15 fixed point, register addresses in 8-byte units (4 samples). Adapted from the author's GT2 port (MIT).
void Spu::ReverbTick(Reverb& r, int32_t inLeft, int32_t inRight) {
    const auto& g = r.settings.registers;
    const size_t size = r.work.size();
    auto reg = [&](int i) { return static_cast<int32_t>(static_cast<int16_t>(g[static_cast<size_t>(i)])); };
    auto off = [&](int i) { return static_cast<size_t>(g[static_cast<size_t>(i)]) * 4; };
    auto at = [&](size_t offset, int back) -> int16_t& { return r.work[(r.current + offset + size * 4 - static_cast<size_t>(back)) % size]; };
    auto clamp = [](int32_t v) { return static_cast<int16_t>(std::clamp(v, -0x8000, 0x7fff)); };
    auto mul = [](int32_t a, int32_t b) { return (a * b) >> 15; };
    enum { dAPF1, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, mLSAME, mRSAME, mLCOMB1, mRCOMB1, mLCOMB2, mRCOMB2,
           dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF, dRDIFF, mLAPF1, mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN };
    const int32_t lin = mul(clamp(inLeft), reg(vLIN)), rin = mul(clamp(inRight), reg(vRIN));
    auto reflect = [&](int32_t in, int dst, int src) {
        const int32_t previous = at(off(dst), 1);
        const int32_t t = in + mul(at(off(src), 0), reg(vWALL)) - previous;
        at(off(dst), 0) = clamp(mul(t, reg(vIIR)) + previous);
    };
    reflect(lin, mLSAME, dLSAME);
    reflect(rin, mRSAME, dRSAME);
    reflect(lin, mLDIFF, dRDIFF);
    reflect(rin, mRDIFF, dLDIFF);
    auto side = [&](int c1, int c2, int c3, int c4, int apf1, int apf2, int16_t volume) {
        int32_t o = mul(at(off(c1), 0), reg(vCOMB1)) + mul(at(off(c2), 0), reg(vCOMB2)) + mul(at(off(c3), 0), reg(vCOMB3)) +
                    mul(at(off(c4), 0), reg(vCOMB4));
        for (int stage = 0; stage < 2; ++stage) {
            const int m = stage == 0 ? apf1 : apf2;
            const int32_t v = reg(stage == 0 ? vAPF1 : vAPF2);
            const size_t delayed = (off(m) + size * 4 - (off(stage == 0 ? dAPF1 : dAPF2) % size)) % size;
            o = clamp(o - mul(v, at(delayed, 0)));
            at(off(m), 0) = static_cast<int16_t>(o);
            o = clamp(mul(o, v) + at(delayed, 0));
        }
        return mul(o, volume);
    };
    const int32_t outL = side(mLCOMB1, mLCOMB2, mLCOMB3, mLCOMB4, mLAPF1, mLAPF2, r.settings.outLeft);
    const int32_t outR = side(mRCOMB1, mRCOMB2, mRCOMB3, mRCOMB4, mRAPF1, mRAPF2, r.settings.outRight);
    r.lastOut[0] = r.out[0];
    r.lastOut[1] = r.out[1];
    r.out[0] = static_cast<float>(outL);
    r.out[1] = static_cast<float>(outR);
    r.current = (r.current + 1) % size;
}

// Half-rate unit: input averaged over two frames, output interpolated between steps.
void Spu::ReverbFrame(Reverb& r, float inLeft, float inRight, float* outLeft, float* outRight) {
    if (!r.odd) {
        r.pendingIn[0] = inLeft;
        r.pendingIn[1] = inRight;
        *outLeft = r.out[0];
        *outRight = r.out[1];
    } else {
        ReverbTick(r, static_cast<int32_t>(std::lround((r.pendingIn[0] + inLeft) * 0.5f)),
                   static_cast<int32_t>(std::lround((r.pendingIn[1] + inRight) * 0.5f)));
        *outLeft = (r.lastOut[0] + r.out[0]) * 0.5f;
        *outRight = (r.lastOut[1] + r.out[1]) * 0.5f;
    }
    r.odd = !r.odd;
}

void Spu::KeyOff(VoiceHandle h) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (Voice* v = Find(h)) {
        v->phase = Voice::kRelease;
        v->envCounter = 0;
    }
}

void Spu::Stop(VoiceHandle h) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (Voice* v = Find(h)) v->active = false;
}

void Spu::SetPitch(VoiceHandle h, uint32_t pitch) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (Voice* v = Find(h)) v->pitch = std::min<uint32_t>(pitch, 0x3fff);
}

void Spu::SetVolume(VoiceHandle h, int16_t left, int16_t right) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (Voice* v = Find(h)) {
        v->volL = left;
        v->volR = right;
    }
}

bool Spu::Playing(VoiceHandle h) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return Find(h) != nullptr;
}

int32_t Spu::Envelope(VoiceHandle h) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const Voice* v = Find(h);
    return v ? v->level : -1;
}

bool Spu::EndFlag(VoiceHandle h) const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const Voice* v = Find(h);
    return v ? v->endSeen : true;
}

int Spu::ActiveVoices() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int n = 0;
    for (const Voice& v : voices_) n += v.active ? 1 : 0;
    return n;
}

void Spu::AddSource(SpuSource* s) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (std::find(sources_.begin(), sources_.end(), s) == sources_.end()) sources_.push_back(s);
}

void Spu::RemoveSource(SpuSource* s) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    sources_.erase(std::remove(sources_.begin(), sources_.end(), s), sources_.end());
}

void Spu::DecodeBlock(Voice& v) {
    const uint32_t a = v.next & (kSpuRamSize - 1);
    const uint8_t* b = ram_.data() + a;
    const int shift = b[0] & 15;
    const int filter = std::min(b[0] >> 4, 4);
    const uint8_t flags = b[1];
    int32_t h1 = v.h1, h2 = v.h2;
    const int32_t f0 = kFilters[filter][0], f1 = kFilters[filter][1];
    for (int i = 0; i < 28; ++i) {
        const int32_t t = (((b[2 + i / 2] >> ((i & 1) * 4)) & 15) ^ 8) - 8;
        int32_t s = ((t * 4096) >> (shift > 12 ? 9 : shift)) + ((h1 * f0 + h2 * f1 + 32) >> 6);
        s = std::clamp(s, -32768, 32767);
        v.block[i] = static_cast<int16_t>(s);
        h2 = h1;
        h1 = s;
    }
    v.h1 = h1;
    v.h2 = h2;
    v.blockPos = 0;
    if (flags & 4) v.repeat = a;
    v.next = (a + 16) & (kSpuRamSize - 1);
    if (flags & 1) {
        v.endSeen = true;
        v.next = v.repeat;
        if (!(flags & 2)) v.endAfterBlock = true;   // end without repeat: the voice releases (mutes) here
    }
}

void Spu::StepEnvelope(Voice& v) {
    int rate = 0;
    bool exponential = false, decreasing = false;
    switch (v.phase) {
    case Voice::kAttack: rate = (v.adsr1 >> 8) & 0x7f; exponential = (v.adsr1 & 0x8000) != 0; break;
    case Voice::kDecay: rate = ((v.adsr1 >> 4) & 0xf) * 4; exponential = true; decreasing = true; break;
    case Voice::kSustain:
        rate = (v.adsr2 >> 6) & 0x7f;
        exponential = (v.adsr2 & 0x8000) != 0;
        decreasing = (v.adsr2 & 0x4000) != 0;
        break;
    case Voice::kRelease: rate = (v.adsr2 & 0x1f) * 4; exponential = (v.adsr2 & 0x20) != 0; decreasing = true; break;
    default: return;
    }
    int step = decreasing ? -8 + (rate & 3) : 7 - (rate & 3);
    const int shift = rate >> 2;
    uint32_t cycles = 1u << std::max(0, shift - 11);
    step = step * (1 << std::max(0, 11 - shift));
    if (exponential && !decreasing && v.level > 0x6000) cycles *= 4;
    if (exponential && decreasing) step = (step * v.level) >> 15;
    if (++v.envCounter < cycles) return;
    v.envCounter = 0;
    v.level = std::clamp(v.level + step, 0, 0x7fff);
    if (v.phase == Voice::kAttack && v.level >= 0x7fff) v.phase = Voice::kDecay;
    else if (v.phase == Voice::kDecay && v.level <= static_cast<int32_t>(((v.adsr1 & 0xf) + 1) * 0x800)) v.phase = Voice::kSustain;
    else if (v.phase == Voice::kRelease && v.level <= 0) v.phase = Voice::kOff;
}

void Spu::MixVoices(float* out, size_t frames) {
    const auto& kernel = InterpolationKernel();
    for (int c = 0; c < 2; ++c)
        if (reverb_[c].settings.enabled) wet_[c].assign(frames * 2, 0.0f);
    for (size_t vi = 0; vi < voices_.size(); ++vi) {
        Voice& v = voices_[vi];
        if (!v.active) continue;
        float* wet = v.reverb && reverb_[vi / 24].settings.enabled ? wet_[vi / 24].data() : nullptr;
        const float gl = static_cast<float>(v.volL) / 16384.0f * masterVolume;
        const float gr = static_cast<float>(v.volR) / 16384.0f * masterVolume;
        for (size_t f = 0; f < frames; ++f) {
            StepEnvelope(v);
            if (v.phase == Voice::kOff) break;
            v.counter += v.pitch;
            bool ended = false;
            while (v.counter >= 0x1000) {
                v.counter -= 0x1000;
                if (v.blockPos >= 28) {
                    if (v.endAfterBlock) { ended = true; break; }
                    DecodeBlock(v);
                }
                v.hist[0] = v.hist[1];
                v.hist[1] = v.hist[2];
                v.hist[2] = v.hist[3];
                v.hist[3] = v.block[v.blockPos++];
            }
            if (ended) { v.phase = Voice::kOff; break; }
            const auto& w = kernel[(v.counter >> 4) & 0xff];
            const float s = (w[0] * v.hist[0] + w[1] * v.hist[1] + w[2] * v.hist[2] + w[3] * v.hist[3]) *
                            (static_cast<float>(v.level) / 32768.0f) / 32768.0f;
            out[2 * f] += s * gl;
            out[2 * f + 1] += s * gr;
            if (wet) {
                wet[2 * f] += s * gl * 32768.0f;
                wet[2 * f + 1] += s * gr * 32768.0f;
            }
        }
        if (v.phase == Voice::kOff) v.active = false;
    }
    for (int c = 0; c < 2; ++c) {
        Reverb& r = reverb_[c];
        if (!r.settings.enabled) continue;
        for (size_t f = 0; f < frames; ++f) {
            float l, rr;
            ReverbFrame(r, wet_[c][2 * f], wet_[c][2 * f + 1], &l, &rr);
            out[2 * f] += l / 32768.0f * masterVolume;
            out[2 * f + 1] += rr / 32768.0f * masterVolume;
        }
    }
}

void Spu::Render(float* out, size_t frames) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    size_t done = 0;
    while (done < frames) {
        if (tickPhase_ == 0) {
            for (size_t i = 0; i < sources_.size(); ++i) sources_[i]->Tick();
            tickAcc_ += static_cast<uint64_t>(kOutputRate) * tickDen_;   // frames per tick = rate * den / num
            tickLen_ = static_cast<size_t>(tickAcc_ / tickNum_);
            tickAcc_ -= static_cast<uint64_t>(tickLen_) * tickNum_;
        }
        const size_t n = std::min(frames - done, tickLen_ - tickPhase_);
        MixVoices(out + 2 * done, n);
        for (size_t i = 0; i < sources_.size(); ++i) sources_[i]->Mix(out + 2 * done, n);
        done += n;
        tickPhase_ += n;
        if (tickPhase_ >= tickLen_) tickPhase_ = 0;
    }
}

void Spu::SetTickRate(uint32_t num, uint32_t den) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    tickNum_ = num;
    tickDen_ = den;
}

} // namespace gt4::audio
