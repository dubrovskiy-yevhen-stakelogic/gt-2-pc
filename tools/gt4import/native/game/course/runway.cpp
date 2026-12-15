#include "game/course/runway.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "ee/fpu.h"

namespace gt4::game::course {

namespace {

using namespace gt4::ee;

constexpr uint32_t kZero = 0x00000000u;
constexpr uint32_t kHalf = 0x3f000000u;
constexpr uint32_t kOne = 0x3f800000u;
constexpr uint32_t kSixtyFourth = 0x3c800000u;   // 0.015625
constexpr uint32_t k255 = 0x437f0000u;
constexpr uint32_t k127 = 0x42fe0000u;
constexpr uint32_t kFour = 0x40800000u;
constexpr uint32_t kMinusTwo = 0xc0000000u;
constexpr uint32_t kFloatMax = 0x7fffffffu;      // words at 0x006a39f4 / 0x006a39f8

// RNW4 header fields (offsets from the section start)
constexpr uint32_t kMinY = 0x24, kMaxY = 0x30, kBox = 0x20, kLength = 0x14, kCenterCount = 0x3c, kKdDepth = 0x4c;
constexpr uint32_t kPtrCenter = 0x60, kPtrSegIndex = 0x64, kPtrVerts = 0x74, kPtrTris = 0x78, kPtrCells = 0x7c,
                   kPtrKd = 0x80;

inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

// 0x003e5f40: out = a x b with the original operand order.
void Cross(uint32_t out[3], const uint32_t a[3], const uint32_t b[3]) {
    out[0] = Sub(Mul(a[1], b[2]), Mul(a[2], b[1]));
    out[1] = Sub(Mul(a[2], b[0]), Mul(a[0], b[2]));
    out[2] = Sub(Mul(a[0], b[1]), Mul(a[1], b[0]));
}

// 0x003e5fa8: (a.x*b.x + a.y*b.y) + a.z*b.z.
uint32_t Dot(const uint32_t a[3], const uint32_t b[3]) {
    return Add(Add(Mul(a[0], b[0]), Mul(a[1], b[1])), Mul(a[2], b[2]));
}

void Load3(uint32_t out[3], const Runway& r, uint32_t offset) {
    out[0] = r.U32(offset);
    out[1] = r.U32(offset + 4);
    out[2] = r.U32(offset + 8);
}

// Only reject points well outside an edge. Near cancellation the EE
// arithmetic below decides the sign, including shared edges and vertices.
struct XZ {
    float x, z;
    explicit XZ(const uint32_t* p) : x(std::bit_cast<float>(p[0])), z(std::bit_cast<float>(p[2])) {}
    bool Outside(XZ a, XZ b) const {
        const float u = (a.x - x) * (b.z - z);
        const float v = (a.z - z) * (b.x - x);
        return u - v > 0.00001f * (1.0f + std::abs(u) + std::abs(v));
    }
};

bool OutsideQuad(XZ p, XZ a, XZ b, XZ c, XZ d) {
    return a.Outside(c, p) || a.Outside(p, b) || d.Outside(b, p) || d.Outside(p, c);
}

bool HostRoad(const Runway& r) {
    return r.U32(0x0c) == 0x52325447u; // GT2R
}

} // namespace

bool Runway::Attach(const uint8_t* rnw4, size_t size) {
    if (size < 0xa0 || std::memcmp(rnw4, "RNW4", 4) != 0) return false;
    data_ = rnw4;
    size_ = size;
    base_ = U32(4);   // 0 on disc; the section's own address once 0x003e5818 relocated it
    return true;
}

uint32_t Runway::U32(uint32_t offset) const {
    uint32_t v;
    std::memcpy(&v, data_ + offset, 4);
    return v;
}

uint16_t Runway::U16(uint32_t offset) const {
    uint16_t v;
    std::memcpy(&v, data_ + offset, 2);
    return v;
}

bool LeafHit(const Runway& r, HitRecord* out, const uint32_t p0[3], const uint32_t p1[3], int leaf) {
    uint32_t best = kFloatMax;                       // $f25
    const uint32_t d[3] = {Sub(p1[0], p0[0]), Sub(p1[1], p0[1]), Sub(p1[2], p0[2])};
    const uint32_t cell = r.P(kPtrCells) + static_cast<uint32_t>(leaf) * 16;
    const int count = static_cast<int16_t>(r.U16(cell));
    int bestTri = -1;
    uint32_t n[3] = {}, s24 = 0, s22neg = 0, s21 = 0;  // $f27/$f28/$f26, $f29, $f30, $f31 of the best hit
    const uint32_t verts = r.P(kPtrVerts), tris = r.P(kPtrTris), list = r.P(cell + 8);
    const bool vertical = HostRoad(r) && p0[0] == p1[0] && p0[2] == p1[2] && FpuLt(p1[1], p0[1]);
    for (int i = 0; i < count; ++i) {
        const uint32_t tri = r.U16(list + 2 * i);
        const uint32_t t = tris + tri * 12;
        uint32_t v0[3], v1[3], v2[3];
        Load3(v0, r, verts + r.U16(t) * 16u);
        Load3(v1, r, verts + r.U16(t + 2) * 16u);
        Load3(v2, r, verts + r.U16(t + 4) * 16u);
        if (vertical) {
            const XZ p(p0), a(v0), b(v1), c(v2);
            if (p.Outside(a, b) || p.Outside(c, a) || p.Outside(b, c)) continue;
        }
        const uint32_t a[3] = {Sub(v0[0], p0[0]), Sub(v0[1], p0[1]), Sub(v0[2], p0[2])};
        uint32_t b[3] = {Sub(v1[0], p0[0]), Sub(v1[1], p0[1]), Sub(v1[2], p0[2])};
        uint32_t c[3];
        Cross(c, d, a);
        const uint32_t f24 = Dot(b, c);
        if (FpuLt(kZero, f24)) continue;
        uint32_t e[3] = {Sub(v2[0], p0[0]), Sub(v2[1], p0[1]), Sub(v2[2], p0[2])};
        const uint32_t f22 = Dot(e, c);
        if (FpuLt(f22, kZero)) continue;
        Cross(c, b, e);
        const uint32_t f21 = Dot(d, c);
        if (FpuLt(kZero, f21)) continue;
        for (int k = 0; k < 3; ++k) {
            b[k] = Sub(v1[k], v0[k]);
            e[k] = Sub(v2[k], v0[k]);
        }
        Cross(c, b, e);
        const uint32_t f20 = Dot(c, d);
        uint32_t f0 = kZero;
        if (!FpuEq(f20, kZero)) {
            f0 = Dot(c, a);
            if (FpuLt(kZero, f0)) continue;
            if (FpuLt(f0, f20)) continue;
            f0 = Div(f0, f20);
        }
        if (!FpuLt(f0, best)) continue;
        s22neg = FpuNeg(f22);
        n[0] = c[0];
        n[1] = c[1];
        n[2] = c[2];
        s24 = f24;
        s21 = f21;
        bestTri = static_cast<int>(tri);
        best = f0;
    }
    if (bestTri < 0) return false;
    uint32_t* w = out->w;
    for (int k = 0; k < 3; ++k) w[k] = Add(Mul(Sub(p1[k], p0[k]), best), p0[k]);
    w[11] = (static_cast<uint32_t>(leaf) << 16) | (static_cast<uint32_t>(bestTri) & 0xffff);
    const uint32_t t = tris + static_cast<uint32_t>(bestTri) * 12;
    const uint32_t o0 = verts + r.U16(t) * 16u, o1 = verts + r.U16(t + 2) * 16u, o2 = verts + r.U16(t + 4) * 16u;
    for (int k = 0; k < 3; ++k) {
        const uint32_t a = r.U32(o0 + 4 * k), b = r.U32(o1 + 4 * k), c = r.U32(o2 + 4 * k);
        uint32_t lo, hi;
        if (FpuLt(a, b)) {
            lo = FpuMin(a, c);
            hi = FpuMax(b, c);
        } else {
            hi = FpuMax(a, c);
            lo = FpuMin(b, c);
        }
        w[k] = FpuMax(lo, FpuMin(hi, w[k]));
    }
    w[3] = r.U8(t + 6) & 0x1fu;
    w[4] = r.U8(t + 7);
    const uint32_t f8 = Add(Add(s24, s21), s22neg);
    uint32_t len2 = Add(Mul(n[0], n[0]), Mul(n[1], n[1]));
    len2 = Add(len2, Mul(n[2], n[2]));
    const uint32_t rs = FpuRsqrt(kOne, len2, nullptr);
    {
        const uint32_t q0 = Div(FpuCvtSW(r.U8(o0 + 14)), k255);
        const uint32_t q1 = Div(FpuCvtSW(r.U8(o1 + 14)), k255);
        const uint32_t q2 = Div(FpuCvtSW(r.U8(o2 + 14)), k255);
        const uint32_t sum = Add(Mul(Sub(q1, q0), s22neg), Mul(Sub(q2, q0), s24));
        w[5] = FpuMin(FpuMax(Add(q0, Div(sum, f8)), kZero), kOne);
    }
    w[7] = Mul(n[0], rs);
    w[8] = Mul(n[1], rs);
    w[9] = Mul(n[2], rs);
    {
        const uint32_t q1 = Div(FpuCvtSW(r.U8(o1 + 15) & 0x7fu), k127);
        const uint32_t q0 = Div(FpuCvtSW(r.U8(o0 + 15) & 0x7fu), k127);
        const uint32_t q2 = Div(FpuCvtSW(r.U8(o2 + 15) & 0x7fu), k127);
        const uint32_t sum = Add(Mul(Sub(q1, q0), s22neg), Mul(Sub(q2, q0), s24));
        w[6] = FpuMin(FpuMax(Add(q0, Div(sum, f8)), kZero), kOne);
    }
    uint32_t v0[3];
    Load3(v0, r, o0);
    w[10] = FpuNeg(Dot(&w[7], v0));
    return true;
}

bool KdSegment(const Runway& r, HitRecord* out, const uint32_t box[6], const uint32_t p0[3], const uint32_t p1[3],
               int node, int level, int leaf) {
    if (level < 0) return LeafHit(r, out, p0, p1, leaf);
    const uint8_t b = r.U8(r.P(kPtrKd) + static_cast<uint32_t>(node));
    const int axis = b >> 6;
    const uint32_t t = Mul(Add(FpuCvtSW(b & 0x3fu), kHalf), kSixtyFourth);
    const uint32_t split = Add(Mul(box[axis], Sub(kOne, t)), Mul(box[axis + 3], t));
    const uint32_t d0 = Sub(p0[axis], split), d1 = Sub(p1[axis], split);
    leaf *= 2;
    uint32_t box2[6];
    std::memcpy(box2, box, sizeof box2);
    const int far = node + (1 << level);
    if (FpuLt(Mul(d0, d1), kZero)) {
        const uint32_t inv = Div(kOne, Sub(p1[axis], p0[axis]));
        const uint32_t wa = Mul(Sub(split, p0[axis]), inv);
        const uint32_t wb = Mul(d1, inv);
        uint32_t mid[3];
        mid[2] = Add(Mul(wb, p0[2]), Mul(wa, p1[2]));
        mid[0] = Add(Mul(wb, p0[0]), Mul(wa, p1[0]));
        mid[1] = Add(Mul(wb, p0[1]), Mul(wa, p1[1]));
        mid[axis] = split;
        if (FpuLt(d0, kZero)) {
            box2[axis + 3] = split;
            if (KdSegment(r, out, box2, p0, mid, node + 1, level - 1, leaf)) return true;
            box2[axis] = split;
            box2[axis + 3] = box[axis + 3];
            return KdSegment(r, out, box2, mid, p1, far, level - 1, leaf + 1);
        }
        box2[axis] = split;
        if (KdSegment(r, out, box2, p0, mid, far, level - 1, leaf + 1)) return true;
        box2[axis] = box[axis];
        box2[axis + 3] = split;
        return KdSegment(r, out, box2, mid, p1, node + 1, level - 1, leaf);
    }
    if (FpuLt(d0, kZero)) {
        box2[axis + 3] = split;
        return KdSegment(r, out, box2, p0, p1, node + 1, level - 1, leaf);
    }
    box2[axis] = split;
    return KdSegment(r, out, box2, p0, p1, far, level - 1, leaf + 1);
}

bool RaycastDown(const Runway& r, HitRecord* out, const uint32_t point[3]) {
    const uint32_t minY = r.U32(kMinY);
    if (FpuLt(point[1], minY)) return false;
    const uint32_t maxY = r.U32(kMaxY);
    const uint32_t y = FpuLt(maxY, point[1]) ? maxY : point[1];
    const uint32_t p0[3] = {point[0], y, point[2]};
    const uint32_t p1[3] = {point[0], minY, point[2]};
    uint32_t box[6];
    for (int k = 0; k < 6; ++k) box[k] = r.U32(kBox + 4 * k);
    return KdSegment(r, out, box, p0, p1, 0, static_cast<int>(r.U16(kKdDepth)) - 1, 0);
}

bool QuadParam(uint32_t out[3], const uint32_t p[3], const uint32_t a[3], const uint32_t b[3], const uint32_t c[3],
               const uint32_t d[3]) {
    const uint32_t f17 = Sub(c[0], a[0]), f15 = Sub(c[2], a[2]);
    const uint32_t f19 = Sub(b[0], d[0]), f18 = Sub(b[2], d[2]);
    if (FpuEq(f17, kZero) && FpuEq(f15, kZero) && FpuEq(f19, kZero) && FpuEq(f18, kZero)) return false;
    const uint32_t f12 = Sub(p[0], a[0]), f8 = Sub(p[2], a[2]);
    const uint32_t f6 = Sub(Mul(f8, f17), Mul(f12, f15));
    if (FpuLt(kZero, f6)) return false;
    const uint32_t f10 = Sub(b[0], a[0]), f9 = Sub(b[2], a[2]);
    const uint32_t f11 = Sub(Mul(f8, f10), Mul(f12, f9));
    if (FpuLt(f11, kZero)) return false;
    const uint32_t f7 = Sub(p[0], d[0]), f5 = Sub(p[2], d[2]);
    if (FpuLt(kZero, Sub(Mul(f5, f19), Mul(f7, f18)))) return false;
    const uint32_t f4 = Sub(c[0], d[0]), f2 = Sub(c[2], d[2]);
    if (FpuLt(Sub(Mul(f5, f4), Mul(f7, f2)), kZero)) return false;
    const uint32_t g3 = Sub(FpuNeg(f4), f10), g7 = Sub(FpuNeg(f2), f9);
    const uint32_t g8 = Sub(Mul(f8, g3), Mul(f12, g7));
    if (FpuEq(f17, kZero) && FpuEq(f15, kZero)) {
        const uint32_t den = Sub(Mul(f9, g3), Mul(f10, g7));
        out[0] = Div(FpuNeg(f11), g8);
        out[1] = Div(g8, den);
    } else {
        const uint32_t h1 = Mul(f10, f15);
        const uint32_t h2 = Sub(Mul(f9, f17), h1);
        const uint32_t h3 = Sub(Mul(f15, g3), Mul(f17, g7));
        const uint32_t s = Add(g8, h2);
        const uint32_t root = FpuSqrt(Add(Mul(s, s), Mul(Mul(f11, kFour), h3)), nullptr);
        const uint32_t v = Div(Mul(f11, kMinusTwo), Sub(s, root));
        const uint32_t u = Div(Add(f6, f6), Sub(Sub(h2, g8), root));
        out[1] = v;
        out[0] = u;
    }
    const uint32_t u = out[0], v = out[1];
    const uint32_t uv = Mul(u, v), omv = Sub(kOne, v), omu = Sub(kOne, u);
    const uint32_t wb = Mul(u, omv), wa = Mul(omu, omv), wc = Mul(omu, v);
    const uint32_t y = Add(Add(Add(Mul(wa, a[1]), Mul(wb, b[1])), Mul(wc, c[1])), Mul(uv, d[1]));
    out[2] = Sub(p[1], y);
    return true;
}

uint32_t CourseDistance(const Runway& r, const uint32_t point[3], uint16_t state[2]) {
    int16_t cell = static_cast<int16_t>(state[1]);
    if (cell <= 0) {
        HitRecord hit;
        std::memset(&hit, 0, sizeof hit);
        hit.w[11] = 0xffffffffu;
        if (!RaycastDown(r, &hit, point)) return kZero;
        state[0] = static_cast<uint16_t>(hit.w[11]);
        state[1] = static_cast<uint16_t>(hit.w[11] >> 16);
        cell = static_cast<int16_t>(state[1]);
    }
    const uint32_t entry = r.P(kPtrCells) + static_cast<uint32_t>(static_cast<int32_t>(cell) * 16);
    const int start = static_cast<int16_t>(r.U16(entry + 4));
    const int end = start + static_cast<int16_t>(r.U16(entry + 2));
    uint32_t best = kFloatMax, result = kZero;
    const uint32_t centers = r.P(kPtrCenter), segIndex = r.P(kPtrSegIndex);
    const uint32_t count = r.U16(kCenterCount);
    const bool host = HostRoad(r);
    for (int s = start; s < end; ++s) {
        const int seg = static_cast<int16_t>(r.U16(segIndex + 2u * static_cast<uint32_t>(s)));
        const uint32_t o3 = centers + static_cast<uint32_t>(seg * 40);
        const uint32_t next = static_cast<uint32_t>(seg + 1);
        const uint32_t o0 = next == count ? centers : centers + next * 40;
        uint32_t left[3], nextLeft[3], mid[3], nextMid[3], right[3], nextRight[3], q[3];
        Load3(left, r, o3);
        Load3(nextLeft, r, o0);
        Load3(mid, r, o3 + 12);
        Load3(nextMid, r, o0 + 12);
        bool hit = (!host || !OutsideQuad(XZ(point), XZ(left), XZ(nextLeft), XZ(mid), XZ(nextMid))) &&
                   QuadParam(q, point, left, nextLeft, mid, nextMid);
        if (!hit) {
            Load3(right, r, o3 + 24);
            Load3(nextRight, r, o0 + 24);
            if (host && OutsideQuad(XZ(point), XZ(mid), XZ(nextMid), XZ(right), XZ(nextRight))) continue;
            hit = QuadParam(q, point, mid, nextMid, right, nextRight);
        }
        if (!hit) continue;
        const uint32_t dy = FpuAbs(q[2]);
        if (!FpuLt(dy, best)) continue;
        const uint32_t d3 = r.U32(o3 + 36);
        best = dy;
        uint32_t d0 = r.U32(o0 + 36);
        const uint32_t length = r.U32(kLength);
        if (FpuLt(d0, d3)) d0 = Add(d0, length);
        result = Add(d3, Mul(Sub(d0, d3), q[0]));
        if (FpuLt(length, result)) result = Sub(result, length);
    }
    return result;
}

uint32_t ClipOutcode(const uint32_t box[6], const uint32_t p[3], int axis) {
    uint32_t code = 0;
    for (int k = axis; k < 3; ++k) {
        code <<= 2;
        if (FpuLt(p[k], box[k])) code |= 1;
        else if (FpuLt(box[k + 3], p[k])) code |= 2;
    }
    return code;
}

void ClipPlanePoint(uint32_t value, uint32_t* out, const uint32_t* p, const uint32_t* q, int axis) {
    const uint32_t inv = Div(kOne, Sub(q[axis], p[axis]));
    const uint32_t tq = Mul(Sub(value, p[axis]), inv);
    const uint32_t tp = Mul(Sub(q[axis], value), inv);
    for (int k = 0; k < 3; ++k) out[k] = k == axis ? value : Add(Mul(p[k], tp), Mul(q[k], tq));
}

bool ClipSegment(const uint32_t box[6], uint32_t p[3], uint32_t q[3], int axis) {
    if (axis >= 3) return true;
    uint32_t code[2] = {ClipOutcode(box, p, axis), ClipOutcode(box, q, axis)};
    for (;;) {
        if (code[0] & code[1]) return false;
        if ((code[0] | code[1]) == 0) return true;
        const int which = code[0] == 0 ? 1 : 0;
        uint32_t* point = which ? q : p;
        const uint32_t c = code[which];
        if (c & 1) ClipPlanePoint(box[2], point, p, q, 2);
        else if (c & 2) ClipPlanePoint(box[5], point, p, q, 2);
        else if (c & 4) ClipPlanePoint(box[1], point, p, q, 1);
        else if (c & 8) ClipPlanePoint(box[4], point, p, q, 1);
        else if (c & 0x10) ClipPlanePoint(box[0], point, p, q, 0);
        else if (c & 0x20) ClipPlanePoint(box[3], point, p, q, 0);
        code[which] = ClipOutcode(box, point, axis);
    }
}

void LinePoint(uint32_t value, uint32_t out[3], const uint32_t p[3], const uint32_t dir[3], int axis) {
    const uint32_t t = Div(Sub(value, p[axis]), dir[axis]);
    for (int k = 0; k < 3; ++k) out[k] = Add(p[k], Mul(dir[k], t));
}

bool ClipRay(const uint32_t box[6], uint32_t outP[3], uint32_t outQ[3], const uint32_t p[3], const uint32_t dir[3]) {
    for (int k = 0; k < 3; ++k) {
        if (FpuLt(p[k], box[k])) {
            if (FpuLe(dir[k], kZero)) return false;
            LinePoint(box[k], outP, p, dir, k);
            LinePoint(box[k + 3], outQ, p, dir, k);
            return ClipSegment(box, outP, outQ, k + 1);
        }
        if (FpuLt(box[k + 3], p[k])) {
            if (FpuLe(kZero, dir[k])) return false;
            LinePoint(box[k + 3], outP, p, dir, k);
            LinePoint(box[k], outQ, p, dir, k);
            return ClipSegment(box, outP, outQ, k + 1);
        }
        if (FpuEq(dir[k], kZero)) continue;
        std::memcpy(outP, p, 12);
        LinePoint(FpuLt(dir[k], kZero) ? box[k] : box[k + 3], outQ, p, dir, k);
        return ClipSegment(box, outP, outQ, k + 1);
    }
    return false;
}

namespace {
void LoadBox(uint32_t box[6], const Runway& r) {
    for (int k = 0; k < 6; ++k) box[k] = r.U32(kBox + 4 * k);
}
} // namespace

bool RayCast(const Runway& r, HitRecord* out, const uint32_t p[3], const uint32_t dir[3]) {
    uint32_t box[6], a[3], b[3];
    LoadBox(box, r);
    if (!ClipRay(box, a, b, p, dir)) return false;
    return KdSegment(r, out, box, a, b, 0, static_cast<int>(r.U16(kKdDepth)) - 1, 0);
}

bool SegmentCast(const Runway& r, HitRecord* out, const uint32_t p[3], const uint32_t q[3]) {
    uint32_t box[6], a[3], b[3];
    LoadBox(box, r);
    std::memcpy(a, p, 12);
    std::memcpy(b, q, 12);
    if (!ClipSegment(box, a, b, 0)) return false;
    return KdSegment(r, out, box, a, b, 0, static_cast<int>(r.U16(kKdDepth)) - 1, 0);
}

void WallQuery(const Runway& r, uint32_t xMin, uint32_t zMin, uint32_t xMax, uint32_t zMax, const uint16_t hit[2],
               WallVisitor visit, void* context) {
    if (static_cast<int16_t>(hit[1]) < 0) return;
    const uint32_t w = r.U32(r.P(kPtrTris) + hit[0] * 12u + 8);
    const uint32_t start = w & 0xffffffu, end = start + (w >> 24);
    const uint32_t points = r.P(0x84), index = r.P(0x8c);
    auto outcode = [&](uint32_t o) {
        uint32_t c = 0;
        const uint32_t x = r.U32(o), z = r.U32(o + 8);
        if (FpuLt(x, xMin)) c = 1;
        if (FpuLt(xMax, x)) c |= 2;
        if (FpuLt(z, zMin)) c |= 4;
        if (FpuLt(zMax, z)) c |= 8;
        return c;
    };
    for (uint32_t i = start; static_cast<int>(i) < static_cast<int>(end); ++i) {
        const int32_t idx = static_cast<int16_t>(r.U16(index + 2 * i));
        const uint32_t o = points + static_cast<uint32_t>(idx * 16);
        const uint32_t c0 = outcode(o);
        if (c0 != 0) {
            uint32_t next = o + 16;
            const int16_t link = static_cast<int16_t>(r.U16(o + 12));
            if (link < 0) next += static_cast<uint32_t>(link * 16);
            if (c0 & outcode(next)) continue;
        }
        visit(o, context);
    }
}

} // namespace gt4::game::course
