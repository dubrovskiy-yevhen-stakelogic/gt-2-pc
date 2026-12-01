#include "game/race/model_update.h"
#include "game/race/model_instance.h"
#include "game/race/car_afterfire.h"
#include "ee/fpu.h"
#include <stdexcept>

namespace gt4::game::race {
namespace {
uint32_t Add(uint32_t a, uint32_t b) {
    return ee::FpuAdd(a, b, nullptr);
}
uint32_t Sub(uint32_t a, uint32_t b) {
    return ee::FpuSub(a, b, nullptr);
}
uint32_t Mul(uint32_t a, uint32_t b) {
    return ee::FpuMul(a, b, nullptr);
}
void CarChannels(const GuestRam &r, uint32_t model, uint32_t instance, uint32_t handle) {
    for (uint32_t i = 0; i < r.U16(model + 0x24); ++i) {
        const uint32_t fn = r.U32(r.U32(instance + 16) + i * 4);
        if (!fn)
            continue;
        uint32_t offset;
        switch (fn) {
        case 0x453498:
            offset = 0x34;
            break;
        case 0x4534a8:
            offset = 0x7c;
            break;
        case 0x4534b8:
            offset = 0x3c;
            break;
        case 0x4534c8:
            offset = 0x40;
            break;
        case 0x4534d8:
            offset = 0x44;
            break;
        case 0x4534e8:
            offset = 0x48;
            break;
        case 0x4534f8:
            offset = 0x5c;
            break;
        case 0x453508:
            offset = 0x60;
            break;
        case 0x453518:
            offset = 0x64;
            break;
        case 0x453528:
            offset = 0x74;
            break;
        case 0x453538:
            offset = 0x78;
            break;
        default:
            throw std::logic_error("Unbound car model channel callback");
        }
        r.W32(r.U32(instance + 12) + 4 * r.U16(r.U32(model + 0x4c) + i * 8 + 6), r.U32(handle + offset));
    }
}
} // namespace
uint32_t ModelWheelControl(const GuestRam &r, uint32_t car, int32_t wheel) {
    const uint32_t type = r.U8(r.U32(car + 16) + 0x1077);
    const int32_t count = type == 4 ? 4 : type == 3 ? 2 : (type == 1 || type == 2 || type == 5 || type == 6) ? 1 : 0;
    if (wheel >= count)
        return 0xbf800000;
    if (type != 4)
        return r.U32(car + 0x698 + static_cast<uint32_t>(wheel) * 4);
    const uint32_t turn = r.U32(car + 0x69c), brake = r.U32(car + 0x698);
    switch (wheel) {
    case 0:
        return ee::FpuLt(turn, 0) ? ee::FpuNeg(turn) : 0;
    case 1:
        return ee::FpuLt(0, turn) ? turn : 0;
    case 2: {
        const uint32_t v = ee::FpuLt(turn, 0) ? Sub(brake, turn) : brake;
        return ee::FpuLt(0x3f800000, v) ? 0x3f800000 : v;
    }
    case 3: {
        const uint32_t v = ee::FpuLt(0, turn) ? Add(brake, turn) : brake;
        return ee::FpuLt(0x3f800000, v) ? 0x3f800000 : v;
    }
    default:
        return 0;
    }
}
void UpdateTextureAnimation(const GuestRam &r, uint32_t texture, int32_t selector, uint32_t dt) {
    const uint32_t header = r.U32(texture + 0x24);
    if (!header || !r.U32(header + 4))
        return;
    for (uint32_t i = 0; i < r.U16(header); ++i) {
        const uint32_t at = r.U32(header + 4) + i * 32;
        if ((selector >= 0 && r.U16(at) != selector) || r.S16(at + 28) > 0)
            continue;
        const uint32_t keys = r.U32(at + 12), mode = r.U16(at + 2), count = r.U16(at + 6);
        uint32_t current = r.U16(at + 16), old = r.U32(at + 20), elapsed = Add(old, dt), steps = 0;
        const auto duration = [&] { return r.U32(keys + current * 8); };
        const auto pause = [&] { r.W16(at + 28, static_cast<uint16_t>(r.U16(at + 28) + 1)); };
        bool finished = false;
        while (ee::FpuLe(ee::FpuAbs(duration()), elapsed)) {
            if (++steps > 1000000)
                throw std::logic_error("Texture animation does not advance");
            elapsed = Sub(elapsed, ee::FpuAbs(duration()));
            current = r.U16(at + 18);
            r.W16(at + 16, static_cast<uint16_t>(current));
            if (mode == 1) {
                if (!current)
                    r.W8(at + 30, 1);
                else if (current == count - 1)
                    r.W8(at + 30, 255);
                r.W16(at + 18, static_cast<uint16_t>(current + r.S8(at + 30)));
            } else if (mode == 0)
                r.W16(at + 18, static_cast<uint16_t>(current == count - 1 ? 0 : current + 1));
            else if (mode == 2) {
                if (current == count - 1) {
                    finished = true;
                    break;
                }
                r.W16(at + 18, static_cast<uint16_t>(current + 1));
            }
            if (ee::FpuLt(duration(), 0))
                pause();
            if (r.S16(at + 28) > 0) {
                elapsed = 0;
                finished = true;
                break;
            }
        }
        while (!finished && ee::FpuLt(elapsed, 0)) {
            if (++steps > 1000000)
                throw std::logic_error("Texture animation does not advance");
            if (ee::FpuLt(duration(), 0) && ee::FpuLt(0, old))
                pause();
            if (r.S16(at + 28) > 0) {
                elapsed = 0;
                break;
            }
            r.W16(at + 18, static_cast<uint16_t>(current));
            if (mode == 1) {
                if (!current)
                    r.W8(at + 30, 255);
                else if (current == count - 1)
                    r.W8(at + 30, 1);
                current = static_cast<uint16_t>(current - r.S8(at + 30));
                r.W16(at + 16, static_cast<uint16_t>(current));
            } else if (mode == 0 || mode == 2) {
                if (mode == 2 && !current) {
                    r.W16(at + 18, 1);
                    break;
                }
                current = static_cast<uint16_t>(!current ? count - 1 : current - 1);
                r.W16(at + 16, static_cast<uint16_t>(current));
            }
            elapsed = Add(elapsed, ee::FpuAbs(duration()));
            old = elapsed;
        }
        r.W32(at + 20, elapsed);
        r.W8(at + 31, 1);
        r.W32(at + 24, Sub(0x3f800000, ee::FpuDiv(ee::FpuMax(elapsed, 0), ee::FpuAbs(duration()), nullptr)));
    }
}
void UpdateCarDisplay(const GuestRam &r, uint32_t handle, uint32_t dt, ReplayExternals &ext) {
    r.W32(handle + 0x34, r.U32(handle + 0x34) + ee::FpuCvtWS(Mul(dt, 0x447a0000)));
    const uint32_t model = r.U32(handle);
    if (!model)
        return;
    const uint32_t body = r.U32(model + 0x18), wheels = r.U32(model + 0x20);
    const auto update = [&](uint32_t instance) {
        if (!instance)
            return;
        const uint32_t object = r.U32(instance);
        CarChannels(r, object, instance, handle);
        RunModelPhase(r, object, 1, instance, ext);
    };
    if (body) {
        update(r.U32(body + 0x7c));
        for (uint32_t i = 0; i < r.U16(body + 0x1e); ++i) {
            if (const uint32_t textures = r.U32(r.U32(body + 0x44) + i * 4))
                for (uint32_t j = 0; j < r.U16(body + 0x1c); ++j)
                    ext.Call(0x498f88, {r.U32(textures + j * 4), 0xffffffff, dt});
        }
    }
    if (wheels) {
        const uint32_t overrideModel = r.U32(handle + 0x5b8);
        update(r.U32((overrideModel ? overrideModel : wheels) + 0x7c));
    }
}
void UpdateRaceModel(const GuestRam &r, uint32_t model, ReplayExternals &ext) {
    constexpr uint32_t dt = 0x3c888888;
    const uint32_t handle = model + 24, callback = r.U32(model);
    const auto property = [&](uint32_t offset, uint32_t wheel) {
        const uint32_t slot = r.U32(callback) + offset;
        return ext.Call(r.U32(slot + 4), {callback + static_cast<uint32_t>(r.S16(slot)), wheel});
    };
    const uint32_t brake = property(0x90, 0), change = Mul(dt, 0x41703d81);
    const uint32_t level = brake ? Add(r.U32(handle + 0x3c), change) : Sub(r.U32(handle + 0x3c), change);
    r.W32(handle + 0x38, brake);
    r.W32(handle + 0x3c, ee::FpuMin(ee::FpuMax(level, 0), 0x3f800000));
    for (uint32_t i = 0; i < 4; ++i) {
        r.W32(handle + 0x4c + i * 4, property(0xc8, i));
        r.W32(handle + 0xbc + i * 0x38, property(0xc0, i));
    }
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t value = property(0xd0, i);
        if (ee::FpuLt(value, 0))
            break;
        r.W32(handle + 0x64 + i * 4, value);
    }
    r.W32(handle + 0x7c, r.U32(model + 0x1680));
    UpdateCarDisplay(r, handle, dt, ext);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t at = model + 0x1678 + i * 4;
        r.W32(at, Add(r.U32(at), dt));
        if (!r.U32(0x621348)) {
            const uint32_t words[] = {0x3ecccccc, 1, 0x3f000000, 0x3e800000, 0x3f666666, 5, 0x3d4ccccc, 0x3d4ccccc};
            for (uint32_t k = 0; k < 8; ++k)
                r.W32(0x844348 + k * 4, words[k]);
            r.W32(0x621348, 1);
        }
        if (ee::FpuLt(r.U32(0x844348 + i * 16), r.U32(at)))
            r.W32(at, Sub(r.U32(at), r.U32(0x844348 + i * 16)));
    }
    const uint32_t slot = r.U32(callback) + 0x18, object = callback + static_cast<uint32_t>(r.S16(slot));
    if (r.U32(slot + 4) == 0x3d6d30)
        AfterfireUpdate({r.base}, object, dt);
    else
        ext.Call(r.U32(slot + 4), {object, dt});
}
} // namespace gt4::game::race
