#include "game/race/car_afterfire.h"

#include "ee/fpu.h"
#include "game/menu/rng.h"
#include <stdexcept>

namespace gt4::game::race {

namespace {
using gt4::game::physics::GuestRam;
using namespace gt4::ee;

constexpr uint32_t kGlobalRng = 0x00874d50u;      // 0x00579330 state word used by 0x00579358
constexpr uint32_t kVtRaceCarModel = 0x0067de00u;  // vf41 0x00390898 (+0x14c), vf03 0x00390c90 (+0x1c)
constexpr uint32_t kVtAfterfire = 0x00682f98u;     // vf03 0x003d6d30 (+0x1c), vf 0x003d6f30 latch read
constexpr uint32_t kDt = 0x3c888888u;              // 1/60, f12 at 0x00390e3c
constexpr uint32_t kOne = 0x3f800000u;
constexpr uint32_t kTenth = 0x3dccccccu;           // 0.099999994
constexpr uint32_t kAfterBase = 0x3f4ccccc;        // 0.79999995 (lui 0x3f4c / ori 0xcccc at 0x003d6ec4)

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }

// 0x003d6d18: 0x00578598(afterfire + 0x68)
uint32_t OwnRandom(const GuestRam& g, uint32_t obj) {
    uint32_t s = g.U32(obj + 0x68);
    const uint32_t f = gt4::game::menu::RngFloat01(&s);
    g.SetU32(obj + 0x68, s);
    return f;
}

// RaceCarModel vf41 0x00390898: 0x00450fb0(model + 0x18) -> section word +0x38
uint32_t ModelAfterfireSection(const GuestRam& g, uint32_t model) {
    const uint32_t p = g.U32(model + 0x18);
    if (!p) return 0;
    const uint32_t q = g.U32(p + 0x10);
    return q ? g.U32(q + 0x38) : 0;
}

bool Fail(std::string* why, const char* s) {
    if (why) *why = s;
    return false;
}
}  // namespace

void AfterfireUpdate(const GuestRam& g, uint32_t obj, uint32_t dt) {
    const uint32_t car = g.U32(obj + 4);
    if (!car) return;
    // 0x003f33a8(car)
    const uint32_t level = g.U8(car + 0x6c4) == 1 ? g.U32(g.U32(car + 0x10) + 0x10dc) : 0u;
    const bool above = FpuLt(kTenth, level);
    bool launch = above && g.U32(obj + 0x60) == 0;
    g.SetU32(obj + 0x60, above ? 1u : 0u);
    if (launch && FpuLt(level, OwnRandom(g, obj))) launch = false;
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t s = obj + 0x10 + 20 * k;
        if (g.U32(s + 0x10) != 0) {
            const uint32_t ph = Add(g.U32(s + 0), Mul(dt, g.U32(s + 0x0c)));
            g.SetU32(s + 0, ph);
            if (FpuLt(kOne, ph)) {
                g.SetU32(s + 0, 0);
                g.SetU32(s + 0x10, 0);
            }
        } else if (launch) {
            g.SetU32(s + 0x10, 1);
            const uint32_t rate = FpuDiv(kOne, Add(Mul(OwnRandom(g, obj), kTenth), kTenth), nullptr);
            g.SetU32(s + 0x0c, rate);
            const uint32_t r1 = OwnRandom(g, obj);
            g.SetU32(s + 0, Mul(FpuNeg(g.U32(s + 0x0c)), Add(Mul(r1, 0x3ca3d70au), 0x3c23d70au)));
            g.SetU32(s + 8, Mul(OwnRandom(g, obj), 0x43b40000u));
            g.SetU32(s + 4, Add(Mul(OwnRandom(g, obj), 0x3eccccccu), kAfterBase));   // 0.39999998, 0.79999995
            g.SetU32(obj + 0x64, 1);
        }
    }
}

void AfterfireReset(const GuestRam& g, uint32_t obj) {
    const uint32_t car = g.U32(obj + 4);
    if (!car) return;
    const uint8_t t = g.U8(0x00620478u + 84u * g.U8(g.U32(car + 16) + 48));
    static const uint8_t kOrder[4][4] = {{0, 1, 2, 3}, {0, 0, 1, 1}, {0, 0, 1, 2}, {0, 1, 2, 2}};
    const uint8_t* o = kOrder[t <= 3 ? t : 0];
    for (uint32_t i = 0; i < 4; ++i) g.SetU8(obj + 12 + i, o[i]);
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t s = obj + 16 + 20 * k;
        g.SetU32(s + 0, 0);
        g.SetU32(s + 4, 0);
        g.SetU32(s + 8, 0);
        g.SetU32(s + 16, 0);
        g.SetU32(s + 12, 0);
    }
    g.SetU32(obj + 96, 0);
    g.SetU32(obj + 100, 0);
    g.SetU32(obj + 104, 0x54321098u);
}

bool CarModelTailAccepts(const GuestRam& g, uint32_t race, std::string* why) {
    const uint32_t list = g.U32(g.U32(race + 0x6c) + 0x60);
    const int32_t count = static_cast<int32_t>(g.U32(list));
    if (count < 0 || count > 8) return Fail(why, "0x0033c858: entry count outside 0..8");
    const uint32_t array = g.U32(list + 8);
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t e = g.U32(array + 4 * static_cast<uint32_t>(i));
        if (!e) return Fail(why, "0x0033c858: null entry");
        const uint32_t model = g.U32(e + 0x2880);
        if (!model || g.U32(model + 8) != kVtRaceCarModel) return Fail(why, "0x003b6b78: model is not a RaceCarModel");
        if (g.U32(model) != e + 0x2890 || g.U32(e + 0x2890) != kVtAfterfire)
            return Fail(why, "0x00390c90: model +0 is not the entry's afterfire object");
        const uint32_t car = g.U32(e + 0x2894);
        if (car && g.U8(car + 0x6c4) == 1 && !g.U32(car + 0x10)) return Fail(why, "0x003f33a8: car +0x10 null");
    }
    return true;
}

uint32_t ConsumeCarAfterfireSound(const GuestRam& g, uint32_t e, uint32_t clock) {
    const uint32_t latch = g.U32(e + 0x2890 + 0x64);
    g.SetU32(e + 0x2890 + 0x64, 0);
    if (!latch) return 0;
    const uint32_t model = g.U32(e + 0x2880);
    if (!model || g.U32(model + 8) != kVtRaceCarModel)
        throw std::runtime_error("003b6b78: unsupported model for afterfire sound");
    if (!ModelAfterfireSection(g, model) || g.U32(e + 0x198) == 1) return 0;
    uint32_t state = g.U32(kGlobalRng);
    const uint32_t result = gt4::game::menu::RngNext(&state) + clock;
    g.SetU32(kGlobalRng, state);
    return 1 + (result & 1);
}

void CarModelTail(const GuestRam& g, uint32_t race, bool audioPrepared) {
    const uint32_t list = g.U32(g.U32(race + 0x6c) + 0x60);
    const uint32_t count = g.U32(list), array = g.U32(list + 8);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = g.U32(array + 4 * i);
        if (!audioPrepared && g.U32(race + 0xcd0) == 0 && g.U32(race + 0xd44) == 0) {
            // 0x003b5e80 -> 0x003b6b78(e, 0): 0x003d6f30 clears the latch before the model test
            ConsumeCarAfterfireSound(g, e, 0); // The reduced tail only needs the RNG state, not the chosen side.
        }
        if (g.U32(e + 0x2888) != 0) AfterfireUpdate(g, g.U32(g.U32(e + 0x2880)), kDt);   // 0x003b5e10 -> 0x00390c90 tail
    }
}

}  // namespace gt4::game::race
