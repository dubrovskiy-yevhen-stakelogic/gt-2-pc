#include "game/race/replay_bindings.h"
#include "game/race/audio_trace.h"
#include "game/race/replay_model.h"
#include "game/race/result_bindings.h"
#include "game/race/car_model.h"
#include "game/heap/heap.h"
#include "game/race/model_instance.h"
#include "game/race/model_vertices.h"
#include "game/race/model_update.h"
#include "game/race/car_afterfire.h"
#include "game/race/car_audio_state.h"
#include "game/menu/script_float_remainder.h"
#include "ee/fpu.h"
#include "gt4audio/sddrv.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace gt4::game::race {
uint32_t ReplayBindings::Call(uint32_t fn, std::initializer_list<uint32_t> args) {
    const uint32_t *a = args.begin();
    if (AudioTrace *trace = ActiveAudioTrace(); trace && IsSddrvCode(fn)) // DEV diagnostic (audio_trace.h)
        trace->Line(FormatSddrvCall(fn, a, args.size(), [&](uint32_t at) { return ram_.U32(at); }));
    switch (fn) {
    case 0x55acf0:
        std::memmove(ram_.base + a[0], ram_.base + a[1], 40);
        return 0;
    case 0x55a730: {
        audio::sddrv::SdMem memory(ram_.base);
        audio::sddrv::Driver driver(memory);
        driver.SeqParamsReset(a[0]);
        return 0;
    }
    case 0x4628c8:
        ConstructSoundBank(ram_, a[0]);
        return 0;
    case 0x462900:
        RegisterSoundBank(ram_, a[0], *this);
        return 0;
    case 0x462670:
        LoadSoundInstrument(ram_, a[0], a[1], a[2] != 0, *this);
        return 0;
    case 0x462668:
        return 0; // GTSOUNDINSTRUMENT vf02 is jr ra / nop.
    case 0x391930:
        if (const uint32_t next = ram_.U32(a[0] + 0x20)) {
            ram_.W32(next + 0x10, ram_.U32(a[0] + 0x10) + ram_.U32(a[0] + 0x14));
            ram_.W32(next + 0x18, ram_.U32(next + 0x18) - ram_.U32(a[0] + 0x14));
        }
        return 0;
    case 0x5595c8: {
        audio::sddrv::SdMem memory(ram_.base);
        audio::sddrv::Driver driver(memory);
        driver.EngnRelocate(a[0], a[1]);
        if (memory.bad)
            throw std::logic_error("Invalid native engine sound image");
        return 0;
    }
    case 0x33c3e8:
    case 0x33c3b0:
        SetRaceAudioPaused(ram_, a[0], fn == 0x33c3e8, *this,scratchTop_);
        return 0;
    case 0x55cd18: {
        if (ram_.U32(0x655340))
            throw std::logic_error("Contended course audio lock");
        const auto write = [&](uint32_t core) {
            const uint32_t block = a[0] + 0x2ab0 + 0x1d0 * core;
            ram_.W32(block, ram_.U32(block) | 2);
            ram_.W16(block + 0x18e, static_cast<uint16_t>(a[3]));
            ram_.W16(block + 0x18c, static_cast<uint16_t>(a[2]));
        };
        if (a[1] == 2) {
            write(0);
            write(1);
        } else
            write(a[1]);
        ram_.W32(0x655344, 1);
        return 0;
    }
    case 0x3924d0:
        StartCarAudio(ram_, a[0], *this);
        return 0;
    case 0x392fc8:
        StopCarAudio(ram_, a[0], a[1], *this);
        return 0;
    case 0x462c50:
        StopRaceSound(ram_, a[0], a[1], *this);
        return 0;
    case 0x559808:
    case 0x55a5f0:
    case 0x55a1f8:
    case 0x55a2b8:
    case 0x55b1e0:
    case 0x55c488:
    case 0x559470:
    case 0x559330:
    case 0x559378:
    case 0x559cc8:
    case 0x559b60:
    case 0x559c30: {
        if (ram_.U32(0x655340))
            throw std::logic_error("Contended engine audio lock");
        audio::sddrv::SdMem memory(ram_.base);
        audio::sddrv::Driver driver(memory);
        uint32_t result = 0;
        if (fn == 0x559808)
            result = driver.EnginePlayerAlloc();
        else if (fn == 0x55a5f0)
            result = driver.OneShotAlloc(static_cast<int32_t>(a[0]));
        else if (fn == 0x55c488)
            result = driver.SePoolAlloc();
        else if (fn == 0x55a1f8)
            driver.OneShotInit(a[0], a[1], a[2], a[3], a[4]);
        else if (fn == 0x55b1e0)
            driver.SeStart(a[0], a[1], a[2], a[3]);
        else if (fn == 0x55a2b8) {
            uint32_t words[6];
            for (uint32_t i = 0; i < 6; ++i)
                words[i] = ram_.U32(a[1] + 4 * i);
            driver.OneShotSetParams(a[0], words);
        } else if (fn == 0x559470)
            driver.EnginePlayerInit(a[0], a[1], a[2], static_cast<int32_t>(a[3]));
        else if (fn == 0x559330)
            driver.EnginePlayerStart(a[0]);
        else if (fn == 0x559cc8)
            result = driver.SlotAlloc();
        else if (fn == 0x559b60)
            driver.BankAttach(a[0], a[1]);
        else if (fn == 0x559c30)
            driver.BankSetSpu(a[0], a[1]);
        else
            driver.EnginePlayerStop(a[0]);
        ram_.W32(0x655344, 1); // Original outer lock saves the enabled interrupt state.
        if (memory.bad || driver.unknownCallbacks)
            throw std::logic_error("Unbound engine audio release callback");
        return result;
    }
    case 0x003b76f0: {
        ResultBindings queue(ram_.base, 0);
        return queue.Invoke(fn, args);
    }
    case 0x00498f88:
        UpdateTextureAnimation(ram_, a[0], static_cast<int32_t>(a[1]), a[2]);
        return 0;
    case 0x00390c90:
        UpdateRaceModel(ram_, a[0], *this);
        return 0;
    case 0x003d7540:
        return ee::FpuLt(0, ram_.U32(ram_.U32(a[0] + 4) + 0x590));
    case 0x003d7670:
        return ModelWheelControl(ram_, ram_.U32(a[0] + 4), ram_.S8(a[0] + 12 + a[1]));
    case 0x003d7648: {
        const uint32_t car = ram_.U32(a[0] + 4), wheel = static_cast<uint32_t>(ram_.S8(a[0] + 12 + a[1]));
        const uint32_t blend = ee::FpuAdd(0, ram_.U32(car + 0x554), nullptr);
        const uint32_t left = ee::FpuMul(ram_.U32(car + 0x980 + wheel * 4), blend, nullptr);
        const uint32_t right =
            ee::FpuMul(ram_.U32(car + 0x224 + wheel * 0xec), ee::FpuSub(0x3f800000, blend, nullptr), nullptr);
        return ee::FpuAdd(ee::FpuMul(ee::FpuAdd(left, right, nullptr), 0x3f000000, nullptr), 0x3f000000, nullptr);
    }
    case 0x003d75f0: {
        const uint32_t car = ram_.U32(a[0] + 4), wheel = static_cast<uint32_t>(ram_.S8(a[0] + 12 + a[1]));
        const uint32_t params = ram_.U32(ram_.U32(ram_.U32(car + 8) + 4) + 0x80);
        const uint32_t old = ram_.U32(car + 0x208 + wheel * 0xec);
        const uint32_t value = ee::FpuAdd(
            ee::FpuMul(ee::FpuSub(ram_.U32(car + 0x920 + wheel * 4), old, nullptr), 0, nullptr), old, nullptr);
        return ee::FpuDiv(ee::FpuMul(ee::FpuMul(value, value, nullptr), ram_.U32(params + 0x4c), nullptr),
                          ram_.U32(params + 0x38), nullptr);
    }
    case 0x00390478: {
        ram_.W32(a[0] + 0x1664, 0x844368);
        ram_.W32(a[0] + 0x1660, 0x844368);
        const uint32_t callback = ram_.U32(a[0]), slot = ram_.U32(callback) + 0x10;
        Call(ram_.U32(slot + 4), {callback + static_cast<uint32_t>(ram_.S16(slot))});
        Call(0x450cb8, {a[0] + 24, ram_.U32(a[0])});
        const uint32_t update = ram_.U32(a[0] + 8) + 0x18;
        Call(ram_.U32(update + 4), {a[0] + static_cast<uint32_t>(ram_.S16(update))});
        return 0;
    }
    case 0x003904e8: // vf09 -> 004519a0; a[1] carries the raw f12 argument.
        ram_.W32(a[0] + 0xa8, a[1]);
        return 0;
    case 0x003d6c18:
        AfterfireReset({ram_.base}, a[0]);
        return 0;
    case 0x003d7340:
    case 0x003d7360:
    case 0x003d7380: {
        const uint32_t params = ram_.U32(ram_.U32(a[0] + 4) + 0x10), layout = 0x620478 + 84 * ram_.U8(params + 0x30);
        const int32_t wheel = ram_.S8(a[0] + 12 + a[1]);
        if (wheel >= ram_.U8(layout + 1))
            return 0;
        const uint32_t offset = fn == 0x3d7340 ? 0x2d4 : fn == 0x3d7360 ? 0x2c4 : 0x2dc;
        return ram_.U32(params + offset + 4 * ram_.U8(layout + 0x14 + static_cast<uint32_t>(wheel)));
    }
    case 0x00450cb8: {
        InitCarModelDisplay(ram_, a[0], *this);
        for (uint32_t i = 0; i < 4; ++i) {
            const auto property = [&](uint32_t offset) {
                const uint32_t slot = ram_.U32(a[1]) + offset;
                return Call(ram_.U32(slot + 4), {a[1] + static_cast<uint32_t>(ram_.S16(slot)), i});
            };
            const uint32_t width = property(0x58), radius = property(0x60), inner = property(0x68);
            ram_.W32(a[0] + 0xac + i * 0x38, width);
            ram_.W32(a[0] + 0xb4 + i * 0x38, radius);
            ram_.W32(a[0] + 0xb0 + i * 0x38, ee::FpuSub(radius, inner, nullptr));
            FitModelWheel(ram_, ram_.U32(a[0]), i, width, radius, inner);
        }
        return 0;
    }
    case 0x00450d88:
        InitCarModelDisplay(ram_, a[0], *this);
        return 0;
    case 0x00454b08:
        return FindModelTag(ram_, a[0], a[1]);
    case 0x00454a78:
        return FindModelPartName(ram_, a[0], a[1]);
    case 0x00454650:
        return LayoutModelInstance(ram_, a[0], a[1]);
    case 0x00454698:
        InitModelInstance(ram_, a[0], a[1], a[2], a[3], *this);
        return 0;
    case 0x004547b0:
        BindModelChannels(ram_, a[0], a[1], a[2], a[3]);
        return 0;
    case 0x00457300:
        RunModelPhase(ram_, a[0], a[1], a[2], *this);
        return 0;
    case 0x005fa820:
        if (ram_.U8(a[0] + 0x15) & 1)
            return ram_.U32(a[0] + 0x7c);
        return LayoutModelInstance(ram_, a[0], Call(a[1], {setup::MdlsInstanceSize({ram_.base}, a[0])}));
    case 0x003b0490: {
        physics::GuestRam memory{ram_.base};
        if (!heap::HeapLockFree(memory, heap::kMainHeap))
            throw std::logic_error("Replay model heap is contended");
        const uint32_t allocated = heap::HeapAlloc(memory, heap::kMainHeap, a[0], 16);
        if (!allocated)
            throw std::logic_error("Replay human instance allocation failed");
        return allocated;
    }
    case 0x005fa890:
        if (!(ram_.U8(a[0] + 0x15) & 1)) {
            const uint32_t size = setup::MdlsInstanceSize({ram_.base}, a[0]);
            Call(a[2], {a[1], size});
        }
        return 0;
    case 0x003b04b0:
        return Call(0x575da0, {a[0]});
    case 0x00575da0: {
        physics::GuestRam memory{ram_.base};
        if (!heap::HeapLockFree(memory, heap::kMainHeap))
            throw std::logic_error("Replay model heap is contended");
        heap::HeapFree(memory, heap::kMainHeap, a[0]);
        return 0;
    }
    case 0x00450ae8: {
        const uint32_t source = ram_.U32(a[1]), buffer = a[2], size = ram_.U32(source + 8);
        if (size > 0x96000 || source > 0x2000000 - size || buffer > 0x2000000 - size ||
            (buffer != source && buffer < source + size && source < buffer + size))
            throw std::logic_error("Replay model copy exceeds its pool block or overlaps");
        if (buffer != source)
            ram_.WBlock(buffer, ram_.Ptr(source), size);
        ram_.W32(a[0], buffer);
        physics::GuestRam modelRam{ram_.base};
        std::string why;
        if (!setup::CarModelRelocateAccepts(modelRam, buffer, &why))
            throw std::logic_error("Replay model relocation refused: " + why);
        setup::CarModelRelocate(modelRam, buffer);
        return 0;
    }
    case 0x004638d8:
        return ModelPoolTake(ram_, a[0]);
    case 0x00463908:
        ModelPoolReturn(ram_, a[0], a[1]);
        return 0;
    case 0x003ed848:
        return ReleaseSharedModel(ram_, a[0], a[1]);
    case 0x003ed9f0:
        return ModelPoolTake(ram_, 0x621f58);
    case 0x003eda10:
        if (a[0])
            ModelPoolReturn(ram_, 0x621f58, a[0]);
        return 0;
    case 0x003eda90:
        if (a[0]) {
            if (const uint32_t block = ReleaseSharedModel(ram_, 0x621f78, a[0]))
                ModelPoolReturn(ram_, 0x621f58, block);
        }
        return 0;
    case 0x00450ad0:
        return DetachCarModel(ram_, a[0]);
    case 0x0038fb58:
        ReleaseRaceModel(ram_, a[0], *this);
        return 0;
    case 0x0044f4b0:
        return 0; // Original leaf is jr ra / nop.
    case 0x003b0510:
        return CopyHumanWeights(ram_, a[0], a[1]);
    case 0x003b05b8:
        return CopyHumanChannels(ram_, a[0], a[1]);
    case 0x003b0848:
        return CopyHumanMotion(ram_, a[0], a[1]);
    case 0x00419810:
        return CopyHumanPose(ram_, a[0], a[1]);
    case 0x003b08f8:
        return CopyHumanState(ram_, a[0], a[1]);
    case 0x003b1030:
        ResetHumanInstance(ram_, a[0], *this);
        return 0;
    case 0x003b0f00:
        CreateHumanInstance(ram_, a[0], *this);
        return 0;
    case 0x003b0b20:
        return CopyHumanModel(ram_, a[0], a[1], *this);
    case 0x003b1b88:
        return CopyRaceHumanModel(ram_, a[0], a[1], *this);
    case 0x00358440:
        return RaceClock(ram_, a[0]);
    case 0x00387cf0:
        SetRaceMode(ram_, a[0], a[1]);
        return 0;
    case 0x00389d98:
        StoreExitTime(ram_, a[0]);
        return 0;
    case 0x0033ccf0:
        RequestReplayExit(ram_, a[0]);
        return 0;
    case 0x003bc530:
        if (!RequestLicenseExit(ram_, a[0])) throw std::logic_error("License exit virtual unsupported");
        return 0;
    case 0x003c08c0:
        PrepareReplay(ram_, a[0], a[1], a[2], *this);
        return 0;
    case 0x003c0b30:
        RestoreReplayEntry(ram_, a[0], *this);
        return 0;
    case 0x003466b8:
        return ReplayBuffer(ram_, a[0]);
    case 0x003466d8:
        return ReplayPage(ram_, a[0], a[1]);
    case 0x00346708:
        CopyReplayBuffer(ram_, a[0], a[1]);
        return 0;
    case 0x00346890:
        SelectReplayPage(ram_, a[0], a[1]);
        return 0;
    case 0x00345be0:
        ResetReplayStream(ram_, a[0]);
        return 0;
    case 0x00346b70:
        ResetReplayManager(ram_, a[0]);
        return 0;
    case 0x003b6ae8:
        BindReplayCar(ram_, a[0], a[1]);
        return 0;
    case 0x003bba30:
        InitReplayLaps(ram_, a[0], a[1]);
        return 0;
    case 0x003b4fa0:
        StoreReplayBestLap(ram_, a[0]);
        return 0;
    case 0x003919a8:
        return CopyReplayCurve(ram_, a[0], a[1]);
    case 0x00462cc0:
        return CopyReplaySound(ram_, a[0], a[1], *this);
    case 0x003930d8:
        return CopyReplayCarAudio(ram_, a[0], a[1], *this);
    case 0x003b5070:
        CopyReplayEntry(ram_, a[0], a[1], a[2], *this);
        return 0;
    case 0x003b5020:
        CloneReplayEntryModel(ram_, a[0], a[1], *this);
        return 0;
    case 0x0038fa88:
        return CloneReplayModel(ram_, a[0], a[1], *this);
    case 0x003d5ec0:
        return a[1] == 0x100 ? a[0] + 0x123cc : 0x00622b60;
    case 0x00389628:
        return 0x00622b60;
    case 0x003ea970: // RaceFreeRun::vf72 (time trial): RaceInput 0x100 / 1 (session_freerun.h)
        if (a[1] == 0x100 || a[1] == 1) {   // 0x003ea8c8 / 0x003ea908: alternate set while race +0xf054 or org +0xe0
            const bool alt = ram_.U32(a[0] + 0xf054) != 0 || ram_.U32(ram_.U32(a[0] + 0x6c) + 0xe0) != 0;
            return a[0] + (a[1] == 0x100 ? (alt ? 0xe84cu : 0xe48cu) : (alt ? 0xea2cu : 0xe66cu));
        }
        throw std::logic_error("RaceFreeRun::vf72 with an argument other than 0x100 / 1 (RaceBase::vf72) not bound");
    case 0x00387e08:
        return 0; // Empty RaceBase virtual.
    case 0x0057d788:
        return menu::ScriptFloatRemainder(a[0], a[1]); // fmodf (model expression op 0x84).
    case 0x0055a258:
    case 0x0055bb30:
    case 0x0055b250: {
        audio::sddrv::SdMem memory(ram_.base);
        audio::sddrv::Driver driver(memory);
        if (fn == 0x0055a258)
            driver.OneShotStop(a[0], a[1]);
        else
            driver.SeqStop(a[0], a[1]);
        if (memory.bad || driver.unknownCallbacks)
            throw std::logic_error("Replay audio stop has an unbound release callback");
        return 0;
    }
    default:
        char message[80];
        std::snprintf(message, sizeof message, "Unbound native replay function %08x", fn);
        throw std::logic_error(message);
    }
}
} // namespace gt4::game::race
