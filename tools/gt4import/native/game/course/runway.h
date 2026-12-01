#pragma once
// Native course-surface queries reproducing CORE.GT4 US 1.01 bit for bit (decision D2). They operate on the raw
// RNW4 section of a course pack (crs/<name>, slot 55; layout in docs/formats/crs.md) exactly as stored on disc:
// internal pointers are offsets from the section start (the game relocates them with 0x003e5818 first; the
// native view resolves the same offsets instead). Floats are raw EE patterns through src/ee/fpu; FPU flags are
// not modelled (the core never reads FCR31). Verified against the original code in the oracle by gt4verify
// rows crs_raycast / crs_segment / crs_distance.
#include <cstddef>
#include <cstdint>

namespace gt4::game::course {

class Runway {
public:
    // `rnw4` must stay alive; `size` = section size. Returns false if the header does not look like RNW4.
    bool Attach(const uint8_t* rnw4, size_t size);

    uint32_t U32(uint32_t offset) const;
    uint16_t U16(uint32_t offset) const;
    uint8_t U8(uint32_t offset) const { return data_[offset]; }
    // Internal pointer field as a section offset: works on the disc image (stored base 0) and on a section
    // relocated in place by 0x003e5818 (+4 holds the section address, every pointer = address + offset).
    uint32_t P(uint32_t offset) const { return U32(offset) - base_; }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    uint32_t base_ = 0;
};

// Ray-cast result record (0x30 bytes, the layout written by 0x003e5fd8). Only a successful hit writes it, and
// only the fields listed; callers' other bytes stay as they were.
struct HitRecord {
    uint32_t w[12];
    // w[0..2] hit point, w[3] surface (int, tri +6 & 0x1f), w[4] attr (int, tri +7), w[5] vertex w0 term,
    // w[6] vertex w1 term, w[7..9] unit normal, w[10] plane d (= -n.v0); w[11]: low half triangle, high half cell.
};

// 0x003e5a30: vertical drop from (x, min(y, bbox max y), z) to bbox min y. Returns hit (v0).
bool RaycastDown(const Runway& r, HitRecord* out, const uint32_t point[3]);
// 0x003e5bc8: kd-tree segment query below node `node` (box = 6 floats min/max, level counts down, leaf path).
bool KdSegment(const Runway& r, HitRecord* out, const uint32_t box[6], const uint32_t p0[3], const uint32_t p1[3],
               int node, int level, int leaf);
// 0x003e5fd8: nearest triangle of leaf cell `leaf` hit by the segment p0 -> p1.
bool LeafHit(const Runway& r, HitRecord* out, const uint32_t p0[3], const uint32_t p1[3], int leaf);
// 0x003e6610: inverse bilinear map of `p` (xz) in the quad (a, b, c, d) = (seg left, next left, seg right, next
// right); out = {u, v, p.y - surface y}. Returns false when p is outside.
bool QuadParam(uint32_t out[3], const uint32_t p[3], const uint32_t a[3], const uint32_t b[3], const uint32_t c[3],
               const uint32_t d[3]);
// 0x003e6858: course distance of `point`. `state` = {s16 triangle, s16 cell} cache, refreshed with a drop when
// the cell is <= 0 (as the original does). Returns the distance as a raw float.
uint32_t CourseDistance(const Runway& r, const uint32_t point[3], uint16_t state[2]);

// 0x003e70b0: clip outcode of p against box from axis `axis` on (z bits 0/1, y bits 2/3, x bits 4/5; 1 = below
// min, 2 = above max per axis).
uint32_t ClipOutcode(const uint32_t box[6], const uint32_t p[3], int axis);
// 0x003e7110: out = point of segment p -> q where coordinate `axis` equals `value` (out may alias p or q).
void ClipPlanePoint(uint32_t value, uint32_t* out, const uint32_t* p, const uint32_t* q, int axis);
// 0x003e71c8: Cohen-Sutherland clip of p, q (modified in place) to box, axes from `axis` on. Returns visible.
bool ClipSegment(const uint32_t box[6], uint32_t p[3], uint32_t q[3], int axis);
// 0x003e6e28: out = p + dir * ((value - p[axis]) / dir[axis]).
void LinePoint(uint32_t value, uint32_t out[3], const uint32_t p[3], const uint32_t dir[3], int axis);
// 0x003e6e90: segment of the line (p, dir) inside the box -> outP, outQ. Returns false when it misses.
bool ClipRay(const uint32_t box[6], uint32_t outP[3], uint32_t outQ[3], const uint32_t p[3], const uint32_t dir[3]);
// 0x003e5ab8: ray cast of the line (p, dir) clipped to the course box. Returns v0 (hit).
bool RayCast(const Runway& r, HitRecord* out, const uint32_t p[3], const uint32_t dir[3]);
// 0x003e5b40 (+0x003e7038): segment cast p -> q clipped to the course box. Returns v0 (hit).
bool SegmentCast(const Runway& r, HitRecord* out, const uint32_t p[3], const uint32_t q[3]);
// 0x003e6a58: for the triangle in hit (u16 triangle, s16 cell; nothing when cell < 0), call `visit` with the
// RNW4 offset of every listed wall point whose edge (point, next point) may overlap the xz box.
using WallVisitor = void (*)(uint32_t pointOffset, void* context);
void WallQuery(const Runway& r, uint32_t xMin, uint32_t zMin, uint32_t xMax, uint32_t zMax, const uint16_t hit[2],
               WallVisitor visit, void* context);

} // namespace gt4::game::course
