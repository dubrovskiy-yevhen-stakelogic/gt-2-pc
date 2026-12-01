#include "game/physics/solver.h"

#include <cstring>
#include <initializer_list>

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/math/raw.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t kCars = 0x6698, kCarStride = 0x10a0, kBlocks = 0xdecc, kBlockStride = 0x4f0;
constexpr uint32_t kOutlineStride = 68;
} // namespace

void SolverGatherCars(uint8_t* c) {
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(Ld(c, 0xf8a0)); ++i) {
        uint8_t* car = c + kCars + i * kCarStride;
        uint8_t* b = c + kBlocks + i * kBlockStride;
        for (uint32_t k = 0; k < 3; ++k) {
            St(b, 4 * k, Ld(car, 0x104 + 4 * k));
            St(b, 12 + 4 * k, Ld(car, 0x648 + 4 * k));
        }
        St(b, 0x20, Ld(car, 0x674));
        St(b, 0x2c, Ld(car, 0x680));
        St(b, 0x1c, Ld(car, 0x670));
        St(b, 0x28, Ld(car, 0x688));
        St(b, 0x18, Ld(car, 0x66c));
        St(b, 0x24, Ld(car, 0x684));
        St(b, 0x30, Ld(car, 0x5ac));
    }
}

void SolverBeginStep(uint8_t* s, uint32_t scale) {
    const uint32_t px = Ld(s, 0x454), py = Ld(s, 0x458), pz = Ld(s, 0x45c), yaw = Ld(s, 0x474);
    const uint32_t vx = Ld(s, 0x460), vy = Ld(s, 0x464), vz = Ld(s, 0x468), w = Ld(s, 0x480);
    const uint32_t started = Ld(s, 0x3ec);
    St(s, 0x4dc, scale);
    St(s, 0x3a0, 0x3f800000u);
    St(s, 0x390, px);
    St(s, 0x394, py);
    St(s, 0x398, pz);
    St(s, 0x39c, yaw);
    St(s, 0x3c4, vx);
    St(s, 0x3c8, vy);
    St(s, 0x3cc, vz);
    St(s, 0x3d0, w);
    for (uint32_t off : {0x434u, 0x438u, 0x440u, 0x43cu, 0x444u, 0x448u, 0x38cu}) St(s, off, 0);
    if (started != 0) {   // 0x0045c718: unaligned 8-byte copy +32 -> +24 per outline point
        for (uint32_t i = 0; i < 8; ++i) std::memmove(s + 24 + kOutlineStride * i, s + 32 + kOutlineStride * i, 8);
        return;
    }
    St(s, 0x3ec, 1);
    uint32_t c0, c1;   // 0x0045c750: $a0 -> c0 (sp+0), $a1 -> c1 (sp+4)
    LibmSinCos(Ld(s, 0x39c), &c0, &c1);
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t o = kOutlineStride * i;
        const uint32_t lx = Ld(s, 8 + o), ly = Ld(s, 12 + o);
        St(s, 24 + o, Add(Sub(Mul(c1, lx), Mul(c0, ly)), Ld(s, 0x390)));
        St(s, 28 + o, Add(Add(Mul(c0, lx), Mul(c1, Ld(s, 12 + o))), Ld(s, 0x394)));
    }
}

} // namespace gt4::game::physics
