// Pit cameras (camera_pit.h). Transcribed from the R5900 code of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2). Only the frame of 0x0037dc78 is mirrored on the guest stack; the
// deeper callees (0x003cc010, 0x003cb2c0, the Mot1 queries) keep their locals on the host.
#include "game/camera/camera_pit.h"
#include "game/camera/camera_internal.h"

#include <array>
#include <cstring>
#include <initializer_list>

#include "game/camera/camera_designer.h"
#include "game/camera/camera_view.h"
#include "game/camera/mot_query.h"
#include "game/course/line_set.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/motion_curve.h"
#include "game/math/vu0_matrix.h"
#include "game/menu/rng.h"
#include "game/physics/car_driver.h"

namespace gt4::game::camera {

// Defined in camera_view.cpp (external linkage, no header declaration).
uint32_t DynamicCast(Cam& c, uint32_t wholeTf, uint32_t targetTf, uint32_t address, uint32_t subTf, uint32_t subptr);
uint32_t RaceVf135(const Cam& c, uint32_t obj, int32_t index);
bool RaceFlag9908(const Cam& c, uint32_t p);

using namespace fpu;

namespace {

constexpr uint32_t kDeg = 0x42652ee0u;   // 57.29578 (180 / pi)
constexpr uint32_t kPi = 0x40490fdau;
constexpr uint32_t k180 = 0x43340000u, kSixty = 0x42700000u, kHundred = 0x42c80000u, kEighty = 0x42a00000u;
constexpr uint64_t kClear363 = 0xffffffff00ffffffull;   // byte 3 of the doubleword at +360

// ---- 3-vectors on guest memory through the verified host helpers of game/math/geom.h ----

using V3 = std::array<uint8_t, 12>;
V3 Load3(const Cam& c, uint32_t a) {
    V3 v{};
    for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t w = c.L(a + 4 * k);
        std::memcpy(v.data() + 4 * k, &w, 4);
    }
    return v;
}
void Store3(Cam& c, uint32_t a, const V3& v) {
    for (uint32_t k = 0; k < 3; ++k) {
        uint32_t w;
        std::memcpy(&w, v.data() + 4 * k, 4);
        c.S(a + 4 * k, w);
    }
}
uint32_t Word3(const V3& v, uint32_t k) {
    uint32_t w;
    std::memcpy(&w, v.data() + 4 * k, 4);
    return w;
}
V3 Make3(uint32_t x, uint32_t y, uint32_t z) {
    V3 v{};
    std::memcpy(v.data(), &x, 4);
    std::memcpy(v.data() + 4, &y, 4);
    std::memcpy(v.data() + 8, &z, 4);
    return v;
}
void GuestSub3(Cam& c, uint32_t a, uint32_t b) {   // 0x005f5268: a -= b
    V3 x = Load3(c, a);
    const V3 y = Load3(c, b);
    GeoSubAssign(x.data(), y.data());
    Store3(c, a, x);
}
uint32_t GuestLength2(const Cam& c, uint32_t a) {   // 0x005f5010
    const V3 v = Load3(c, a);
    return GeoLengthSquared(v.data());
}
void GuestNormalize(Cam& c, uint32_t a) {   // 0x0036e9d8
    V3 v = Load3(c, a);
    GeoNormalize(v.data());
    Store3(c, a, v);
}
void GuestCross(Cam& c, uint32_t out, uint32_t a, uint32_t b) {   // 0x0036e950
    const V3 x = Load3(c, a), y = Load3(c, b);
    V3 o{};
    GeoCross(o.data(), x.data(), y.data());
    Store3(c, out, o);
}

// 0x00384a70(f12 = w, f13 = p, a0 = q, a1 = rng): random target q[1] with probability p (<= 0: 0.29999998), then
// q[0] += (q[1] - q[0]) * w * 0.39999995 (same body as camera_onboard.cpp's copy).
void PitWander(Cam& c, uint32_t q, uint32_t rng, uint32_t w, uint32_t p) {
    if (Le(p, kZero)) p = 0x3e999999u;
    if (Lt(CamRandom(c, rng), p)) {
        const uint32_t r = CamRandom(c, rng);
        c.S(q + 4, Sub(Add(r, r), kOne));
    }
    const uint32_t f0 = c.L(q), f1 = c.L(q + 4);
    c.S(q, Add(Mul(Mul(Sub(f1, f0), w), 0x3ecccccbu), f0));
}

// 0x00384b28(p): p[0] clamped to [-1, 1] (c.lt).
uint32_t PitClampUnit(const Cam& c, uint32_t p) {
    uint32_t f0 = c.L(p);
    if (Lt(f0, 0xbf800000u)) f0 = 0xbf800000u;
    if (Lt(kOne, f0)) f0 = kOne;
    return f0;
}

// ---- crew object helpers (P = race + 13864, crew block Q = P + 4) ----

uint32_t CrewCar(uint32_t cond, uint32_t i) { return cond + 0x6698u + 0x10a0u * i; }   // 0x0034c190
// 0x00359538(car): spec table entry 0x00620478 + 84 * spec byte +0x30.
uint32_t CrewSpecEntry(const Cam& c, uint32_t car) { return 0x00620478u + 84u * c.Lbu(c.L(car + 16) + 48); }
// 0x00344c88(car, w): spec float +708 of wheel w's spec slot (entry byte +20 + w); 0 beyond the entry's count +1.
uint32_t CrewWheelSpec(const Cam& c, uint32_t car, int32_t w) {
    const uint32_t e = 0x00620478u + 84u * c.Lbu(c.L(car + 16) + 48);   // 0x00359510(car[+16])
    if (!(w < static_cast<int32_t>(c.Lbu(e + 1)))) return kZero;
    return c.L(c.L(car + 16) + 708 + 4u * c.Lbu(e + 20 + static_cast<uint32_t>(w)));
}
// 0x003ccbd0(P): returns the camera RNG word P +0x96d4 and replaces it by RngNext of it.
uint32_t CrewCamRandom(Cam& c, uint32_t p) {
    const uint32_t old = c.L(p + 0x96d4u);
    uint32_t s = old;
    c.S(p + 0x96d4u, gt4::game::menu::RngNext(&s));
    return old;
}

// 0x0048af20(q, a): quaternion (0, sin-like, 0, cos-like) of 0x0057d8a0(a * 0.5).
std::array<uint8_t, 16> YawQuat(uint32_t a) {
    uint32_t s0 = 0, s1 = 0;
    LibmSinCos(Mul(a, kHalf), &s0, &s1);
    std::array<uint8_t, 16> q{};
    std::memcpy(q.data() + 4, &s0, 4);
    std::memcpy(q.data() + 12, &s1, 4);
    return q;
}

// 0x0046bec0(cond + 0xda50, index, &pos, &dir, &cell): pit-box point 8 - index (0x0046bda0) of line 4. False (the
// outputs left unwritten) when the line set's s16 +12 is 0.
bool PitBoxPose(const Cam& c, uint32_t cond, int32_t index, uint32_t pos[3], uint32_t dir[3]) {
    const uint32_t set = cond + 0xda50u;
    if (c.Lh(set + 12) == 0) return false;
    const CourseLineDesc d = CourseLineDescribe(c.g().Words(), set, 4);   // 0x00469f08
    const uint32_t pt = CourseLinePoint(d, 8 - index);                   // 0x00469fc8
    for (uint32_t k = 0; k < 3; ++k) {
        pos[k] = c.L(pt + 4 + 4 * k);
        dir[k] = c.L(pt + 28 + 4 * k);
    }
    return true;
}

// 0x003cb2c0(out, in, slot, points, carPos, cond, index, type, dir; $f12 yaw): crew-camera point `in` placed in the
// frame `type` (0 / 6 car, 1 pit box, 2..5 car-point offset in the pit-box yaw frame, 7 stored car position); `dir`
// = direction (up vector): no offsets, normalised (0 when shorter than 0.01). Returns 0 / 1.
uint32_t CoordTransform(Cam& c, uint32_t out, const uint32_t in[3], uint32_t slot, uint32_t points, uint32_t carPos,
                        uint32_t cond, int32_t index, int32_t type, bool dir, uint32_t yaw) {
    const uint32_t car = CrewCar(cond, static_cast<uint32_t>(index));
    uint32_t v[3] = {in[0], in[1], in[2]};
    const uint8_t layout = c.Lbu(CrewSpecEntry(c, car));
    int32_t s5 = 1, s6 = 2, a0 = 3;
    if (layout == 2) {
        s5 = 0;
        s6 = 1;
        a0 = 2;
    } else if (layout == 1) {
        s5 = 0;
        s6 = 1;
        a0 = 1;
    } else if (layout == 3) {
        a0 = 2;
    }
    int32_t wheel = 0;
    const auto offset = [&v](uint32_t x, uint32_t y, uint32_t z) {
        v[0] = Add(v[0], x);
        v[1] = Add(v[1], y);
        v[2] = Add(v[2], z);
    };
    const auto offsetPoint = [&c, &offset, points](int32_t i) {
        const uint32_t p = points + 12u * static_cast<uint32_t>(i);
        offset(c.L(p), c.L(p + 4), c.L(p + 8));
    };
    int32_t mode = 0;
    switch (type) {
    case 0: mode = 0; if (!dir) offset(kZero, kZero, kZero); break;
    case 1: mode = 2; if (!dir) offset(kZero, kZero, kZero); break;
    case 2: wheel = 0; mode = 1; if (!dir) offsetPoint(0); break;
    case 3: wheel = s5; mode = 1; if (!dir) offsetPoint(s5); break;
    case 4: wheel = s6; mode = 1; if (!dir) offsetPoint(s6); break;
    case 5: wheel = a0; mode = 1; if (!dir) offsetPoint(a0); break;
    case 6:
        mode = 0;
        if (!dir) {
            offset(c.L(slot), c.L(slot + 4), c.L(slot + 8));
            if (Le(0x3fd00000u, v[1])) v[1] = 0x3fd00000u;   // 1.625
        }
        break;
    case 7: mode = 3; if (!dir) offset(kZero, kZero, kZero); break;
    default: return 0;   // sltiu type, 8
    }
    const V3 vin = Make3(v[0], v[1], v[2]);
    V3 r{};
    uint32_t o[3] = {};
    if (mode == 0) {   // 0x003cb5f8: car orientation (0x0048be88 of pitch, yaw, -roll)
        std::array<uint8_t, 16> q{};
        GeoEulerQuat(q.data(), CarBlend(c, car, 0x8bc, 0x66c, kZero), CarBlend(c, car, 0x8c4, 0x674, kZero),
                     Neg(CarBlend(c, car, 0x8c0, 0x670, kZero)));
        GeoQuatRotate(q.data(), r.data(), vin.data());   // 0x0048a3b8
        if (dir) {
            for (uint32_t k = 0; k < 3; ++k) o[k] = Word3(r, k);
        } else {
            o[0] = Add(Word3(r, 0), CarBlend(c, car, 0x8a4, 0x888, kZero));   // 0x00344798
            o[1] = Add(Word3(r, 1), CarBlend(c, car, 0x8a8, 0x88c, kZero));   // 0x003447f8
            o[2] = Add(Word3(r, 2), CarBlend(c, car, 0x8ac, 0x890, kZero));   // 0x00344828
        }
    } else if (mode == 2) {   // 0x003cb6a8: pit-box point, yaw from its direction z
        uint32_t pos[3] = {}, dv[3] = {};
        if (!PitBoxPose(c, cond, index, pos, dv))
            Refuse("0x003cb2c0: pit box pose without a pit lane (stale stack) not ported");
        const std::array<uint8_t, 16> q = YawQuat(dv[2]);
        GeoQuatRotate(q.data(), r.data(), vin.data());
        if (dir) {
            for (uint32_t k = 0; k < 3; ++k) o[k] = Word3(r, k);
        } else {
            o[0] = Add(Word3(r, 0), pos[0]);
            o[1] = Add(Word3(r, 1), pos[2]);
            o[2] = Sub(Word3(r, 2), pos[1]);
        }
    } else {   // 0x003cb728 (modes 1 and 3): yaw frame of the stored car yaw
        uint32_t pos[3] = {kZero, kZero, kZero}, dv[3] = {};
        const bool posOk = PitBoxPose(c, cond, index, pos, dv);
        const std::array<uint8_t, 16> q = YawQuat(yaw);
        GeoQuatRotate(q.data(), r.data(), vin.data());
        if (dir) {
            for (uint32_t k = 0; k < 3; ++k) o[k] = Word3(r, k);
        } else if (mode == 1) {
            if (!posOk) Refuse("0x003cb2c0: pit box height without a pit lane (stale stack) not ported");
            o[0] = Add(Word3(r, 0), c.L(carPos));
            o[1] = Add(Add(Word3(r, 1), pos[2]), CrewWheelSpec(c, car, wheel));
            o[2] = Add(Word3(r, 2), c.L(carPos + 8));
        } else {
            o[0] = Add(Word3(r, 0), c.L(carPos));
            o[1] = Add(Word3(r, 1), c.L(carPos + 4));
            o[2] = Add(Word3(r, 2), c.L(carPos + 8));
        }
    }
    c.S(out, o[0]);
    c.S(out + 4, o[1]);
    c.S(out + 8, o[2]);
    if (!dir) return 1;
    uint32_t f0 = Mul(o[0], o[0]);
    const uint32_t f2 = Mul(o[1], o[1]);
    uint32_t f1 = Mul(o[2], o[2]);
    f0 = Add(f0, f2);
    f1 = Add(f0, f1);
    if (Lt(f1, 0x38d1b716u)) return 0;   // 1e-4
    const uint32_t s = ee::FpuRsqrt(kOne, f1, nullptr);
    c.S(out + 8, Mul(o[2], s));
    c.S(out, Mul(o[0], s));
    c.S(out + 4, Mul(o[1], s));
    return 1;
}

// ---- Mot1 queries on the crew chief motion ----

// 0x0042d688 / 0x0042d780: command operands evaluated (channel index -> 0x0042daa0 on node table +24, else a literal)
// or skipped.
void MotOperands(Cam& c, uint32_t time, uint32_t* p, uint32_t node, uint32_t* out, uint32_t count, uint32_t mask) {
    for (uint32_t i = 0; i < count; ++i) {
        if (mask >> i & 1) {
            const uint32_t idx = c.Lbu(*p) | (static_cast<uint32_t>(c.Lbu(*p + 1)) << 8);
            *p += 2;
            out[i] = MotChannelEval(c, c.L(c.L(node + 24) + 4 * idx), time);
        } else {
            out[i] = c.Lbu(*p) | (static_cast<uint32_t>(c.Lbu(*p + 1)) << 8) | (static_cast<uint32_t>(c.Lbu(*p + 2)) << 16) |
                     (static_cast<uint32_t>(c.Lbu(*p + 3)) << 24);
            *p += 4;
        }
    }
}
void MotSkipOperands(uint32_t* p, uint32_t count, uint32_t mask) {
    for (uint32_t i = 0; i < count; ++i) *p += (mask >> i & 1) ? 2 : 4;
}
uint32_t MotStrlen(const Cam& c, uint32_t a) {   // 0x0057f260
    uint32_t n = 0;
    while (c.Lbu(a + n)) ++n;
    return n;
}

// Node and node time of sequence `seq` at (time, pos) (0x0042d430 + 0x0042c300, or 0x0042a4a8 + 0x0042c348). False
// when the sequence has neither a node nor an option track.
struct MotNode {
    uint32_t group, node, time;
};
bool MotNodeAt(Cam& c, uint32_t motion, int32_t seq, uint32_t time, uint32_t pos, MotNode* r) {
    const uint32_t s = c.L(motion + 0x1c) + 16u * static_cast<uint32_t>(seq);
    r->group = c.L(motion + 0x10) + 16u * static_cast<uint32_t>(static_cast<int32_t>(c.Lh(s + 4)));
    const int32_t nodeIdx = c.Lh(s + 6), optIdx = c.Lh(s + 8);
    if (nodeIdx >= 0) {
        r->node = c.L(r->group + 4) + 32u * static_cast<uint32_t>(nodeIdx);
        r->time = MotionNodeTime(time, c.L(r->node), c.L(r->node + 4));
        return true;
    }
    if (optIdx < 0) return false;
    const uint32_t opt = c.L(r->group + 8) + 32u * static_cast<uint32_t>(optIdx);
    uint32_t t = MotionOptionTime(time, c.L(opt + 8));
    const uint32_t rec = MotOptRecordAt(c, opt, t);   // 0x0042c348
    const uint32_t begin = c.L(rec + 4);
    if (c.Lbu(rec + 18)) t = Sub(Add(begin, Add(begin, c.L(rec + 12))), t);
    const int32_t whole = CvtWS(pos);
    const int32_t last = static_cast<int32_t>(c.Lhu(rec + 16)) - 1;
    const auto clampIdx = [last](int32_t v) { return v < 0 ? 0 : (last < v ? last : v); };
    const uint32_t list = c.L(rec);
    const int32_t a = c.Lh(list + 2u * static_cast<uint32_t>(clampIdx(whole)));
    const int32_t b = c.Lh(list + 2u * static_cast<uint32_t>(clampIdx(whole + 1)));
    r->time = Add(Sub(t, begin), c.L(rec + 8));
    uint32_t frac = Sub(pos, CvtSW(whole));
    if (a == b) frac = kZero;
    if (!Eq(frac, kZero)) Refuse("0x0042c348: blend of two option nodes (fractional position) not ported");
    r->node = c.L(r->group + 4) + 32u * static_cast<uint32_t>(a);
    return true;
}

// 0x00427cd8 (target 0x0b, CameraCheckCallBack vtable 0x00686f40: 9 floats) / 0x00428298 (target 0x0a,
// PerspectiveCheckCallBack 0x006877a0: 1 float) (ctx {0, motion, 0}, out, seq, 0; time, pos): the operands of the
// first command `target` of the node program 0x0042b440; every other command's check virtual returns 1 (skipped).
bool MotCommandAt(Cam& c, uint32_t motion, int32_t seq, uint32_t time, uint32_t pos, uint8_t target, uint32_t* out) {
    if (motion == 0 || seq < 0 || seq >= static_cast<int32_t>(c.Lhu(motion + 0x16))) return false;   // 0x0042a220
    MotNode n{};
    if (!MotNodeAt(c, motion, seq, time, pos, &n)) return false;
    uint32_t p = c.L(n.group + 12);
    for (;;) {
        const uint8_t op = c.Lbu(p++);
        if (op == 1) return false;
        if (op == 0 || op == 2 || op == 3) continue;
        if (op == 4) {
            // CameraCheckCallBack::vf1 0x0042ad48: a node named "CAMERA" stops with the callback's unset values
            if (target == 0x0b && MotStrcmp(c, p, 0x006a4cd8u) == 0)
                Refuse("0x0042ad48: CAMERA node before the camera command not ported");
            p += MotStrlen(c, p) + 1;
            continue;
        }
        if (op > 0x13) return false;   // 0x0042b440: unknown command ends the program, nothing found
        if (op == 0x11 || op == 0x12) Refuse("0x0042b440: named vector command skip (0x0042bf70 / 0x0042c068) not ported");
        uint32_t mask = 0, count = 1;
        if (op == 0x0b) {
            mask = c.Lbu(p) | (static_cast<uint32_t>(c.Lbu(p + 1)) << 8);
            p += 2;
            count = 9;
        } else {
            if (op >= 0x0c && op <= 0x0f) ++p;
            mask = c.Lbu(p++);
            if (op == 5 || op == 9 || op == 0x0f || op == 0x13) count = 3;
            else if (op >= 0x0c && op <= 0x0e) count = 4;
            if (op == 0x10) p += MotStrlen(c, p) + 1;
        }
        if (op != target) {
            MotSkipOperands(&p, count, mask);
            continue;
        }
        MotOperands(c, n.time, &p, n.node, out, count, mask);
        return true;
    }
}

// 0x0042b440 with the name callback 0x0042ab30 (vtable 0x00686ce0, kind 1 = one float): the first command 0x10 named
// `name` (setter 0x0042ab50 stops the program); the other commands are skipped, 0x11 / 0x12 evaluated.
bool MotNamedProgram(Cam& c, uint32_t group, int32_t nodeA, int32_t nodeB, uint32_t tA, uint32_t tB, uint32_t blend,
                     uint32_t name, uint32_t* value) {
    const uint32_t nodes = c.L(group + 4);
    const uint32_t nb = nodes + 32u * static_cast<uint32_t>(nodeB);
    uint32_t prim = nb, tp = tB;
    if (Lt(blend, kOne)) {
        prim = nodes + 32u * static_cast<uint32_t>(nodeA);
        tp = tA;
    }
    const bool blending = Lt(kZero, blend) && Lt(blend, kOne);
    uint32_t p = c.L(group + 12);
    for (;;) {
        const uint32_t op = c.Lbu(p);
        const uint32_t at = p++;
        switch (op) {
        case 0: case 2: case 3: break;
        case 1: return false;
        case 4: p += MotStrlen(c, p) + 1; break;
        case 5: case 9: case 0x13: p = at + 2; MotSkipOperands(&p, 3, c.Lbu(at + 1)); break;
        case 6: case 7: case 8: case 10: p = at + 2; MotSkipOperands(&p, 1, c.Lbu(at + 1)); break;
        case 0x0b: p = at + 3; MotSkipOperands(&p, 9, c.Lbu(at + 1) | (static_cast<uint32_t>(c.Lbu(at + 2)) << 8)); break;
        case 0x0c: case 0x0d: case 0x0e: p = at + 3; MotSkipOperands(&p, 4, c.Lbu(at + 2)); break;
        case 0x0f: p = at + 3; MotSkipOperands(&p, 3, c.Lbu(at + 2)); break;
        case 0x10: case 0x11: case 0x12: {
            const uint32_t mask = c.Lbu(at + 1), nm = at + 2, count = op - 0x0f;
            p = nm + MotStrlen(c, nm) + 1;
            uint32_t a[3], b[3];
            const uint32_t q = p;
            MotOperands(c, tp, &p, prim, a, count, mask);
            if (blending) {
                uint32_t q2 = q;
                MotOperands(c, tB, &q2, nb, b, count, mask);
                for (uint32_t i = 0; i < count; ++i) a[i] = Add(Mul(a[i], Sub(kOne, blend)), Mul(b[i], blend));   // 0x0042b288
            }
            if (op == 0x10 && MotStrcmp(c, nm, name) == 0) {
                *value = a[0];
                return true;
            }
            break;
        }
        default: return false;
        }
    }
}

// 0x00429360(ctx {0, motion, 0}, seq, name, &out; time, pos) -> 0x004291a8: the value of the named float `name`.
bool MotNamedFloat(Cam& c, uint32_t motion, int32_t seq, uint32_t name, uint32_t time, uint32_t pos, uint32_t* out) {
    if (motion == 0 || seq < 0 || seq >= static_cast<int32_t>(c.Lhu(motion + 22))) return false;   // 0x0042a220
    const uint32_t s = c.L(motion + 0x1c) + 16u * static_cast<uint32_t>(seq);
    const uint32_t group = c.L(motion + 0x10) + 16u * static_cast<uint32_t>(static_cast<int32_t>(c.Lh(s + 4)));
    const int32_t node = c.Lh(s + 6), opt = c.Lh(s + 8);
    if (node >= 0) {   // 0x0042d430 + 0x0042c300
        const uint32_t rec = c.L(group + 4) + 32u * static_cast<uint32_t>(node);
        const uint32_t t = MotionNodeTime(time, c.L(rec), c.L(rec + 4));
        return MotNamedProgram(c, group, node, 0, t, kZero, kZero, name, out);
    }
    if (opt < 0) return false;
    const uint32_t optRec = c.L(group + 8) + 32u * static_cast<uint32_t>(opt);
    uint32_t t = MotionOptionTime(time, c.L(optRec + 8));   // 0x0042a4a8
    const uint32_t rec = MotOptRecordAt(c, optRec, t);       // 0x0042c348
    const uint32_t begin = c.L(rec + 4);
    if (c.Lbu(rec + 18)) t = Sub(Add(begin, Add(begin, c.L(rec + 12))), t);
    const int32_t whole = CvtWS(pos);
    const int32_t last = static_cast<int32_t>(c.Lhu(rec + 16)) - 1;
    const auto clampIdx = [last](int32_t v) { return v < 0 ? 0 : (last < v ? last : v); };
    const int32_t a = c.Lh(c.L(rec) + 2u * static_cast<uint32_t>(clampIdx(whole)));
    const int32_t b = c.Lh(c.L(rec) + 2u * static_cast<uint32_t>(clampIdx(whole + 1)));
    const uint32_t nt = Add(Sub(t, begin), c.L(rec + 8));
    uint32_t frac = Sub(pos, CvtSW(whole));
    if (a == b) frac = kZero;
    if (Eq(frac, kZero)) return MotNamedProgram(c, group, a, 0, nt, kZero, kZero, name, out);
    return MotNamedProgram(c, group, a, b, nt, nt, frac, name, out);
}

// 0x00429e10(out, motion, seq; time): the option sub-record at `time` {name +24, begin +4, begin + length +12,
// u16 node count +16, level +28, node list +0}; false without an option track.
struct OptInfo {
    uint32_t name, begin, end, count, level, list;
};
bool OptionAt(const Cam& c, uint32_t motion, int32_t seq, uint32_t time, OptInfo* o) {
    if (seq < 0) return false;
    const uint32_t s = c.L(motion + 28) + 16u * static_cast<uint32_t>(seq);
    const int32_t opt = c.Lh(s + 8);
    if (opt < 0) return false;
    const uint32_t group = c.L(motion + 16) + 16u * static_cast<uint32_t>(static_cast<int32_t>(c.Lh(s + 4)));
    const uint32_t rec = MotOptRecordAt(c, c.L(group + 8) + 32u * static_cast<uint32_t>(opt), time);   // 0x0042a3d8
    o->name = c.L(rec + 24);
    o->begin = c.L(rec + 4);
    o->end = Add(o->begin, c.L(rec + 12));
    o->count = c.Lhu(rec + 16);
    o->level = c.L(rec + 28);
    o->list = c.L(rec);
    return true;
}

// 0x003cc010(Q, motion, slot, cond, index, rng): crew camera of car `index` from the chief motion (sequence Q +200,
// time Q +128, node position Q +224 picked at random on each new sub-record): eye / target / up at Q +0 / +12 / +24
// (0x003cb2c0 frames), fov Q +36, valid flags Q +48 / +52, Q +56 + 4 i = 1 for the pit-box camera (frame 6).
// Returns the new chief node id or -1.
int32_t PitCameraCore(Cam& c, uint32_t q, uint32_t motion, uint32_t slot, uint32_t cond, int32_t index, uint32_t rng) {
    const uint32_t i4 = 4u * static_cast<uint32_t>(index);
    if (c.L(q + 40) == 0 || motion == 0 || cond == 0 || index < 0 || index >= 6 || c.Ls(q + 176 + i4) < 0) {
        c.S(q + 48, 0);
        c.S(q + 52, 0);
        c.S(q + 56 + i4, 0);
        return -1;
    }
    int32_t ret = -1;
    const uint32_t car = CrewCar(cond, static_cast<uint32_t>(index));
    const int32_t seq = c.Ls(q + 200 + i4);
    OptInfo info{};
    if (OptionAt(c, motion, seq, c.L(q + 128 + i4), &info) && !Eq(c.L(q + 296 + i4), info.begin)) {
        int32_t a = 0;
        const int32_t r = static_cast<int32_t>(rng), n = static_cast<int32_t>(info.count);
        if (r > 0 && !(n < 2)) a = r % (n - 1) + 1;
        c.S(q + 224 + i4, static_cast<uint32_t>(a));
        c.S(q + 296 + i4, info.begin);
        ret = info.list != 0 ? c.Lh(info.list + 2u * static_cast<uint32_t>(a)) : 0;
        if (c.Ls(q + 272 + i4) != ret) {
            c.S(q + 320 + i4, CarBlend(c, car, 0x8c4, 0x674, kZero));   // 0x003448b8
            const uint32_t x = CarBlend(c, car, 0x8a4, 0x888, kZero);   // 0x00344798
            const uint32_t y = CarBlend(c, car, 0x8a8, 0x88c, kZero);   // 0x003447f8
            const uint32_t z = CarBlend(c, car, 0x8ac, 0x890, kZero);   // 0x00344828
            const uint32_t at = q + 344 + 12u * static_cast<uint32_t>(index);
            c.S(at, x);
            c.S(at + 4, y);
            c.S(at + 8, z);
            c.S(q + 272 + i4, static_cast<uint32_t>(ret));
        }
    }
    int32_t coord = 0;
    uint32_t look[9] = {};
    const bool found = MotCommandAt(c, motion, seq, c.L(q + 128 + i4), CvtSW(c.Ls(q + 224 + i4)), 0x0b, look);
    c.S(q + 48, found ? 1u : 0u);
    if (found) {
        const uint32_t time = c.L(q + 128 + i4), pos = CvtSW(c.Ls(q + 224 + i4));
        uint32_t cc = 0, tc = 0;
        const bool okC = MotNamedFloat(c, motion, seq, 0x006a2f50u, time, pos, &cc);   // "CameraCoord"
        const bool okT = MotNamedFloat(c, motion, seq, 0x006a2f60u, time, pos, &tc);   // "TargetCoord"
        bool good = false;
        if (okC && okT) {
            coord = CvtWS(Add(cc, kHalf));
            const int32_t tcoord = CvtWS(Add(tc, kHalf));
            const uint32_t pts = q + 416 + 48u * static_cast<uint32_t>(index);
            const uint32_t carPos = q + 344 + 12u * static_cast<uint32_t>(index);
            const auto yaw = [&c, q, i4]() { return c.L(q + 320 + i4); };   // reloaded before each call
            const uint32_t r0 = CoordTransform(c, q, look, slot, pts, carPos, cond, index, coord, false, yaw());
            const uint32_t r1 = CoordTransform(c, q + 12, look + 3, slot, pts, carPos, cond, index, tcoord, false, yaw());
            const uint32_t r2 = CoordTransform(c, q + 24, look + 6, slot, pts, carPos, cond, index, coord, true, yaw());
            good = r0 != 0 && r1 != 0 && r2 != 0;
        }
        if (!good) c.S(q + 48, 0);
    }
    uint32_t fov = 0;
    const bool persp = MotCommandAt(c, motion, seq, c.L(q + 128 + i4), CvtSW(c.Ls(q + 224 + i4)), 0x0a, &fov);
    if (persp) c.S(q + 36, fov);
    c.S(q + 52, persp ? 1u : 0u);
    if (c.L(q + 48) != 0 && persp && coord == 6) c.S(q + 56 + i4, 1);
    return ret;
}

// RacePS2Base::vf134 0x0033cb70(race, index, out): the crew camera of car `index` (0x003cd0a0) while its crew works;
// out = {node id, camera valid, eye, target, up, perspective valid +44, fov +48}.
void RaceVf134(Cam& c, uint32_t race, int32_t index, uint32_t out) {
    if (RaceVf135(c, race, index) == 0) {   // 0x003d2788(P, index)
        c.S(out + 44, 0);
        c.S(out, 0xffffffffu);
        c.S(out + 4, 0);
        return;
    }
    const uint32_t q = race + 13868;
    c.S(out, static_cast<uint32_t>(PitCrewCamera(c, race + 13864, index, c.L(race + 112))));
    const uint32_t valid = c.L(q + 48);
    c.S(out + 4, valid);
    c.S(out + 44, c.L(q + 52));
    if (valid != 0) {
        for (uint32_t k = 0; k < 3; ++k) {
            c.S(out + 8 + 4 * k, c.L(q + 4 * k));
            c.S(out + 20 + 4 * k, c.L(q + 12 + 4 * k));
            c.S(out + 32 + 4 * k, c.L(q + 24 + 4 * k));
        }
    }
    if (c.L(out + 44) != 0) c.S(out + 48, c.L(q + 36));
}

// RacePS2Base::vf136 0x0033cb30(race, index) -> 0x003d2928(P, index): both crew-camera flags, the crew works and the
// chief motion id Q +0xb0 + 4 index is 8 or more.
uint32_t RaceVf136(const Cam& c, uint32_t race, int32_t index) {
    const uint32_t q = race + 13868;
    if (c.L(q + 48) == 0 || c.L(q + 52) == 0) return 0;
    if (RaceVf135(c, race, index) == 0) return 0;
    return c.Ls(q + 176 + 4u * static_cast<uint32_t>(index)) < 8 ? 0u : 1u;
}

// RacePS2Base::vf138 0x0033ccd8(race, index, out): no interrupt camera (out[0] = -1, flags 0).
void RaceVf138(Cam& c, uint32_t out) {
    c.S(out + 44, 0);
    c.S(out, 0xffffffffu);
    c.S(out + 4, 0);
}

} // namespace

// 0x003cd0a0(P, index, cond): chief motion 0x003cc840 and camera RNG 0x003ccbd0, then 0x003cc010.
int32_t PitCrewCamera(Cam& c, uint32_t p, int32_t index, uint32_t cond) {
    const uint32_t q = p + 4;
    if (!RaceFlag9908(c, p)) return PitCameraCore(c, q, 0, 0, 0, 0, CrewCamRandom(c, p));   // 0x003cc7b0
    const uint32_t motion = c.L(c.L(c.L(p) + 4) + 8);   // 0x003cc840
    const uint32_t rng = CrewCamRandom(c, p);
    return PitCameraCore(c, q, motion, p + 160u * static_cast<uint32_t>(index) + 0x78d0u, cond, index, rng);
}

// 0x00377898 / 0x00377968: start / select the pit-in (view +344) or interrupt (view +348) camera of view k.
void PitModeSelect(Cam& c, uint32_t mgr, uint32_t k, uint32_t flags, uint32_t out, bool interrupt) {
    const uint32_t view = mgr + 412 * k + 16;
    const uint32_t cam = c.L(view + (interrupt ? 348u : 344u));
    const uint32_t cur = Vf27(c, mgr, k);
    if (cur == cam && (flags & 2) == 0 && (flags & 4) == 0) return;
    const VCall v = Virtual(c, cam, 0, 312);
    if (v.self != cam || v.fn != (interrupt ? 0x0037e3f8u : 0x0037dbf8u))
        Refuse(interrupt ? "0x00377968: camera vf +312 of an unknown class"
                         : "0x00377898: camera vf +312 of an unknown class");
    PitCamStart(c, cam, view, interrupt);
    c.S(view + 300, cam);
    c.S(out, 1);
    if (!interrupt) c.S(out + 8, kHalf);
}

// CameraPitIn::vf39 0x0037dbf8 / CameraInterrupt::vf39 0x0037e3f8 (the latter calls the former, then kind 8 / source 1).
void PitCamStart(Cam& c, uint32_t cam, uint32_t view, bool interrupt) {
    CameraVariableReset(c, cam);   // 0x00378cb8
    for (uint32_t o : {396u, 408u}) {   // 0x00384a60
        c.S(cam + o + 8, 0);
        c.S(cam + o + 4, 0);
        c.S(cam + o + 0, 0);
    }
    for (uint32_t k = 0; k < 3; ++k) c.S(cam + 420 + 4 * k, 0);   // 0x005a48d8(cam + 420, 0, 12)
    c.Sd(cam + 384, c.Ld(cam + 384) & ~0xffull);
    c.S(cam + 232, 1);
    c.S(cam + 388, static_cast<uint32_t>(static_cast<int32_t>(c.Lh(view + 12))));
    c.S(cam + 328, 7);
    c.S(cam + 432, 0);
    if (interrupt) {
        c.S(cam + 328, 8);
        c.S(cam + 432, 1);
    }
}

// vf10 0x0037dc78 of CameraPitIn / CameraInterrupt: crew camera (source +432: 0 = vf134, 1 = vf138) with a random
// wander +396 / +408, else a view from the car's pose.
void PitCamUpdate(Cam& c, uint32_t cam, uint32_t race, uint32_t, uint32_t view, uint32_t sp) {
    // 0x00379440 (CameraVariable::vf10, called directly) only returns 1
    uint32_t base = 0;   // $s1: race object as RacePS2Base (dynamic_cast of org +132)
    const uint32_t holder = c.L(race + 132);
    c.S(sp + 224, 0);
    const uint32_t prev = c.Lbu(cam + 384);
    if (holder != 0) {
        const VCall tf = Virtual(c, holder, 100, 0);
        base = DynamicCast(c, tf.fn, 0x005f3ae0u, tf.self, 0x005f65f0u, holder);   // 0x005c0fc8
    }
    c.Sd(cam + 384, c.Ld(cam + 384) & ~0xffull);
    const uint32_t target = c.L(view + 16);
    uint32_t f23 = 0x3f333333u;   // 0.7
    c.S(sp + 240, 0);
    Vu0Regs& vu = c.vu();
    uint8_t* spr = c.spr();
    if (target == 0) {
        c.S(cam + 8, kHundred);
        c.S(cam + 12, kSixty);
        Vu0Lock(c);
        Vu0Push(c);
        Vu0MatIdentity(vu, spr);
        MatStoreGuest(c, cam + 256);
        Vu0Pop(c);
        Vu0Unlock(c);
        return;
    }
    const uint32_t source = c.L(cam + 432);
    if (source == 0 || source == 1) {
        if (base == 0) Refuse("0x0037dc78: race object without the PS2 base (null)");
        const int32_t index = c.Lh(view + 12);
        if (source == 0) {
            const VCall v = Virtual(c, base, 100, 0x430);
            if (v.fn != 0x0033cb70u) Refuse("0x0037dc78: race vf +0x430 of an unknown class");
            RaceVf134(c, v.self, index, sp);
            if (c.L(sp + 4) != 0 && c.L(sp + 44) != 0) c.S(sp + 224, 1);
        } else {
            const VCall v = Virtual(c, base, 100, 0x450);
            if (v.fn == 0x003bc960u) {
                const VCall enabled = Virtual(c, v.self, 100, 0x458);
                if (enabled.fn != 0x003bcaa8u) Refuse("License camera vf139 unknown");
                const uint32_t p = enabled.self + 0x24e5c;
                if (index != 0 || !c.L(p + 0x18) || !c.L(p + 0x3c) || c.Ls(p + 0x24) < 2)
                    RaceVf138(c, sp);
                else {
                    ConcourseCameraSample(c, p);
                    c.S(sp, 0);
                    c.S(sp + 4, c.L(p + 0x78) != 0);
                    c.S(sp + 44, c.L(p + 0x7c) != 0);
                    if (c.L(sp + 4)) {
                        for (uint32_t i = 0; i < 3; ++i) {
                            c.S(sp + 8 + 4 * i, c.L(p + 0x4c + 4 * i));
                            c.S(sp + 20 + 4 * i, c.L(p + 0x58 + 4 * i));
                            c.S(sp + 32 + 4 * i, c.L(p + 0x64 + 4 * i));
                        }
                    }
                    if (c.L(sp + 44)) c.S(sp + 48, c.L(p + 0x70));
                }
            } else {
                if (v.fn != 0x0033ccd8u) Refuse("0x0037dc78: race vf +0x450 of an unknown class");
                RaceVf138(c, sp);
            }
            if (c.L(sp + 4) != 0) c.S(sp + 224, c.L(sp + 44) != 0 ? 1u : 0u);
        }
    }
    if (c.L(sp + 224) != prev) c.Sd(cam + 360, c.Ld(cam + 360) & kClear363);
    const uint32_t rng = c.L(cam + 392);
    const uint32_t eye = sp + 64;   // first the view's velocity 0x003fc698(view, sp + 64) * 60
    Copy3(c, view + 20, eye);
    GuestSub3(c, eye, view + 64);
    c.S(eye, Mul(c.L(eye), kSixty));
    {
        const uint32_t y = Mul(c.L(eye + 4), kSixty), z = Mul(c.L(eye + 8), kSixty);
        c.S(eye + 4, y);
        c.S(eye + 8, z);
    }
    uint32_t f20 = GuestLength2(c, eye);
    if (base == 0) Refuse("0x0037dc78: race object without the PS2 base (null)");
    const uint32_t wanderX = cam + 396, wanderY = cam + 408;
    {
        const VCall v = Virtual(c, base, 100, 0x440);
        if (v.fn != 0x0033cb30u) Refuse("0x0037dc78: race vf +0x440 of an unknown class");
        if (RaceVf136(c, v.self, c.Lh(view + 12)) != 0) {
            PitWander(c, wanderX, rng, 0x3dccccccu, 0x3e199999u);
            f23 = 0x3fb33333u;   // 1.4
            PitWander(c, wanderY, rng, 0x3dccccccu, 0x3e199999u);
            c.S(sp + 240, 1);
        } else {
            uint32_t f0 = Sub(f20, 0x40f6e9dfu);
            if (Le(f0, kZero)) f0 = kZero;
            if (Le(0x43f6e9dfu, f0)) f0 = 0x43f6e9dfu;
            f20 = Div(f0, 0x43f6e9dfu);
            PitWander(c, wanderX, rng, f20, 0xbf800000u);
            PitWander(c, wanderY, rng, f20, 0xbf800000u);
        }
    }
    const uint32_t car = c.L(target + 24);
    // 0x0035c788(car): pure getter, its result is not used
    uint32_t fov = kSixty, dist = kHundred;
    f20 = kZero;
    const uint32_t up = sp + 96, dir = sp + 112, side = sp + 128;
    if (c.L(sp + 224) != 0) {
        for (uint32_t k = 0; k < 3; ++k) {
            c.S(eye + 4 * k, c.L(sp + 8 + 4 * k));
            c.S(sp + 80 + 4 * k, c.L(sp + 20 + 4 * k));
            c.S(up + 4 * k, c.L(sp + 32 + 4 * k));
        }
        fov = Div(Mul(c.L(sp + 48), k180), kPi);
        Copy3(c, sp + 80, dir);
        GuestSub3(c, dir, eye);
        dist = ee::FpuSqrt(GuestLength2(c, dir), nullptr);
        for (uint32_t k = 0; k < 3; ++k) c.S(dir + 4 * k, Neg(c.L(dir + 4 * k)));
        GuestNormalize(c, dir);
        GuestCross(c, side, up, dir);
        GuestNormalize(c, side);
        GuestCross(c, up, dir, side);
        GuestNormalize(c, up);
        const uint32_t last = cam + 420, moved = sp + 144;
        Copy3(c, last, moved);
        GuestSub3(c, moved, eye);
        const uint32_t len = ee::FpuSqrt(GuestLength2(c, moved), nullptr);
        Copy3(c, eye, last);
        f20 = Mul(len, kSixty);
    }
    c.S(cam + 8, dist);
    c.S(cam + 12, fov);
    {
        const uint64_t flag = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(c.L(sp + 224))));
        c.Sd(cam + 384, (c.Ld(cam + 384) & ~0xffull) | flag);
    }
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(vu, spr);
    if (c.L(sp + 224) != 0) {
        if (Lt(kHalf, f20) || c.L(sp + 240) != 0) {
            Vu0MatRotateX(vu, spr, Div(Mul(Mul(PitClampUnit(c, wanderX), f23), fov), kEighty));
            Vu0MatRotateY(vu, spr, Div(Mul(Mul(PitClampUnit(c, wanderY), f23), fov), kEighty));
        }
        const uint32_t m = sp + 160;   // rows (side, up, dir) by column, translation 0
        c.S(m + 0, c.L(side));
        c.S(m + 60, kOne);
        c.S(m + 16, c.L(side + 4));
        c.S(m + 32, c.L(side + 8));
        c.S(m + 4, c.L(up));
        c.S(m + 20, c.L(up + 4));
        c.S(m + 36, c.L(up + 8));
        c.S(m + 8, c.L(dir));
        c.S(m + 24, c.L(dir + 4));
        c.S(m + 40, c.L(dir + 8));
        c.S(m + 48, 0);
        c.S(m + 52, 0);
        c.S(m + 56, 0);
        c.S(m + 12, 0);
        c.S(m + 28, 0);
        c.S(m + 44, 0);
        uint32_t a[16];
        for (uint32_t i = 0; i < 16; ++i) a[i] = c.L(m + 4 * i);
        Vu0MatMultiply(vu, spr, a);   // 0x004a7698
        Vu0MatTranslate(vu, spr, Neg(c.L(eye)), Neg(c.L(eye + 4)), Neg(c.L(eye + 8)));
    } else {
        Vu0MatRotateZ(vu, spr, Mul(CarBlend(c, car, 0x8c0, 0x670, kZero), kDeg));        // 0x00344888
        Vu0MatRotateX(vu, spr, Mul(Neg(CarBlend(c, car, 0x8bc, 0x66c, kZero)), kDeg));   // 0x00344858
        Vu0MatRotateY(vu, spr, Mul(Neg(CarBlend(c, car, 0x8c4, 0x674, kZero)), kDeg));   // 0x003448b8
        const uint32_t x = Neg(CarBlend(c, car, 0x8a4, 0x888, kZero));
        const uint32_t y = Neg(CarBlend(c, car, 0x8a8, 0x88c, kZero));
        const uint32_t z = Neg(CarBlend(c, car, 0x8ac, 0x890, kZero));
        Vu0MatTranslate(vu, spr, x, y, z);
    }
    MatStoreGuest(c, cam + 256);
    Vu0Pop(c);
    Vu0Unlock(c);
    c.S(cam + 236, 0);
    c.S(cam + 232, 1);
}

} // namespace gt4::game::camera
