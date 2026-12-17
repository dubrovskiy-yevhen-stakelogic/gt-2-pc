// The player's car volume gains (game/audio/voice_gain.h): bound voices and one-shots scale at the wrapped driver,
// unbound voices (the AI cars) and a dropped binding set (replays, the sound captures) keep the original volumes.
#include "game/audio/voice_gain.h"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {

using gt2::audio::VoiceGainDriver;
using gt2::audio::VoiceRequest;

struct Call {
    int kind = 0; // 0 Play, 1 SetPriority, 2 SetPitch, 3 SetVolume, 4 Release, 5 Detach
    int8_t* handle = nullptr;
    uint16_t left = 0, right = 0;
    uint16_t address = 0;
};

struct RecordingDriver final : gt2::audio::VoiceDriver {
    std::vector<Call> calls;
    void Play(int8_t* handle, const VoiceRequest& r) override {
        calls.push_back({0, handle, r.volumeLeft, r.volumeRight, r.address});
        if (handle) *handle = 0;
    }
    void SetPriority(int8_t* handle, uint8_t priority) override { calls.push_back({1, handle, priority, 0, 0}); }
    void SetPitch(int8_t* handle, uint16_t pitch) override { calls.push_back({2, handle, pitch, 0, 0}); }
    void SetVolume(int8_t* handle, uint16_t left, uint16_t right) override { calls.push_back({3, handle, left, right, 0}); }
    void Release(int8_t* handle) override { calls.push_back({4, handle, 0, 0, 0}); }
    void Detach(int8_t* handle) override { calls.push_back({5, handle, 0, 0, 0}); }
};

int checks = 0;

void Check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
    checks++;
}

VoiceRequest Request(uint16_t left, uint16_t right, uint16_t address) {
    VoiceRequest r;
    r.volumeLeft = left;
    r.volumeRight = right;
    r.address = address;
    return r;
}

} // namespace

int main() {
    try {
        int8_t engineHandle = -1, aiHandle = -1;
        constexpr uint16_t kBlowOffAddress = 0x1234, kWallImpactAddress = 0x2345;
        RecordingDriver inner;
        VoiceGainDriver gain(inner);
        gain.BindVoice(&engineHandle, 130);
        gain.BindSample(kBlowOffAddress, 120);

        // A bound voice takes its gain on both channels (engine / exhaust at 130%).
        gain.Play(&engineHandle, Request(4096, 1000, 0x100));
        Check(inner.calls.back().kind == 0 && inner.calls.back().left == 5324 && inner.calls.back().right == 1300,
              "bound voice Play must scale both channels by the bound gain");
        // An unbound voice is the AI cars: unchanged.
        gain.Play(&aiHandle, Request(4096, 1000, 0x100));
        Check(inner.calls.back().left == 4096 && inner.calls.back().right == 1000, "unbound voice Play must pass through");
        // A bound one-shot (null handle) is the blow-off: scaled by its sample address.
        gain.Play(nullptr, Request(1000, 500, kBlowOffAddress));
        Check(inner.calls.back().left == 1200 && inner.calls.back().right == 600, "bound one-shot Play must scale by sample address");
        // An unbound one-shot is the wall impact / start lights: unchanged.
        gain.Play(nullptr, Request(1000, 500, kWallImpactAddress));
        Check(inner.calls.back().left == 1000 && inner.calls.back().right == 500, "unbound one-shot Play must pass through");
        // The volumes clamp at the driver's full scale (0x3FFF).
        gain.Play(&engineHandle, Request(0x3F00, 0x3F00, 0x100));
        Check(inner.calls.back().left == 0x3FFF && inner.calls.back().right == 0x3FFF, "scaled volumes must clamp at 0x3FFF");
        // SetVolume (the persistent voices' per-frame level) takes the same gain.
        gain.SetVolume(&engineHandle, 2000, 1000);
        Check(inner.calls.back().kind == 3 && inner.calls.back().left == 2600 && inner.calls.back().right == 1300,
              "bound voice SetVolume must scale by the bound gain");
        gain.SetVolume(&aiHandle, 2000, 1000);
        Check(inner.calls.back().left == 2000 && inner.calls.back().right == 1000, "unbound voice SetVolume must pass through");
        // A replay (RaceAudio::SetPlayerGainEnabled(false)) drops the bindings: the live race's boosted voices go back to
        // the volumes the ported routines compute, and nothing is left that could scale a replay frame.
        gain.Reset();
        gain.Play(&engineHandle, Request(4096, 1000, 0x100));
        Check(inner.calls.back().left == 4096 && inner.calls.back().right == 1000, "replay Play must pass through");
        gain.SetVolume(&engineHandle, 2000, 1000);
        Check(inner.calls.back().left == 2000 && inner.calls.back().right == 1000, "replay SetVolume must pass through");
        gain.Play(nullptr, Request(1000, 500, kBlowOffAddress));
        Check(inner.calls.back().left == 1000 && inner.calls.back().right == 500, "replay one-shot Play must pass through");
        // The next live race binds them again.
        gain.BindVoice(&engineHandle, 130);
        gain.BindSample(kBlowOffAddress, 120);
        gain.Play(&engineHandle, Request(4096, 1000, 0x100));
        Check(inner.calls.back().left == 5324 && inner.calls.back().right == 1300, "a live race re-binds the gains");
        // A reload drops the bindings too (RaceAudio::Load): stale handles keep the original volumes.
        gain.Reset();
        gain.Play(&engineHandle, Request(4096, 1000, 0x100));
        Check(inner.calls.back().left == 4096 && inner.calls.back().right == 1000, "Play after Reset must pass through");
        gain.Play(nullptr, Request(1000, 500, kBlowOffAddress));
        Check(inner.calls.back().left == 1000 && inner.calls.back().right == 500, "one-shot Play after Reset must pass through");
        // The non-volume calls reach the wrapped driver untouched.
        gain.BindVoice(&engineHandle, 130);
        gain.SetPriority(&engineHandle, 6);
        gain.SetPitch(&engineHandle, 0x1000);
        gain.Release(&engineHandle);
        gain.Detach(&engineHandle);
        Check(inner.calls[inner.calls.size() - 4].kind == 1 && inner.calls[inner.calls.size() - 4].handle == &engineHandle &&
                  inner.calls[inner.calls.size() - 4].left == 6,
              "SetPriority must pass through");
        Check(inner.calls[inner.calls.size() - 3].kind == 2 && inner.calls[inner.calls.size() - 3].left == 0x1000,
              "SetPitch must pass through");
        Check(inner.calls[inner.calls.size() - 2].kind == 4 && inner.calls[inner.calls.size() - 1].kind == 5,
              "Release and Detach must pass through");

        std::printf("%d voice gain checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
