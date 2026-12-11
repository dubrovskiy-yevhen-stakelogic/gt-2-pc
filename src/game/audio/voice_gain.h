#pragma once
#include <cstdint>
#include <unordered_map>

#include "game/audio/car_sound.h"

namespace gt2::audio {

// A voice driver that scales the volumes of chosen voices and one-shot samples by a percentage (100 = unchanged)
// before they reach the wrapped driver. A persistent voice is chosen by its handle (the caller's int8_t voice slot),
// a fire-and-forget one-shot (null handle) by its sample address; everything unbound passes through untouched.
// Off by default: only a caller that wants the gains (the live race, RaceAudio::SetPlayerGainEnabled) turns them on,
// so replays and the sound captures keep the volumes the ported routines compute.
class VoiceGainDriver final : public VoiceDriver {
public:
    explicit VoiceGainDriver(VoiceDriver& inner) : inner_(inner) {}

    void BindVoice(const int8_t* handle, unsigned gainPercent) { voiceGains_[handle] = uint16_t(gainPercent); }
    void BindSample(uint16_t address, unsigned gainPercent) { sampleGains_[address] = uint16_t(gainPercent); }
    void Reset() { voiceGains_.clear(); sampleGains_.clear(); }
    void SetEnabled(bool enabled) { enabled_ = enabled; }

    void Play(int8_t* handle, const VoiceRequest& request) override {
        const unsigned gain = !enabled_ ? 100 : handle ? GainOfVoice(handle) : GainOfSample(request.address);
        if (gain == 100) {
            inner_.Play(handle, request);
            return;
        }
        VoiceRequest scaled = request;
        scaled.volumeLeft = Scale(request.volumeLeft, gain);
        scaled.volumeRight = Scale(request.volumeRight, gain);
        inner_.Play(handle, scaled);
    }
    void SetPriority(int8_t* handle, uint8_t priority) override { inner_.SetPriority(handle, priority); }
    void SetPitch(int8_t* handle, uint16_t pitch) override { inner_.SetPitch(handle, pitch); }
    void SetVolume(int8_t* handle, uint16_t left, uint16_t right) override {
        const unsigned gain = enabled_ ? GainOfVoice(handle) : 100;
        if (gain == 100) {
            inner_.SetVolume(handle, left, right);
            return;
        }
        inner_.SetVolume(handle, Scale(left, gain), Scale(right, gain));
    }
    void Release(int8_t* handle) override { inner_.Release(handle); }
    void Detach(int8_t* handle) override { inner_.Detach(handle); }

private:
    unsigned GainOfVoice(const int8_t* handle) const {
        const auto it = voiceGains_.find(handle);
        return it == voiceGains_.end() ? 100 : it->second;
    }
    unsigned GainOfSample(uint16_t address) const {
        const auto it = sampleGains_.find(address);
        return it == sampleGains_.end() ? 100 : it->second;
    }
    static uint16_t Scale(uint16_t volume, unsigned gainPercent) {
        const uint32_t scaled = uint32_t(volume) * gainPercent / 100;
        return uint16_t(scaled > 0x3FFF ? 0x3FFF : scaled);
    }

    VoiceDriver& inner_;
    std::unordered_map<const int8_t*, uint16_t> voiceGains_;
    std::unordered_map<uint16_t, uint16_t> sampleGains_;
    bool enabled_ = false;
};

} // namespace gt2::audio
