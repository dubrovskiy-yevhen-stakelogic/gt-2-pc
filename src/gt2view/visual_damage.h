#pragma once
// Visual car damage: a bounded list of dents plus the pure displacement it applies to
// pristine car-local vertex positions. Car-local model axes: +Y up, -Z front, -X left
// (CarMeshVertex axes), metres.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <span>
#include <vector>

#include "scene_types.h"

namespace gt2 {

struct Dent {
    std::array<float, 3> point{};   // dent centre
    std::array<float, 3> normal{};  // unit; direction the surface is pushed (inward)
    float depth = 0;                // metres, <= kDentDepthCap
};

class VisualDamage {
public:
    static constexpr std::size_t kMaxDents = 12;
    static constexpr float kDentRadius = 1.00f;    // falloff radius, m
    static constexpr float kDentDepthCap = 0.35f;  // per-dent and per-vertex cap, m
    static constexpr float kMergeRadius = 0.15f;   // two events closer than this become one dent, m

    void Add(const Dent& dent);        // merge or append
    void Clear() { dents_.clear(); }
    bool Empty() const { return dents_.empty(); }
    std::span<const Dent> Dents() const { return dents_; }
    void Displace(float pos[3]) const; // pristine position in, displaced out (identity when Empty)
    // The pristine car mesh in, dents applied in place: only [0, bodyCount) is displaced and
    // vertices inside a wheel sub-range [first, first + count) are skipped (the wheels draw in
    // their own frames). Identity when Empty.
    void DisplaceCarMesh(std::vector<gt2view::SceneVertex>& carVertices, size_t bodyCount,
                         const std::array<std::array<uint32_t, 2>, 4>* wheelRanges) const;

private:
    static float Dist2(const float* a, const float* b) {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return dx * dx + dy * dy + dz * dz;
    }
    std::vector<Dent> dents_;
};

// Cosine falloff around a dent centre: 1 at the centre, 0 at kDentRadius and beyond.
inline float DentFalloff(float distance) {
    if (distance >= VisualDamage::kDentRadius) return 0;
    constexpr float kPi = 3.14159265358979f;
    return 0.5f * (1.0f + std::cos(kPi * distance / VisualDamage::kDentRadius));
}

// Impact smoke of the PC build (gt2view/particles.h SmokePool::SpawnAt with kImpactSmokeKind): a black puff
// at the impact point of a strong event, the tyre smoke's sprite drawn subtractively. Intensity 0x300..0x7F0
// gives the kind 2 shade (intensity >> 3) a 0.75..1.98 texture modulation; the pool's fade shortens the puff.
constexpr float kImpactSmokeStrength = 0.25f;
constexpr int kImpactSmokeIntensityMin = 0x300, kImpactSmokeIntensityMax = 0x7F0;
inline int ImpactSmokeIntensity(float strength) {
    const float t = (strength - kImpactSmokeStrength) / (1.0f - kImpactSmokeStrength);
    return kImpactSmokeIntensityMin + int(std::clamp(t, 0.0f, 1.0f) * float(kImpactSmokeIntensityMax - kImpactSmokeIntensityMin));
}

inline void VisualDamage::Add(const Dent& dent) {
    Dent event = dent;
    event.depth = std::min(event.depth, kDentDepthCap);
    Dent* nearest = nullptr;
    float best = 0;
    for (Dent& d : dents_) {
        const float dist2 = Dist2(d.point.data(), event.point.data());
        if (!nearest || dist2 < best) { nearest = &d; best = dist2; }
    }
    if (!nearest || (best >= kMergeRadius * kMergeRadius && dents_.size() < kMaxDents)) {
        dents_.push_back(event);
        return;
    }
    // The nearest dent (within kMergeRadius) absorbs the event; once full, the nearest
    // dent absorbs it regardless of distance.
    const float sum = nearest->depth + event.depth;
    if (sum > 0) {
        const float w = nearest->depth / sum, w2 = event.depth / sum;
        for (int k = 0; k < 3; ++k) {
            nearest->point[k] = nearest->point[k] * w + event.point[k] * w2;
            nearest->normal[k] = nearest->normal[k] * w + event.normal[k] * w2;
        }
        const float len = std::sqrt(nearest->normal[0] * nearest->normal[0] + nearest->normal[1] * nearest->normal[1] +
                                    nearest->normal[2] * nearest->normal[2]);
        if (len > 0) for (int k = 0; k < 3; ++k) nearest->normal[k] /= len;
    }
    nearest->depth = std::min(sum, kDentDepthCap);
}

inline void VisualDamage::Displace(float pos[3]) const {
    if (dents_.empty()) return;
    float disp[3]{};
    for (const Dent& d : dents_) {
        const float f = DentFalloff(std::sqrt(Dist2(pos, d.point.data())));
        for (int k = 0; k < 3; ++k) disp[k] += d.normal[k] * d.depth * f;
    }
    const float len = std::sqrt(disp[0] * disp[0] + disp[1] * disp[1] + disp[2] * disp[2]);
    const float scale = len > kDentDepthCap ? kDentDepthCap / len : 1.0f;
    for (int k = 0; k < 3; ++k) pos[k] += disp[k] * scale;
}

inline void VisualDamage::DisplaceCarMesh(std::vector<gt2view::SceneVertex>& carVertices, size_t bodyCount,
                                          const std::array<std::array<uint32_t, 2>, 4>* wheelRanges) const {
    if (dents_.empty()) return;
    bodyCount = std::min(bodyCount, carVertices.size());
    for (size_t i = 0; i < bodyCount; ++i) {
        bool wheel = false;
        if (wheelRanges)
            for (const auto& range : *wheelRanges)
                wheel = wheel || (range[1] != 0 && i >= range[0] && i < size_t(range[0]) + range[1]);
        if (wheel) continue;
        Displace(carVertices[i].pos);
    }
}

// Per-vertex smooth normals of a displaced mesh: triangles weld by exact position over the whole
// mesh, each weld accumulates the area-weighted (cross-product) face normals, and only the
// vertices the displacement moved (position differing from `pristine`) are written — an
// undisplaced vertex keeps its authored normal bit-identically even while the car is dented.
// Each written normal keeps the vertex's encoding: the parallel native attribute, or the unit
// normal the non-native reflection passes store in the vertex colour (kModelReflection without
// kModelNative). Degenerate welds and vertices outside every triangle keep their stored normal;
// the attribute's second word is never touched.
inline void RecomputeSmoothNormals(std::vector<gt2view::SceneVertex>& body,
                                   const std::vector<gt2view::SceneVertex>& pristine,
                                   std::span<gt2view::NativeModelVertex> normals) {
    std::map<std::array<float, 3>, std::array<float, 3>> welds;
    for (size_t i = 0; i + 2 < body.size(); i += 3) {
        const float* a = body[i].pos;
        const float* b = body[i + 1].pos;
        const float* c = body[i + 2].pos;
        const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const float v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const std::array<float, 3> face{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        for (size_t corner = 0; corner < 3; ++corner) {
            const float* p = body[i + corner].pos;
            auto& sum = welds[std::array<float, 3>{p[0], p[1], p[2]}];
            for (int k = 0; k < 3; ++k) sum[k] += face[k];
        }
    }
    for (size_t i = 0; i < body.size(); ++i) {
        const float* p = body[i].pos;
        if (i < pristine.size()) {
            const float* q = pristine[i].pos;
            if (p[0] == q[0] && p[1] == q[1] && p[2] == q[2]) continue;
        }
        const auto it = welds.find(std::array<float, 3>{p[0], p[1], p[2]});
        if (it == welds.end()) continue;
        const auto& sum = it->second;
        const float length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        if (length <= 0) continue;
        if ((body[i].flags & gt2view::kModelReflection) && !(body[i].flags & gt2view::kModelNative)) {
            for (int k = 0; k < 3; ++k) body[i].color[k] = sum[k] / length;
        } else if (i < normals.size()) {
            for (int k = 0; k < 3; ++k) normals[i].normal[k] = sum[k] / length;
        }
    }
}

}  // namespace gt2
