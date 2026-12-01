#include "game/race/car_audio_spatial.h"
#include "game/race/car_audio_state.h"
#include "game/math/libm.h"
#include "game/physics/engine_sound.h"
#include "game/race/car_afterfire.h"
#include "game/race/params.h"
#include "game/math/vu0_matrix.h"
#include "game/camera/camera_render.h"
#include "ee/fpu.h"
#include "game/race/audio_trace.h"
#include <cstdlib>
#include <stdexcept>
#include <algorithm>

namespace gt4::game::race {
namespace {
uint32_t Mul(uint32_t a, uint32_t b) {
    return ee::FpuMul(a, b, nullptr);
}
uint32_t Add(uint32_t a, uint32_t b) {
    return ee::FpuAdd(a, b, nullptr);
}
uint32_t Sub(uint32_t a, uint32_t b) {
    return ee::FpuSub(a, b, nullptr);
}
uint32_t Div(uint32_t a, uint32_t b) {
    return ee::FpuDiv(a, b, nullptr);
}
constexpr uint32_t one = 0x3f800000;
uint32_t ClampGain(uint32_t value) {
    if (ee::FpuLt(value, 0xbf800000))
        return 0xbf800000;
    return ee::FpuLt(one, value) ? one : value;
}
uint32_t Priority(uint32_t value) {
    if (ee::FpuLt(value, 0))
        value = ee::FpuNeg(value);
    if (ee::FpuLe(one, value))
        return 0x7ffffffe;
    return static_cast<uint32_t>(
        std::min<int32_t>(static_cast<int32_t>(ee::FpuCvtWS(Mul(value, 0x4effffff))), 0x7ffffffe));
}
uint32_t Slew(const GuestRam &ram, uint32_t at, uint32_t target) {
    const uint32_t old = ram.U32(at);
    uint32_t value = ee::FpuLt(old, target) ? Add(old, 0x3ccccccc) : Sub(old, 0x3d4ccccc);
    if (ee::FpuLt(value, target))
        value = target;
    ram.W32(at, value);
    return value;
}
} // namespace
void ResetRaceAudioGain(const GuestRam &ram) {
    ram.W32(0x88f2d8, one);
    ram.W32(0x88f2d4, 0);
    ram.W32(0x88f2d0, one);
    ram.W32(0x6213ec, 0);
    ram.W32(0x6213f0, 0);
}
void SetRaceAudioGainTarget(const GuestRam &ram, uint32_t target, uint32_t seconds) {
    ram.W32(0x88f2d8, target);
    ram.W32(0x88f2d4, Div(Div(Sub(target, ram.U32(0x88f2d0)), 0x42700000), seconds));
}
void FadeRaceAudioIn(const GuestRam &ram, uint32_t seconds) {
    ram.W32(0x88f2d0, 0);
    SetRaceAudioGainTarget(ram, one, seconds);
}
void FadeRaceAudioOut(const GuestRam &ram, uint32_t seconds) {
    SetRaceAudioGainTarget(ram, 0, seconds);
}
void RefreshRaceAudioGainTarget(const GuestRam &ram) {
    const uint32_t target = ram.U32(0x6213f0) ? 0x3e4ccccc : ram.U32(0x6213ec) ? 0x3ee66666 : one;
    SetRaceAudioGainTarget(ram, target, one);
}
void SetRaceAudioAttenuation(const GuestRam &ram, bool second, uint32_t enabled) {
    ram.W32(second ? 0x6213f0 : 0x6213ec, enabled);
    RefreshRaceAudioGainTarget(ram);
}
void UpdateRaceAudioVolume(const GuestRam &ram, uint32_t mode) {
    const uint32_t option = ram.U32(0x622f4c), offset = mode ? 0x38d34 : 0x38d24;
    uint32_t gain =
        Mul(ram.U32(option + offset) ? one : 0, Mul(ee::FpuCvtSW(ram.U32(option + offset + 4)), 0x3c000000));
    const uint32_t step = ram.U32(0x88f2d4), target = ram.U32(0x88f2d8);
    uint32_t current = Add(ram.U32(0x88f2d0), step);
    if (ee::FpuLe(0, step) ? ee::FpuLt(target, current) : ee::FpuLt(current, target))
        current = target;
    ram.W32(0x88f2d0, current);
    ram.W32(0x6213d8, Mul(gain, current));
}

void UpdateRaceAudioFade(const GuestRam &ram, uint32_t race) {
    const uint32_t vt = ram.U32(race + 0x64);
    if (ram.U32(vt + 0x47c) != 0x33fd50 || ram.S16(vt + 0x478) || ram.U32(vt + 0xd4) != 0x387e38 || ram.S16(vt + 0xd0))
        throw std::runtime_error("Race audio fade: unsupported race virtuals");
    const uint32_t manager = race + 128, mvt = ram.U32(manager);
    if (ram.U32(mvt + 0x13c) != 0x373c68 || ram.S16(mvt + 0x138))
        throw std::runtime_error("Race audio fade: unsupported camera switch query");
    const uint32_t factor = Mul(RaceExitFactor(ram, ram.U32(race + 0x6c)), ram.U32(race + 0xcf48));
    uint32_t suppression = Mul(ram.U32(race + 0xcf84), 0x3f000000);
    if (ram.U32(manager + 0xaec))
        suppression = one;
    ram.W32(race + 0xcf84, suppression);
    ram.W32(0x6213e0, Mul(factor, Sub(one, suppression)));
    ram.W32(race + 0xcf88 + 0x1c0, factor);
}
uint32_t RaceAudioCameraAttenuation(const GuestRam &ram,uint32_t manager,uint32_t view) {
    return ram.U32(manager+412u*view+0x148)==2;
}

CarAudioCamera ReadCarAudioCamera(const GuestRam &ram, uint32_t manager, uint32_t entry) {
    if (ram.U32(manager) != 0x67a078)
        throw std::runtime_error("Car audio: unsupported camera manager");
    CarAudioCamera out;
    const uint32_t view = manager + 412 * ram.U32(manager + 0x9bc);
    out.player = ram.U32(view + 16) != 0 && ram.U32(view + 24) == 1 && ram.U32(view + 32) == entry;
    const uint32_t cam = ram.U32(view + 316);
    if (!cam)
        return out;
    const uint32_t vt = ram.U32(cam);
    const auto self = [&](uint32_t offset) {
        return cam + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(vt + offset)));
    };
    out.active = ram.U8(cam + 0x16b);
    for (uint32_t axis = 0; axis < 3; ++axis) {
        const uint32_t slot = 0x20 + 8 * axis;
        if (ram.U32(vt + slot + 4) != 0x379448 + 24 * axis)
            throw std::runtime_error("Car audio: unsupported camera coordinate getter");
        const uint32_t obj = self(slot), first = ram.U32(obj + 16 + 4 * axis);
        const uint32_t delta = Sub(ram.U32(obj + 124 + 4 * axis), first);
        out.position[axis] = Add(first, Mul(delta, 0));
        out.previous[axis] = Add(first, Mul(delta, one));
    }
    const uint32_t typeSelf = self(0xa8);
    switch (ram.U32(vt + 0xac)) {
    case 0x379320:
    case 0x37c9a0:
    case 0x383c48:
        out.type = 3;
        break;
    case 0x37cdc8:
    case 0x382c30:
        out.type = 2;
        break;
    case 0x3833d0:
        out.type = 0;
        break;
    case 0x37ba90: {
        const uint32_t typeVt = ram.U32(typeSelf);
        if (ram.U32(typeVt + 0xbc) != 0x37bb20)
            throw std::runtime_error("Car audio: unsupported onboard view getter");
        const uint32_t modeSelf = typeSelf + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(typeVt + 0xb8)));
        const uint32_t mode = ram.U32(modeSelf + 0x180);
        out.type = mode == 1 || mode == 20   ? 2
                   : mode == 0 || mode == 25 ? 0
                                             : static_cast<uint32_t>(ram.U8(typeSelf + 0x26c) != 0);
        break;
    }
    default:
        throw std::runtime_error("Car audio: unsupported camera type getter");
    }
    switch (ram.U32(vt + 0xc4)) {
    case 0x379338:
    case 0x37c9b8:
    case 0x3833e0:
        out.heading = 0;
        break;
    case 0x37bb28:
        out.heading = ram.U32(self(0xc0) + 0x278);
        break;
    default:
        throw std::runtime_error("Car audio: unsupported camera heading getter");
    }
    out.heading = Mul(out.heading, 0x3c8efa35); // Manager converts the camera's degrees to radians.
    return out;
}

void BuildCarAudioLevels(const GuestRam &ram, uint32_t car, uint32_t viewType, uint32_t doppler, uint32_t params,
                         uint32_t scratch) {
    const uint32_t spec = ram.U32(car + 0x10);
    const auto preset = [&](uint32_t index) { return ram.U32(0x845a10 + 4 * (viewType * 24 + index)); };
    const game::GuestWords words{&ram,
                                 [](const void *p, uint32_t a) { return static_cast<const GuestRam *>(p)->U32(a); }};
    const uint32_t rpm = ee::FpuCvtSW(ram.U16(scratch));
    const uint32_t mount = ram.U8(spec + 0x10d2);
    ram.W32(params + 0x40, (mount == 4 ? 1 : mount) - 1);
    ram.W32(params + 0x44, 1);
    ram.W32(params + 0x48, 2);
    ram.W32(params + 0x4c, Mul(Mul(preset(0), ee::FpuCvtSW(ram.U8(car + 0x708))), 0x3c800000));
    ram.W32(params + 0x50, doppler);
    ram.W32(params + 0x54, rpm);
    ram.W32(params + 0x64, Mul(Mul(preset(2), ee::FpuCvtSW(ram.U8(car + 0x70a))), 0x3c000000));
    ram.W32(params + 0x68, Div(ee::FpuCvtSW(ram.U16(car + 0x5fc)), 0x45c00000));
    uint32_t level = PhysDrivetrainSound(ram.Ptr(car), ram.Ptr(spec), ram.Ptr(0x843680), ram.Ptr(scratch + 4), words);
    ram.W32(params + 0x6c, Mul(preset(4), level));
    ram.W32(params + 0x70, Mul(doppler, ram.U32(scratch + 4)));
    ram.W32(params + 0x74, Mul(Mul(preset(1), ee::FpuCvtSW(ram.U8(car + 0x709))), 0x3c800000));
    ram.W32(params + 0x78, doppler);
    ram.W32(params + 0x7c, rpm);
    level = PhysWindSound(ram.Ptr(car), ram.Ptr(spec), ram.Ptr(0x843648), ram.Ptr(scratch + 4), words);
    ram.W32(params + 0x80, Mul(preset(7), level));
    ram.W32(params + 0x84, Mul(doppler, ram.U32(scratch + 4)));
    level = PhysRoadSound(ram.Ptr(car), ram.Ptr(spec), ram.Ptr(0x843630), ram.Ptr(scratch), words);
    ram.W32(params + 0x58, Mul(preset(8), level));
    ram.W32(params + 0x5c, doppler);
    ram.W32(params + 0x60, ee::FpuCvtSW(ram.U16(scratch)));
    ram.W32(params + 0x88, 0);
    ram.W32(params + 0x8c, doppler);
    // 0057fb50 is the soft float-to-double helper: exponent-zero inputs become signed zero.
    ram.W32(params + 0x90, viewType == 0 && (ram.U32(car + 0x5e0) & 0x7f800000) != 0 ? one : 0);
    ram.W32(params + 0x94, one);
}
void BuildCarAudioTransients(const GuestRam &ram, uint32_t entry, uint32_t viewType, bool replay, uint32_t params,
                             uint32_t clock) {
    const uint32_t car = ram.U32(entry + 0x18), spec = ram.U32(car + 0x10);
    const auto preset = [&](uint32_t index) { return ram.U32(0x845a10 + 4 * (viewType * 24 + index)); };
    for (uint32_t off : {0x2b0u, 0x2b4u, 0x2b8u, 0x2c0u, 0x2c4u})
        ram.W32(params + off, 0);
    const uint32_t side = ConsumeCarAfterfireSound(physics::GuestRam{ram.base}, entry, clock);
    if (side)
        ram.W32(params + 0x2bc + 4 * side, 0x40400000);
    uint32_t peak = 0;
    if (viewType == 0) {
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t w = car + 0x164 + 236 * i, surface = ram.U8(w + 0x89);
            uint32_t value = 0;
            if (surface != 1 && surface != 10 && surface != 11 && surface != 2 && surface != 3 && surface != 4 &&
                surface != 6 && surface != 13 && surface != 14 && ram.U8(w + 0xdc) == 2) {
                value = ee::FpuNeg(ram.U32(w + 0xd8));
                if (ee::FpuLt(value, 0x3f000000))
                    value = 0;
                else if (ee::FpuLt(one, value))
                    value = one;
            }
            peak = ee::FpuMax(peak, value);
        }
        peak = Mul(peak, Mul(preset(15), 0x40200000));
    }
    ram.W32(params + 0x2bc, peak);
    ram.W32(params + 0x2c8, viewType == 0 && ram.U8(spec + 0x32) == 3 ? ram.U32(car + 0x78c) : 0);
    ram.W32(params + 0x2a0, Mul(preset(3), ram.U32(car + 0x608)));
    for (uint32_t i = 0; i < 3; ++i)
        ram.W32(params + 0x2a4 + 4 * i, 0);
    if (ram.U32(params) && !replay) {
        const int32_t category = ram.S8(car + 0x710);
        const uint32_t gain = Mul(ram.U32(car + 0x70c), ram.U32(0x8436a4));
        // 00350500 -> 00350468 outputs are visible in the producer's local frame.
        ram.W32(params + 0x2e8, one);
        ram.W32(params + 0x2ec, static_cast<uint32_t>(category));
        ram.W32(params + 0x2f0, static_cast<uint32_t>(ram.S8(car + 0x711)));
        if (category == 2)
            ram.W32(car + 0x70c, 0);
        if (category >= 0 && category < 3)
            ram.W32(params + 0x2a4 + 4 * category, Mul(preset(5), gain));
    }
}

void PrepareCarAudioParameters(const GuestRam &ram, Vu0Regs &vu, uint32_t entry, uint32_t manager, bool replay,
                               uint32_t params, uint32_t clock) {
    const uint32_t car = ram.U32(entry + 0x18), spec = ram.U32(car + 0x10);
    const auto camera = ReadCarAudioCamera(ram, manager, entry);
    const LerpParamSpec positions[] = {{0x344798, 0x8a4, 0x888}, {0x3447f8, 0x8a8, 0x88c}, {0x344828, 0x8ac, 0x890}};
    uint32_t current[4] = {}, transformed[4];
    for (uint32_t i = 0; i < 3; ++i)
        current[i] = RaceLerpParam(ram.Ptr(car), 0, positions[i]);
    current[3] = one;
    Vu0MatTransformPoint(vu, transformed, current);
    uint32_t doppler = one;
    if (camera.active) {
        uint32_t n[3];
        for (uint32_t i = 0; i < 3; ++i)
            n[i] = Sub(current[i], camera.position[i]);
        uint32_t length = ee::FpuSqrt(Add(Add(Mul(n[0], n[0]), Mul(n[1], n[1])), Mul(n[2], n[2])), nullptr);
        if (ee::FpuEq(length, 0))
            length = one;
        uint32_t cameraTerm[3], carTerm[3];
        for (uint32_t i = 0; i < 3; ++i) {
            n[i] = Div(n[i], length);
            cameraTerm[i] = Mul(n[i], Sub(camera.position[i], camera.previous[i]));
            const uint32_t old =
                RaceLerpParamFromSettings(ram.Ptr(car), ram.Ptr(ram.U32(car + 4) + 0xcbf8), positions[i]);
            carTerm[i] = Mul(n[i], Sub(current[i], old));
        }
        doppler = Div(Add(Add(Add(cameraTerm[0], cameraTerm[1]), cameraTerm[2]), 0x40b0c5f8),
                      Add(Add(Add(carTerm[0], carTerm[1]), carTerm[2]), 0x40b0c5f8));
    }
    uint32_t type = 4;
    if (static_cast<int32_t>(camera.type) >= 0 && camera.type < 2) {
        type = camera.player ? 0 : 1;
        if (camera.player)
            std::memcpy(transformed, ram.Ptr(0x6a2580), 16);
    } else if (camera.type == 2)
        type = camera.player ? 2 : 3;
    ram.W32(params, camera.player);
    ram.W16(params + 0x2e0, ram.U16(car + 0x5fe));
    ram.W32(params + 0x2e4, 0);
    for (uint32_t i = 0; i < 3; ++i) {
        uint32_t point[4];
        std::memcpy(point, transformed, 16);
        if (type == 0) {
            constexpr uint32_t shifts[] = {0xbfa00000, 0xbc23d70a, 0x3fa00000};
            point[2] = Add(point[2], shifts[i]);
            const uint32_t angle = ee::FpuNeg(camera.heading), co = LibmCos(angle), si = LibmSin(angle);
            const uint32_t x = point[0], z = point[2];
            point[0] = Sub(Mul(x, co), Mul(z, si));
            point[2] = Add(Mul(x, si), Mul(z, co));
        }
        ram.WBlock(params + 0x10 + 16 * i, point, 16);
    }
    BuildCarAudioLevels(ram, car, type, doppler, params, params + 0x2e0);
    // 0034fed0 saved producer s0 (frame+0x2e4) at frame-0x40. The later 00360028
    // reuses that word as its pitch local; a closed physics gate leaves it untouched.
    ram.W32(params - 64, params + 0x2e4);
    BuildCarAudioTransients(ram, entry, type, replay, params, clock);
    const GuestWords words{&ram, [](const void *p, uint32_t a) { return static_cast<const GuestRam *>(p)->U32(a); }};
    const uint32_t specEntry = 0x620478 + 84u * ram.U8(spec + 0x30);
    const uint32_t t = Add(0, ram.U32(car + 0x554)), inv = Sub(one, t);
    constexpr uint32_t offsets[] = {0xc4, 0xcc, 0xd4, 0xdc, 0xfc, 0xe4, 0x104, 0x10c, 0x114, 0xec, 0xf4};
    constexpr uint32_t presets[] = {11, 9, 10, 14, 6, 13, 6, 6, 6, 14, 14};
    for (uint32_t wheel = 0; wheel < 4; ++wheel) {
        const uint32_t index = static_cast<uint32_t>(static_cast<int32_t>(ram.S8(specEntry + 76 + wheel)));
        uint32_t point[4] = {
            Add(Mul(ram.U32(car + 0x950 + 12 * index), t), Mul(ram.U32(car + 0x7b8 + 52 * index), inv)),
            Add(Mul(ram.U32(car + 0x954 + 12 * index), t), Mul(ram.U32(car + 0x1f0 + 236 * index), inv)),
            Add(Mul(ram.U32(car + 0x958 + 12 * index), t), Mul(ram.U32(car + 0x7c0 + 52 * index), inv)), one};
        Vu0MatTransformPoint(vu, transformed, point);
        ram.WBlock(params + 0xa0 + 128 * wheel, transformed, 16);
        for (uint32_t channel = 0; channel < 11; ++channel) {
            const uint32_t out = params + 128 * wheel + offsets[channel];
            ram.W32(out, 0);
            ram.W32(out + 4, doppler);
            PhysWheelSoundParameters(ram.Ptr(car), ram.Ptr(spec), ram.Ptr(0x843660), wheel, channel,
                                     ram.U32(0x845a10 + 4 * (type * 24 + presets[channel])), doppler, ram.Ptr(out),
                                     ram.Ptr(out + 4), ram.Ptr(params - 64), words);
        }
    }
}

void UpdateCarAudio(const GuestRam &ram, Vu0Regs &vu, uint8_t *scratchpad, uint8_t *vuData, uint32_t tid,
                    uint32_t entry, uint32_t manager, bool replay, uint32_t scratchTop, uint32_t clock,
                    ReplayExternals &ext) {
    const uint32_t params = scratchTop - 0x3c0, sound = entry + 0x2900;
    if (AudioTrace *trace = ActiveAudioTrace(); trace && std::getenv("GT4_AUDIO_TRACE_PARAMS")) // DEV diagnostic
        trace->Line(FormatCarAudioInputs([&](uint32_t at) { return ram.U32(at); }, entry, manager));
    ram.W32(params + 8, one);
    if (!ReadCarAudioCamera(ram, manager, entry).active) {
        StopCarAudio(ram, sound, 0, ext);
        StartCarAudio(ram, sound, ext);
    }
    if (ram.S32(manager + 0x9b8) >= 2 && ram.S32(entry + 0x14) < ram.S32(manager + 0x9b8)) {
        uint32_t view = ram.U32(entry + 0x14);
        Vu0MatSelectContext(vu, scratchpad, 0);
        Vu0MatIdentity(vu, scratchpad);
        if (static_cast<int32_t>(view) != ram.S16(manager + 412 * view + 28)) {
            if (static_cast<int32_t>(view) == ram.S16(manager + 28))
                view = 0;
            else if (static_cast<int32_t>(view) == ram.S16(manager + 440))
                view = 1;
        }
        ram.W32(manager + 0x9bc, view);
        const uint32_t vt = ram.U32(manager);
        if (ram.U32(vt + 0x1c) != 0x373548 || ram.S16(vt + 0x18) != 0)
            throw std::runtime_error("Car audio: unsupported camera matrix getter");
        const physics::GuestRam guest{ram.base, scratchpad};
        camera::Cam context(guest, vu, vuData, tid);
        try {
            camera::ViewMatrix(context, manager);
        } catch (const camera::CamRefusal &e) {
            throw std::runtime_error(e.why);
        }
    }
    PrepareCarAudioParameters(ram, vu, entry, manager, replay, params, clock);
    if (AudioTrace *trace = ActiveAudioTrace(); trace && std::getenv("GT4_AUDIO_TRACE_PARAMS")) // DEV diagnostic
        trace->Line(FormatCarAudioParams([&](uint32_t at) { return ram.U32(at); }, params));
    CarAudioFrame(ram, sound, params, params, ext);
}

void CarAudioFrame(const GuestRam &ram, uint32_t self, uint32_t params, uint32_t scratchTop, ReplayExternals &ext) {
    const uint32_t sp = scratchTop - 240, rev = ram.U32(params + 4);
    ram.W32(sp + 0x48, rev);
    uint32_t common =
        Mul(Mul(Mul(ram.U32(0x6213d8), ram.U32(0x6213dc)), ram.U32(0x88f2d0)), SoundVolume(ram, ram.U32(0x6518c8), 2));
    common = Mul(common, ram.U32(0x6213e0));
    const uint32_t overall = Mul(common, ram.U32(params + 8));
    const uint32_t stateOffsets[] = {0x14, 0x3f4, 0x2b8}, micIds[] = {0, 2, 1};
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t gain = SpatializeRaceSound(ram, params + 16 + 16 * ram.U32(params + 0x40 + 4 * i),
                                                  self + stateOffsets[i], sp + 4 * i, sp + 16 + 4 * i, micIds[i], sp);
        ram.W32(sp + 32 + 4 * i, gain);
        ram.W32(sp + 48 + 4 * i, ClampGain(Mul(gain, overall)));
    }
    const auto engine = [&](uint32_t player, uint32_t input, uint32_t mic) {
        const uint32_t gain = Mul(ram.U32(sp + 48 + 4 * mic), ram.U32(input));
        const auto volume = [&](uint32_t p) {
            return static_cast<uint16_t>(std::clamp<int32_t>(
                static_cast<int32_t>(ee::FpuCvtWS(Mul(Mul(ram.U32(p), gain), 0x467ffc00))), -16383, 16382));
        };
        ram.W16(player + 0x4c, volume(sp + 4 * mic));
        ram.W16(player + 0x4e, volume(sp + 16 + 4 * mic));
        ram.W32(player + 0x40,
                static_cast<uint32_t>(std::clamp<int32_t>(
                    static_cast<int32_t>(ee::FpuCvtWS(Mul(ram.U32(input + 4), 0x45800000))), 0, 0x3fff)));
        ram.W32(player + 0x3c, Priority(gain));
        ram.W32(player + 0x50, rev);
        ram.W32(player + 0x48,
                static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ee::FpuCvtWS(ram.U32(input + 8))))));
    };
    engine(ram.U32(self + 0x28), params + 0x4c, 0);
    engine(ram.U32(self + 0x2c), params + 0x58, 0);
    const auto play = [&](uint32_t sound, uint32_t gain, uint32_t pitch, uint32_t left, uint32_t right) {
        PlayRaceSound(ram, sound, Priority(gain), rev, 0x40, Mul(left, gain), Mul(right, gain), pitch, sp, ext);
    };
    for (uint32_t i = 0; i < 2; ++i)
        play(self + 0x278 + 32 * i, Mul(ram.U32(sp + 48), ram.U32(params + 0x64 + 8 * i)),
             ram.U32(params + 0x68 + 8 * i), ram.U32(sp), ram.U32(sp + 16));
    engine(ram.U32(self + 0x2cc), params + 0x74, 2);
    ram.W32(sp + 56, Mul(ram.U32(sp + 56), ram.U32(params + 0x74))); // Burst table also sees the exhaust-scaled gain.
    for (uint32_t i = 0; i < 3; ++i)
        play(self + 0x408 + 32 * i,
             Slew(ram, self + 0x468 + 4 * i, Mul(ram.U32(sp + 52), ram.U32(params + 0x80 + 8 * i))),
             ram.U32(params + 0x84 + 8 * i), ram.U32(sp + 4), ram.U32(sp + 20));
    for (uint32_t group = 0; group < 4; ++group) {
        const uint32_t gain = SpatializeRaceSound(ram, params + 0xa0 + 0x80 * group, self + 0x474 + 0x1a0 * group,
                                                  sp + 0x40, sp + 0x44, 2, sp);
        const uint32_t level = Mul(ClampGain(Mul(gain, overall)), common);
        for (uint32_t i = 0; i < 11; ++i) {
            if (!ram.U8(0x88f2c0 + i))
                continue;
            const uint32_t input = params + 0xa0 + 0x80 * group + 0x24 + 8 * i;
            uint32_t effect = Mul(level, ram.U32(input));
            if (i >= 3)
                effect = Slew(ram, self + 0x5e8 + 0x1a0 * group + 4 * i, effect);
            play(self + 0x488 + 0x1a0 * group + 32 * i, effect, ram.U32(input + 4), ram.U32(sp + 0x40),
                 ram.U32(sp + 0x44));
        }
    }
    for (uint32_t i = 0; i < 11; ++i) {
        const uint32_t trigger = ram.U32(params + 0x2a0 + 4 * i), mic = ram.U32(0x621418 + 8 * i + 4);
        if (!ee::FpuLe(ram.U32(0x6213e4), trigger))
            continue;
        const uint32_t gain = Mul(trigger, ram.U32(sp + 48 + 4 * mic));
        if (ee::FpuEq(gain, 0))
            continue;
        // 00392eb8: transient auto-free sound and descriptor in its 112-byte frame.
        const uint32_t burst = sp - 112, id = ram.U32(0x621418 + 8 * i);
        const uint32_t packed = ram.U32(ram.U32(0x623a74) + 20 + 8 * ram.U32(0x623a7c + 8 * id));
        const uint32_t descriptor[] = {ram.U32(0x8485c0 + 0x24 * (packed >> 24) + 0x20), (packed >> 16) & 255,
                                       (packed >> 8) & 255, packed & 255};
        for (uint32_t j = 0; j < 4; ++j) {
            ram.W32(burst + 4 * j, descriptor[j]);
            ram.W32(burst + 32 + 4 * j, descriptor[j]);
        }
        ram.W32(burst + 16, 1);
        ram.W32(burst + 20, 0);
        ram.W32(burst + 24, 0);
        ram.W32(burst + 28, ~0u);
        PlayRaceSound(ram, burst, Priority(gain), 0, 0x40, Mul(ram.U32(sp + 4 * mic), gain),
                      Mul(ram.U32(sp + 16 + 4 * mic), gain), one, burst, ext);
    }
}
void ConfigureRaceMicrophones(const GuestRam &ram) {
    const uint32_t mode = ram.U32(0x6518c8);
    if (mode >= 3)
        throw std::logic_error("Unsupported sound output mode for race microphones");
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t self = 0x621350 + 0x2c * i, parameters = 0x6a0250 + 24 * mode + 8 * i;
        ram.W32(self + 0x20, 1);
        ram.W32(self + 0x24, ram.U32(parameters));
        ram.W32(self + 0x28, ram.U32(parameters + 4));
    }
    ram.W32(0x6213d4, mode);
}
void DirectivityMicrophone(const GuestRam &ram, uint32_t mic, uint32_t position, uint32_t distance, uint32_t gain,
                           uint32_t left, uint32_t right) {
    const uint32_t x = ram.U32(position), z = ram.U32(position + 8), xx = Mul(x, x);
    uint32_t d = ee::FpuSqrt(Add(xx, Mul(z, z)), nullptr);
    ram.W32(distance, d);
    if (ee::FpuLt(d, 0x3e800000)) {
        const uint32_t shifted = Add(Sub(z, 0x3e800000), d);
        d = ee::FpuSqrt(Add(xx, Mul(shifted, shifted)), nullptr);
        ram.W32(distance, d);
    }
    uint32_t attenuation;
    if (!ram.U32(mic + 0x20))
        attenuation = Div(0x42000000, d);
    else {
        uint32_t excess = Sub(d, ram.U32(mic + 0x28));
        if (!ee::FpuLt(0, excess))
            excess = 0;
        attenuation = Div(one, Add(Mul(excess, ram.U32(mic + 0x24)), one));
    }
    ram.W32(gain, Mul(one, attenuation));
    uint32_t angle = Mul(Add(Div(x, ram.U32(distance)), one), 0x3f490fda);
    if (ee::FpuLt(angle, 0))
        angle = 0;
    if (ee::FpuLe(0x3fc90fda, angle))
        angle = 0x3fc90fda;
    ram.W32(left, LibmCos(angle));
    ram.W32(right, LibmSin(angle));
}
uint32_t SpatializeRaceSound(const GuestRam &ram, uint32_t position, uint32_t state, uint32_t left, uint32_t right,
                             uint32_t microphone, uint32_t scratchTop) {
    const uint32_t sp = scratchTop - 64;
    ram.W32(sp, 0);
    ram.W32(sp + 4, 0);
    DirectivityMicrophone(ram, 0x621350 + 0x2c * microphone, position, sp + 4, sp, left, right);
    const uint32_t distance = ram.U32(sp + 4), z = Div(ram.U32(position + 8), distance),
                   x = Div(ram.U32(position), distance);
    ram.W32(state + 8, ram.U32(position + 4));
    ram.W32(state + 12, z);
    ram.W32(state + 4, x);
    bool l = ram.U8(state) != 0, r = ram.U8(state + 1) != 0;
    if (ee::FpuLt(z, 0)) {
        if (ee::FpuLe(0, x))
            l = r;
        else
            r = l;
    } else {
        if (ee::FpuLe(0, x))
            l = !r;
        else
            r = !l;
    }
    ram.W8(state, static_cast<uint8_t>(l));
    ram.W8(state + 1, static_cast<uint8_t>(r));
    if (l)
        ram.W32(left, ee::FpuNeg(ram.U32(left)));
    if (r)
        ram.W32(right, ee::FpuNeg(ram.U32(right)));
    return ram.U32(sp);
}
} // namespace gt4::game::race
