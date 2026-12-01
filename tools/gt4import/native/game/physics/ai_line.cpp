#include "game/physics/ai_line.h"

#include "ee/fpu.h"
#include "game/math/libm.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }   // mul.s fd, fs, ft -> Mul(fs, ft)
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kFive = 0x40a00000u, kTwoPi = 0x40c90fdau;

uint32_t Dist(const GuestRam& g, uint32_t p) { return g.U32(p + 0x14); }
} // namespace

uint32_t AiLineCourseLength(const GuestRam& g, uint32_t lineSet) {
    // 0x0046a0b0 -> 0x00395400(*(lineSet)) -> *(*(obj + 4) + 0xdc) (0x00396800) -> +0x14
    const uint32_t obj = g.U32(lineSet);
    const uint32_t runway = g.U32(g.U32(obj + 4) + 0xdc);
    return g.U32(runway + 0x14);
}

AiLineDesc AiLineDescribe(const GuestRam& g, uint32_t lineSet, int32_t line) {
    return gt4::game::CourseLineDescribe(g.Words(), lineSet, line);
}

uint32_t AiLinePoint(const AiLineDesc& d, int32_t index) { return gt4::game::CourseLinePoint(d, index); }

namespace {

// Core of 0x0046b310 with host outputs.
int32_t FindSegment(const GuestRam& g, const AiLineDesc& d, int32_t hint, int32_t* outEnd, int32_t* outStart,
                    uint32_t distance) {
    const int32_t n = static_cast<int32_t>(d.count);
    if (FpuLt(distance, Dist(g, AiLinePoint(d, 0)))) {
        *outStart = n - 1;
        *outEnd = 0;
        return 1;
    }
    if (FpuLe(Dist(g, AiLinePoint(d, n - 1)), distance)) {
        *outStart = n - 1;
        *outEnd = 0;
        return 2;
    }
    int32_t s4 = hint, s3 = 0;
    while (!(n < s3)) {
        const int32_t v1 = s4 + s3;
        int32_t s0 = s4 - s3;
        const bool odd = (s3 & 1) != 0;
        ++s3;
        if (odd) s0 = v1;
        const bool lt = s0 < n;
        const int32_t w = s0 - n;
        s4 = s0;
        if (s0 >= 0) {
            if (!lt) s0 = w;
        } else {
            s0 = s0 + n;
        }
        if (s0 == 0) continue;
        int32_t s1 = s0 - 1;
        s1 = (s1 < 0 ? 1 : 0) * n + s1;
        if (!FpuLe(Dist(g, AiLinePoint(d, s1)), distance)) continue;
        if (FpuLt(distance, Dist(g, AiLinePoint(d, s0)))) {
            *outStart = s1;
            *outEnd = s0;
            return 3;
        }
    }
    return 0;
}

struct PointResult {
    uint32_t x, y, h;
    int32_t tagStart, tagEnd;
};

// Core of 0x0046b480. Returns the start index or -1; `r` receives the outputs that were written.
int32_t PointAt(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t distance, PointResult* r,
                bool* wroteXyh) {
    const uint32_t len = AiLineCourseLength(g, lineSet);
    r->tagStart = 0;
    r->tagEnd = 0;
    *wroteXyh = false;
    uint32_t d = distance;
    if (FpuLt(d, 0)) d = Add(d, len);
    else if (FpuLe(len, d)) d = Sub(d, len);
    const AiLineDesc desc = AiLineDescribe(g, lineSet, line);
    int32_t end = 0, start = 0;
    const int32_t code = FindSegment(g, desc, hint, &end, &start, d);
    const uint32_t b = AiLinePoint(desc, start), a = AiLinePoint(desc, end);
    uint32_t num, den;
    if (code == 1) {
        const uint32_t ad = Dist(g, a), bd = Dist(g, b);
        num = Sub(Add(d, len), bd);
        den = Sub(Add(ad, len), bd);
    } else if (code == 2) {
        const uint32_t ad = Dist(g, a), bd = Dist(g, b);
        num = Sub(d, bd);
        den = Sub(Add(ad, len), bd);
    } else if (code == 3) {
        const uint32_t bd = Dist(g, b), ad = Dist(g, a);
        num = Sub(d, bd);
        den = Sub(ad, bd);
    } else {
        return -1;
    }
    const uint32_t t = Div(num, den);
    const uint32_t bx = g.U32(b + 4), by = g.U32(b + 8), ax = g.U32(a + 4), ay = g.U32(a + 8);
    if (g.U8(b) == 0) {
        r->x = Add(Mul(t, Sub(ax, bx)), bx);
        r->y = Add(Mul(t, Sub(ay, by)), by);
    } else {
        const uint32_t heading = g.U32(b + 0x24);
        const uint32_t ns = FpuNeg(LibmSin(heading));
        const uint32_t c = LibmCos(heading);
        uint32_t rad = g.U32(b + 0x18);
        const uint32_t cx = Sub(bx, Mul(c, rad));
        const uint32_t cy = Add(by, Mul(ns, rad));
        uint32_t a1 = LibmAtan2(Sub(cx, bx), Sub(by, cy));
        uint32_t a2 = LibmAtan2(Sub(cx, ax), Sub(ay, cy));
        uint32_t ang;
        if (FpuLt(0, rad)) {
            if (FpuLt(a2, a1)) a2 = Add(a2, kTwoPi);
            ang = Sub(a2, a1);
        } else {
            rad = FpuNeg(rad);
            if (FpuLt(a1, a2)) a1 = Add(a1, kTwoPi);
            ang = Sub(a2, a1);
        }
        ang = Add(a1, Mul(t, ang));
        r->x = Sub(cx, Mul(LibmSin(ang), rad));
        r->y = Add(cy, Mul(LibmCos(ang), rad));
    }
    const uint32_t bh = g.U32(b + 0xc);
    r->h = Add(Mul(t, Sub(g.U32(a + 0xc), bh)), bh);
    *wroteXyh = true;
    r->tagStart = g.S16(b + 0x10);
    r->tagEnd = g.S16(a + 0x10);
    return start;
}

// Core of 0x0046b7b8.
int32_t PointAtPit(const GuestRam& g, uint32_t lineSet, int32_t line, uint32_t distance, PointResult* r,
                   bool* wroteXyh) {
    const uint32_t len = AiLineCourseLength(g, lineSet);
    uint32_t t = 0;
    r->tagStart = 0;
    r->tagEnd = 0;
    *wroteXyh = false;
    uint32_t d = distance;
    if (FpuLt(d, 0)) d = Add(d, len);
    else if (FpuLe(len, d)) d = Sub(d, len);
    if (FpuLt(d, Mul(len, kHalf))) d = Add(d, len);
    const AiLineDesc desc = AiLineDescribe(g, lineSet, line);
    const int32_t n = static_cast<int32_t>(desc.count);
    if (FpuLt(d, Dist(g, AiLinePoint(desc, 0)))) return -1;
    const int32_t last = n - 1;
    if (FpuLe(Dist(g, AiLinePoint(desc, last)), d)) return -1;
    int32_t s2 = 0, s3 = 0, v1 = 0;
    while (v1 < last) {
        s3 = v1;
        const uint32_t p = AiLinePoint(desc, s3);
        s2 = s3 + 1;
        const uint32_t q = AiLinePoint(desc, s2);
        const bool le = FpuLe(Dist(g, p), d);
        v1 = s2;
        if (!le) continue;
        if (FpuLt(d, Dist(g, q))) {
            const uint32_t span = Sub(Dist(g, q), Dist(g, p));
            t = Div(Sub(d, Dist(g, p)), span);
            break;
        }
    }
    const uint32_t p = AiLinePoint(desc, s3), q = AiLinePoint(desc, s2);
    const uint32_t px = g.U32(p + 4), py = g.U32(p + 8);
    r->x = Add(Mul(t, Sub(g.U32(q + 4), px)), px);
    r->y = Add(Mul(t, Sub(g.U32(q + 8), py)), py);
    const uint32_t ph = g.U32(p + 0xc);
    r->h = Add(Mul(t, Sub(g.U32(q + 0xc), ph)), ph);
    *wroteXyh = true;
    r->tagStart = g.S16(p + 0x10);
    r->tagEnd = g.S16(q + 0x10);
    return s3;
}

void Publish(const GuestRam& g, const PointResult& r, bool wrote, uint32_t outX, uint32_t outY, uint32_t outH,
             uint32_t outTagStart, uint32_t outTagEnd) {
    if (outTagStart) g.SetU32(outTagStart, static_cast<uint32_t>(r.tagStart));
    if (outTagEnd) g.SetU32(outTagEnd, static_cast<uint32_t>(r.tagEnd));
    if (!wrote) return;
    g.SetU32(outX, r.x);
    g.SetU32(outY, r.y);
    g.SetU32(outH, r.h);
}

} // namespace

int32_t AiLineSampleAt(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t distance, bool pit,
                       AiLineSample* out) {
    PointResult r{};
    bool wrote = false;
    const int32_t v = pit ? PointAtPit(g, lineSet, line, distance, &r, &wrote)
                          : PointAt(g, lineSet, line, hint, distance, &r, &wrote);
    out->tagStart = r.tagStart;
    out->tagEnd = r.tagEnd;
    out->written = wrote;
    if (wrote) {
        out->x = r.x;
        out->y = r.y;
        out->h = r.h;
    }
    return v;
}

int32_t AiLineFindSegment(const GuestRam& g, const AiLineDesc& d, int32_t hint, uint32_t outEnd, uint32_t outStart,
                          uint32_t distance) {
    int32_t e = 0, s = 0;
    const int32_t code = FindSegment(g, d, hint, &e, &s, distance);
    if (code != 0) {
        g.SetU32(outStart, static_cast<uint32_t>(s));
        g.SetU32(outEnd, static_cast<uint32_t>(e));
    }
    return code;
}

int32_t AiLinePointAt(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t outX, uint32_t outY,
                      uint32_t outH, uint32_t outTagStart, uint32_t outTagEnd, uint32_t distance) {
    PointResult r{};
    bool wrote = false;
    const int32_t v = PointAt(g, lineSet, line, hint, distance, &r, &wrote);
    Publish(g, r, wrote, outX, outY, outH, outTagStart, outTagEnd);
    return v;
}

int32_t AiLinePointAtPit(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t, uint32_t outX, uint32_t outY,
                         uint32_t outH, uint32_t outTagStart, uint32_t outTagEnd, uint32_t distance) {
    PointResult r{};
    bool wrote = false;
    const int32_t v = PointAtPit(g, lineSet, line, distance, &r, &wrote);
    Publish(g, r, wrote, outX, outY, outH, outTagStart, outTagEnd);
    return v;
}

uint32_t AiLookAhead(const GuestRam& g, uint32_t lineSet, uint32_t pos, int32_t line, int32_t hint, uint32_t outDx,
                     uint32_t outDy, uint32_t ahead) {
    uint32_t dx, dy;
    const uint32_t r = AiLookAheadHost(g, lineSet, pos, line, hint, &dx, &dy, ahead);
    g.SetU32(outDx, dx);
    g.SetU32(outDy, dy);
    return r;
}

uint32_t AiLookAheadHost(const GuestRam& g, uint32_t lineSet, uint32_t pos, int32_t line, int32_t hint, uint32_t* outDx,
                         uint32_t* outDy, uint32_t ahead) {
    uint32_t f20 = ahead;
    uint32_t tx = g.U32(pos), ty = g.U32(pos + 4), th = g.U32(pos + 8);   // the stack copy of pos
    (void)th;
    uint32_t dx = 0, dy = 0;
    for (int32_t s1 = 0;;) {
        const uint32_t query = Add(g.U32(pos + 0x4a4), f20);
        PointResult r{};
        bool wrote = false;
        if (line == 4) PointAtPit(g, lineSet, 4, query, &r, &wrote);
        else PointAt(g, lineSet, line, hint, query, &r, &wrote);
        if (wrote) {
            tx = r.x;
            ty = r.y;
        }
        dx = Sub(tx, g.U32(pos));
        dy = Sub(ty, g.U32(pos + 4));
        const uint32_t dist = FpuSqrt(Add(Mul(dx, dx), Mul(dy, dy)), nullptr);
        if (FpuLe(kFive, dist)) break;
        if (s1 < 9) f20 = Add(f20, kOne);
        ++s1;
        if (!(s1 < 10)) break;
    }
    *outDx = dx;
    *outDy = dy;
    return f20;
}

} // namespace gt4::game::physics
