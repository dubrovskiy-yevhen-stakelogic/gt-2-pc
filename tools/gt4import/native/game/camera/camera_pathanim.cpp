// CameraSys::CameraPathanim (vtable 0x0067ab70): the start camera of standing-start races (camera modes 3 / 4 of
// 0x003747b8 while the organization countdown org +0xbc runs, e.g. the 2-car dirt / snow grids). It plays the course
// pack's Mot1 camera motion "start_camera1" (pack slot 52, +0xd0) or "replay_start_camera1" (slot 53, +0xd4).
// Transcribed from the R5900 code of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2); the Mot1
// queries work on the relocated guest data and keep the curves' cached key pointers (curve +4) as the original does.
#include "game/camera/camera_internal.h"

#include <cstring>

#include "game/camera/camera_designer.h"
#include "game/camera/camera_view.h"
#include "game/course/runway.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/motion_curve.h"
#include "game/math/vu0_matrix.h"

namespace gt4::game::camera {

using namespace fpu;

namespace {

constexpr uint32_t kDeg = 0x42652ee0u;        // 57.295776
constexpr uint32_t k180 = 0x43340000u, k360 = 0x43b40000u, kSixty = 0x42700000u, kThree = 0x40400000u;
constexpr uint32_t kPi = 0x40490fdau;          // 3.1415925 (0x0037d8b4)
constexpr uint32_t kMilli = 0x3a83126eu;       // 0.001 (0x00429a98)

// ---- Mot1 on guest memory (layout: docs/formats, game/math/mot1_relocate.h) ----

uint32_t Strcmp(const Cam& c, uint32_t a, uint32_t b) {   // 0x0057f238: 0 when equal
    for (;; ++a, ++b) {
        const uint8_t x = c.Lbu(a), y = c.Lbu(b);
        if (x != y) return 1;
        if (!x) return 0;
    }
}

// 0x00427778(motion, name): sequence index by name, -1 when absent.
int32_t MotFind(const Cam& c, uint32_t motion, uint32_t name) {
    const uint32_t n = c.Lhu(motion + 0x16);
    for (uint32_t i = 0; i < n; ++i)
        if (Strcmp(c, c.L(c.L(motion + 0x1c) + 16 * i), name) == 0) return static_cast<int32_t>(i);
    return -1;
}

// 0x0042a560 / 0x0042a510: option sub-record index for `time` (records of 32 bytes at opt +4, count u16 opt +0,
// begin at record +4).
uint32_t OptSelect(const Cam& c, uint32_t opt, uint32_t time) {
    const uint32_t recs = c.L(opt + 4);
    if (Le(time, c.L(recs + 4))) return 0;
    const uint32_t count = c.Lhu(opt);
    const uint32_t last = count - 1;
    if (Le(c.L(recs + 32 * count - 28), time)) return last;
    uint32_t lo = 0, hi = last;
    while (static_cast<int32_t>(hi - lo) >= 2) {
        const uint32_t mid = (lo + hi) >> 1;
        if (Lt(time, c.L(recs + 32 * mid + 4))) hi = mid;
        else lo = mid;
    }
    return lo;
}
uint32_t OptRecord(const Cam& c, uint32_t opt, uint32_t time) { return c.L(opt + 4) + 32 * OptSelect(c, opt, time); }   // 0x0042a3d8
uint32_t OptNext(const Cam& c, uint32_t opt, uint32_t rec) {   // 0x0042a408
    const uint32_t next = rec + 32;
    return next < c.L(opt + 4) + 32 * c.Lhu(opt) ? next : 0;
}
// 0x0042a290(rec, time): time inside the record (clamped when byte +20, else wrapped by the length +12).
uint32_t RecTime(const Cam& c, uint32_t rec, uint32_t time) {
    if (c.Lbu(rec + 20)) return ee::FpuMin(time, Add(c.L(rec + 4), c.L(rec + 12)));
    const uint32_t len = c.L(rec + 12), begin = c.L(rec + 4);
    uint32_t t = Sub(time, begin);
    if (!Eq(len, kZero)) {
        const uint32_t periods = MotionFloor(Div(t, len));
        t = Sub(t, Mul(len, CvtSW(static_cast<int32_t>(periods))));
    }
    return Add(t, begin);
}
// 0x00429960(opt, time, level, dt): option time advanced by dt, stepping over sub-records of a lower level.
uint32_t OptAdvance(const Cam& c, uint32_t opt, uint32_t time, int32_t level, uint32_t dt) {
    uint32_t s0 = OptRecord(c, opt, time);
    if (!s0) return c.L(opt + 8);
    uint32_t f20 = Add(time, dt);
    if (c.Ls(s0 + 28) < level) {
        const uint32_t s3 = s0;
        s0 = OptRecord(c, opt, f20);
        if (c.Lbu(s0 + 19) >= 2 && c.Ls(s0 + 28) < level) {
            s0 = OptNext(c, opt, s0);
            if (!s0) return c.L(opt + 8);
            f20 = c.L(s0 + 4);
        }
        if (!s0) return c.L(opt + 8);
        if (s3 != s0) {
            while (c.Lbu(s0 + 19) != 0 && c.Ls(s0 + 28) < level) {
                s0 = OptNext(c, opt, s0);
                if (!s0) return c.L(opt + 8);
                f20 = c.L(s0 + 4);
            }
        }
        if (s3 != s0) return f20;
        if (c.Ls(s0 + 28) < level) return f20;
    }
    uint32_t t = RecTime(c, s0, f20);
    if (Le(Add(c.L(s0 + 4), c.L(s0 + 12)), t)) t = Sub(t, Mul(dt, kMilli));
    return t;
}

// 0x00429bc0 with the record of 0x00427800 / 0x003ebc10 {time, dt, seq, -, loop 0, level}: the advanced time.
bool MotAdvance(const Cam& c, uint32_t motion, int32_t seq, uint32_t time, uint32_t dt, int32_t level, uint32_t* out) {
    if (seq < 0) { *out = kZero; return true; }
    const uint32_t s = c.L(motion + 0x1c) + 16u * static_cast<uint32_t>(seq);
    const uint32_t group = c.L(motion + 0x10) + 16u * static_cast<uint32_t>(c.Lh(s + 4));
    if (c.Lh(s + 6) >= 0) {
        const uint32_t node = c.L(group + 4) + 32u * static_cast<uint32_t>(c.Lh(s + 6));
        const uint32_t t = Add(time, dt), end = c.L(node);
        *out = Lt(end, t) ? end : t;   // loop flag 0: clamp at the node end
        return true;
    }
    if (c.Lh(s + 8) < 0) return false;
    const uint32_t opt = c.L(group + 8) + 32u * static_cast<uint32_t>(c.Lh(s + 8));
    const uint32_t t = OptAdvance(c, opt, time, level, dt);
    const uint32_t dur = c.L(opt + 8);
    *out = Le(dur, t) ? dur : t;   // loop flag 0: clamp at the duration
    return true;
}

// 0x00486388 + 0x004861a8 through 0x0042dc00: cubic key segment of `curve` at `time`; the cached key pointer at
// curve +4 is updated.
uint32_t CurveEval(Cam& c, uint32_t curve, uint32_t time) {
    const uint32_t keys = curve + 8, end = keys + 4 * c.L(curve);
    uint32_t p = c.L(curve + 4);
    if (end <= p + 16) p = keys;
    uint32_t r = p;
    if (Lt(time, c.L(p))) {
        r = keys;
        for (uint32_t q = p - 16; q >= keys && q < p; q -= 16)
            if (Le(c.L(q), time)) { r = q; break; }
    } else if (Lt(c.L(p + 16), time)) {
        uint32_t q = p + 16;
        for (;;) {
            const uint32_t q2 = q;
            q = q2 + 16;
            if (end <= q) { r = q2 - 16; break; }
            if (Le(time, c.L(q))) { r = q2; break; }
        }
    }
    if (!r) Refuse("0x0042dc00: empty curve (0x004860e8 path) not ported");
    c.S(curve + 4, r);
    std::array<uint32_t, 6> key;
    for (uint32_t i = 0; i < 6; ++i) key[i] = c.L(r + 4 * i);
    return MotionCurveSegment(time, key);
}
// 0x0042daa0(channel, time): curve of the channel (0x0042d9f0) evaluated at time.
uint32_t ChannelEval(Cam& c, uint32_t ch, uint32_t time) {
    const uint32_t count = c.L(ch);
    uint32_t idx = 0;
    if (!Le(time, c.L(c.L(ch + 12) + 8))) {
        idx = count - 1;
        if (!Le(c.L(c.L(ch + 8 + 4 * count) + 8), time)) {
            uint32_t lo = 0, hi = count - 1;
            while (static_cast<int32_t>(hi - lo) >= 2) {
                const uint32_t mid = (lo + hi) >> 1;
                if (Lt(time, c.L(c.L(ch + 12 + 4 * mid) + 8))) hi = mid;
                else lo = mid;
            }
            idx = lo;
        }
    }
    return CurveEval(c, c.L(ch + 12 + 4 * idx), time);
}

// 0x00427cd8 / 0x00428298 (CameraCheckCallBack vtable 0x00686f40 / PerspectiveCheckCallBack 0x006877a0): the operand
// values of the first command `target` (11: 9 floats, camera; 10: 1 float, perspective) of sequence `seq` at `time`,
// position 0. The other commands' skip virtuals return 1 (operands skipped, not evaluated). False = not found.
bool MotQuery(Cam& c, uint32_t motion, int32_t seq, uint32_t time, uint8_t target, uint32_t* out) {
    if (seq < 0 || seq >= static_cast<int32_t>(c.Lhu(motion + 0x16))) return false;   // 0x0042a220
    const uint32_t s = c.L(motion + 0x1c) + 16u * static_cast<uint32_t>(seq);
    const uint32_t group = c.L(motion + 0x10) + 16u * static_cast<uint32_t>(c.Lh(s + 4));
    uint32_t node = 0, t = 0;
    if (c.Lh(s + 6) >= 0) {   // 0x0042d430 + 0x0042c300
        node = c.L(group + 4) + 32u * static_cast<uint32_t>(c.Lh(s + 6));
        t = MotionNodeTime(time, c.L(node), c.L(node + 4));
    } else if (c.Lh(s + 8) >= 0) {   // 0x0042a4a8 + 0x0042c348 (position 0: one node, blend 0)
        const uint32_t opt = c.L(group + 8) + 32u * static_cast<uint32_t>(c.Lh(s + 8));
        uint32_t ot = MotionOptionTime(time, c.L(opt + 8));
        const uint32_t rec = OptRecord(c, opt, ot);
        const uint32_t begin = c.L(rec + 4);
        if (c.Lbu(rec + 18)) ot = Sub(Add(begin, Add(begin, c.L(rec + 12))), ot);
        if (c.Lhu(rec + 16) == 0) Refuse("0x0042c348: option record without nodes");
        const int16_t n1 = c.Lh(c.L(rec));
        t = Add(Sub(ot, begin), c.L(rec + 8));
        node = c.L(group + 4) + 32u * static_cast<uint32_t>(n1);
    } else {
        return false;
    }
    // 0x0042b440 on the program of the group (+0xc)
    uint32_t p = c.L(group + 12);
    const uint32_t table = c.L(node + 0x18);
    for (;;) {
        const uint8_t op = c.Lbu(p++);
        if (op == 1) return false;
        if (op == 0 || op == 2 || op == 3) continue;
        if (op == 4) {
            if (target == 11 && Strcmp(c, p, 0x006a4cd8u) == 0)   // "CAMERA": found with the stack's previous values
                Refuse("0x0042ad48: CAMERA node before the look-at command not ported");
            while (c.Lbu(p++)) {}
            continue;
        }
        if (op > 0x13) Refuse("0x0042b440: unknown Mot1 command");
        if (op == 0x11 || op == 0x12) Refuse("0x0042b440: named vector skip path not ported");
        uint32_t mask, count = 1;
        if (op == 0x0b) { mask = c.Lbu(p) | (c.Lbu(p + 1) << 8); p += 2; count = 9; }
        else {
            if (op >= 0x0c && op <= 0x0f) ++p;
            mask = c.Lbu(p++);
            if (op == 5 || op == 9 || op == 0x0f || op == 0x13) count = 3;
            else if (op >= 0x0c && op <= 0x0e) count = 4;
            if (op == 0x10) while (c.Lbu(p++)) {}
        }
        if (op != target) {   // 0x0042d780
            for (uint32_t i = 0; i < count; ++i) p += (mask >> i & 1) ? 2 : 4;
            continue;
        }
        for (uint32_t i = 0; i < count; ++i) {   // 0x0042d688
            if (mask >> i & 1) {
                const uint32_t index = c.Lbu(p) | (c.Lbu(p + 1) << 8);
                p += 2;
                out[i] = ChannelEval(c, c.L(table + 4 * index), t);
            } else {
                out[i] = c.Lbu(p) | (c.Lbu(p + 1) << 8) | (c.Lbu(p + 2) << 16) | (static_cast<uint32_t>(c.Lbu(p + 3)) << 24);
                p += 4;
            }
        }
        return true;
    }
}

// 0x0037d5b0(time, replay, &dt): countdown level of the remaining time (tables 0x00621270 / 0x00621290 of
// {time, level} pairs ending with a negative time); dt = 1/60 inside a listed interval, else 0.
int32_t PathLevel(const Cam& c, uint32_t time, bool replay, uint32_t* dt) {
    uint32_t t = replay ? 0x00621290u : 0x00621270u;
    *dt = kZero;
    if (Lt(time, kZero)) return c.Ls(t + 4);
    for (;; t += 8) {
        const uint32_t f1 = c.L(t);
        if (Lt(f1, kZero)) return c.Ls(t + 4);
        if (Lt(time, f1)) { *dt = kSixtieth; return c.Ls(t + 4); }
    }
}

// 0x003fe358(course, point, &index): course height under point + 3 m up (0x00395910 -> 0x00395930 -> 0x003e5a30);
// 0.0 and index -1 on a miss. sp = its frame.
uint32_t CourseHeight(Cam& c, uint32_t course, uint32_t point, int32_t* index) {
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    Vu0MatTranslate(c.vu(), c.spr(), Neg(c.L(point)), Neg(Add(c.L(point + 4), kThree)), Neg(c.L(point + 8)));
    Vu0MatInvertRigid(c.vu(), c.spr());
    const uint32_t in[4] = {kZero, kZero, kZero, kOne};
    uint32_t q[4];
    Vu0MatTransformPoint(c.vu(), q, in);
    uint32_t height = kZero;
    {
        gt4::game::course::Runway r;
        const uint32_t rnw = c.L(c.L(course + 4) + 220);   // 0x00396800
        if (rnw >= 0x02000000u || !r.Attach(c.g().At(rnw), 0x02000000u - rnw)) Refuse("0x00395930: no runway");
        gt4::game::course::HitRecord hit;
        std::memset(hit.w, 0, sizeof hit.w);
        hit.w[11] = 0xffffffffu;   // 0x00395930: triangle / cell halves preset to -1
        const uint32_t probe[3] = {q[0], Add(q[1], kOne), q[2]};
        if (gt4::game::course::RaycastDown(r, &hit, probe)) {
            *index = static_cast<int32_t>(hit.w[11]);
            const uint32_t nx = hit.w[7], ny = hit.w[8], nz = hit.w[9], d = hit.w[10];
            if (*index >= 0 && !Eq(ny, kZero))
                height = Div(Neg(Add(Add(Mul(q[0], nx), Mul(q[2], nz)), d)), ny);
        } else {
            *index = -1;
        }
    }
    Vu0Pop(c);
    Vu0Unlock(c);
    return height;
}

// 0x003952c0 / 0x00395228 (course, 0): grid slot record (as 0x00396800 -> runway +92, or the layout's list when
// course +176 >= 0) and its yaw + pi.
uint32_t GridSlot(const Cam& c, uint32_t course, uint32_t i) {
    const uint32_t rw = c.L(c.L(course + 4) + 220);
    const int32_t layout = c.Ls(course + 176);
    if (layout < 0) return c.L(rw + 92) + 16 * i;
    return c.L(c.L(rw + 156) + 32u * static_cast<uint32_t>(layout) + 24) + 16 * i;
}

uint8_t* V(uint32_t* a) { return reinterpret_cast<uint8_t*>(a); }

} // namespace

// CameraPathanim::vf39 0x0037d338(cam, view, course, frames, replay): start.
void PathanimStart(Cam& c, uint32_t cam, uint32_t view, uint32_t course, int32_t frames, uint32_t replay) {
    CameraVariableReset(c, cam);   // 0x00378cb8
    c.S(cam + 328, 6);
    c.S(cam + 232, frames > 0 ? 1u : 3u);
    c.S(cam + 384, course);
    c.S(cam + 404, 0xffffffffu);
    c.S(cam + 396, 0);
    for (uint32_t o : {408u, 420u, 432u, 444u})
        for (uint32_t k = 0; k < 12; k += 4) c.S(cam + o + k, 0);
    {
        uint64_t w = c.Ld(cam + 464);
        w = (w & ~0xffull) | (replay & 0xffu);
        w &= 0xffffffffffff00ffull;
        c.Sd(cam + 464, w);
    }
    if (!course) return;
    c.S(cam + 396, static_cast<uint32_t>(replay ? frames + 60 : frames - 60));
    const uint32_t pack = c.L(course + 4);
    // 0x003ebba0(cam + 388, motion, name): {sequence, time 0}
    const uint32_t motion = c.L(pack + (replay ? 212u : 208u));
    const uint32_t name = replay ? 0x0069fb48u : 0x0069fb60u;
    if (motion) {
        c.S(cam + 392, 0);
        c.S(cam + 388, static_cast<uint32_t>(MotFind(c, motion, name)));
    }
    if (!replay) {
        c.Sd(cam + 464, c.Ld(cam + 464) & 0xffffffffffff00ffull);
        const uint32_t car = c.L(view + 16);
        if (car && (c.L(car + 13380) & 1)) c.Sd(cam + 464, c.Ld(cam + 464) | 0x100u);
    }
    if (c.L(view + 8) == 1 && c.L(view + 16)) {
        const uint32_t car = c.L(c.L(view + 16) + 24);
        c.S(cam + 408, CarBlend(c, car, 0x8a4, 0x888, kZero));   // 0x00344798
        c.S(cam + 412, CarBlend(c, car, 0x8a8, 0x88c, kZero));   // 0x003447f8
        c.S(cam + 416, CarBlend(c, car, 0x8ac, 0x890, kZero));   // 0x00344828
        c.S(cam + 420, Mul(Neg(CarBlend(c, car, 0x8c4, 0x674, kZero)), kDeg));   // 0x003448b8
    }
    // 0x003fca08(cam + 432, &angle, course, 0): grid slot 0 and its yaw
    {
        const uint32_t slot = GridSlot(c, course, 0) & ~15u;   // 0x003952c0 (lq)
        c.S(cam + 432, c.L(slot));
        c.S(cam + 436, c.L(slot + 4));
        c.S(cam + 440, c.L(slot + 8));
        const uint32_t yaw = Mul(Add(c.L(GridSlot(c, course, 0) + 12), kPi), kDeg);   // 0x00395228
        const uint32_t angle = GeoWrap360(Sub(k360, yaw));
        c.S(cam + 444, angle);
    }
    int32_t index = -1;
    const uint32_t h = CourseHeight(c, course, cam + 432, &index);
    c.S(cam + 436, index < 0 ? c.L(cam + 412) : h);
}

// CameraPathanim::vf10 0x0037d620(cam): frame update; returns 1. sp = its frame (336 bytes).
uint32_t PathanimUpdate(Cam& c, uint32_t cam, uint32_t sp) {
    const uint32_t pack = c.L(c.L(cam + 384) + 4);
    uint32_t eye[3] = {kZero, kZero, kZero}, target[3] = {kZero, kZero, kOne}, up[3] = {kZero, kOne, kZero};
    uint32_t fov = kSixty, remaining = kZero;
    bool changed = false, gridView = false;
    c.S(cam + 460, kZero);
    if (c.Ls(cam + 396) >= 0) {
        const int32_t v = c.Ls(cam + 396) - 1;
        c.S(cam + 396, static_cast<uint32_t>(v));
        remaining = Div(CvtSW(v), kSixty);
    }
    const bool replay = c.Lbu(cam + 464) != 0;
    uint32_t dt = kZero;
    const int32_t level = PathLevel(c, remaining, replay, &dt);
    if (c.Ls(cam + 320) < 2) dt = kZero;
    uint8_t mirror = 0;
    if (!replay) {
        mirror = c.Lbu(cam + 465);
        if (level == 1) { mirror = 0; gridView = true; }
    }
    const uint32_t motion = c.L(pack + (replay ? 212u : 208u));
    const uint32_t st = cam + 388;
    // 0x003ebc10(dt, st, motion, level)
    if (motion && c.Ls(st) >= 0) {
        uint32_t t = 0;
        if (MotAdvance(c, motion, c.Ls(st), c.L(st + 4), dt, level, &t)) c.S(st + 4, t);
    }
    if (level != c.Ls(cam + 404)) {
        changed = true;
        c.Sd(cam + 360, c.Ld(cam + 360) & 0xffffffff00ffffffull);
        c.S(cam + 400, 0);   // 0x003ebc88 before it only reads
    }
    // 0x003ebce8(st, motion, -, out)
    uint32_t look[9];
    bool found = false, persp = false;
    uint32_t fovRad = 0;
    if (motion && c.Ls(st) >= 0) {
        found = MotQuery(c, motion, c.Ls(st), c.L(st + 4), 11, look);
        persp = MotQuery(c, motion, c.Ls(st), c.L(st + 4), 10, &fovRad);
    }
    if (found)
        for (uint32_t k = 0; k < 3; ++k) { eye[k] = look[k]; target[k] = look[3 + k]; up[k] = look[6 + k]; }
    if (mirror) { eye[0] = Neg(eye[0]); target[0] = Neg(target[0]); up[0] = Neg(up[0]); }
    if (persp) fov = Div(Mul(fovRad, k180), kPi);
    // frame locals (sp +48 eye, +64 target, +80 up, +96 direction, +112 side, +128 dt, +144 matrix)
    uint32_t dir[3] = {target[0], target[1], target[2]};   // 0x005f5040
    GeoSubAssign(V(dir), V(eye));                         // 0x005f5268
    const uint32_t dist = ee::FpuSqrt(GeoLengthSquared(V(dir)), nullptr);
    for (uint32_t& d : dir) d = Neg(d);
    GeoNormalize(V(dir));                                 // 0x0036e9d8
    uint32_t side[3];
    GeoCross(V(side), V(up), V(dir));                     // 0x0036e950
    GeoNormalize(V(side));
    GeoCross(V(up), V(dir), V(side));
    GeoNormalize(V(up));
    c.S(cam + 8, dist);
    c.S(cam + 12, fov);
    for (uint32_t k = 0; k < 3; ++k) {
        c.S(sp + 48 + 4 * k, eye[k]);
        c.S(sp + 64 + 4 * k, target[k]);
        c.S(sp + 80 + 4 * k, up[k]);
        c.S(sp + 96 + 4 * k, dir[k]);
        c.S(sp + 112 + 4 * k, side[k]);
    }
    c.S(sp + 128, dt);
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    const uint32_t m[16] = {side[0], up[0], dir[0], kZero, side[1], up[1], dir[1], kZero,
                            side[2], up[2], dir[2], kZero, kZero, kZero, kZero, kOne};
    for (uint32_t i = 0; i < 16; ++i) c.S(sp + 144 + 4 * i, m[i]);
    Vu0MatLoad(c.vu(), c.spr(), m);                       // 0x004a74b4
    Vu0MatTranslate(c.vu(), c.spr(), Neg(eye[0]), Neg(eye[1]), Neg(eye[2]));
    const uint32_t base = gridView ? cam + 432 : cam + 408;
    Vu0MatRotateZ(c.vu(), c.spr(), c.L(base + 20));
    Vu0MatRotateX(c.vu(), c.spr(), c.L(base + 16));
    Vu0MatRotateY(c.vu(), c.spr(), c.L(base + 12));
    Vu0MatTranslate(c.vu(), c.spr(), Neg(c.L(base)), Neg(c.L(base + 4)), Neg(c.L(base + 8)));
    MatStoreGuest(c, cam + 256);
    Vu0Pop(c);
    Vu0Unlock(c);
    c.S(sp + 208, changed ? 1u : 0u);
    c.S(sp + 212, gridView ? 1u : 0u);
    c.S(cam + 236, 0);
    if (changed) c.Sd(cam + 360, c.Ld(cam + 360) & 0xffffffff00ffffffull);
    if (c.Ls(cam + 396) < 0) {
        c.S(cam + 232, 3);
        if (!replay) c.S(cam + 460, kOne);
    }
    c.S(cam + 404, static_cast<uint32_t>(level));
    return 1;
}

// Exported Mot1 helpers (game/camera/mot_query.h; used by the pit crew, game/race/pit_crew.cpp).
uint32_t MotOptRecordAt(const Cam& c, uint32_t opt, uint32_t time) { return OptRecord(c, opt, time); }
uint32_t MotOptAdvanceBy(const Cam& c, uint32_t opt, uint32_t time, int32_t level, uint32_t dt) {
    return OptAdvance(c, opt, time, level, dt);
}
uint32_t MotStrcmp(const Cam& c, uint32_t a, uint32_t b) { return Strcmp(c, a, b); }
uint32_t MotChannelEval(Cam& c, uint32_t ch, uint32_t time) { return ChannelEval(c, ch, time); }

// 0x004094c8: sample the license concourse camera, then place it in the finish frame.
void ConcourseCameraSample(Cam& c, uint32_t p) {
    if (!c.L(p + 0x18) || !c.L(p + 0x3c) || c.Ls(p + 0x24) < 2) {
        c.S(p + 0x78, 0);
        c.S(p + 0x7c, 0);
        return;
    }
    // The existing Mot1 evaluator implements the original position-zero query.
    if (c.L(p + 0x44)) Refuse("concourse camera: nonzero Mot1 blend position not ported");
    const uint32_t motion = c.L(c.L(p + 4) + 8), time = c.L(p + 0x48);
    const int32_t seq = c.Ls(p + 0x40);
    uint32_t look[9];
    const bool found = MotQuery(c, motion, seq, time, 11, look);
    c.S(p + 0x78, found ? 1 : 0);
    if (found) {
        uint32_t quat[4] = {};
        LibmSinCos(Mul(c.L(p + 0x38), kHalf), &quat[1], &quat[3]);
        for (uint32_t v = 0; v < 3; ++v) {
            uint32_t rotated[3];
            GeoQuatRotate(reinterpret_cast<const uint8_t*>(quat), reinterpret_cast<uint8_t*>(rotated),
                          reinterpret_cast<const uint8_t*>(look + 3 * v));
            for (uint32_t k = 0; k < 3; ++k)
                c.S(p + 0x4c + 12 * v + 4 * k, v < 2 ? Add(rotated[k], c.L(p + 0x2c + 4 * k)) : rotated[k]);
        }
    }
    uint32_t perspective;
    const bool hasPerspective = MotQuery(c, motion, seq, time, 10, &perspective);
    if (hasPerspective) c.S(p + 0x70, perspective);
    c.S(p + 0x7c, hasPerspective ? 1 : 0);
}

} // namespace gt4::game::camera
