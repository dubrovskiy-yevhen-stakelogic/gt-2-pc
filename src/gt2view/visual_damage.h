#pragma once
// Visual car damage: a bounded list of dents plus the pure displacement it applies to
// pristine car-local vertex positions. Car-local model axes: +Y up, -Z front, -X left
// (CarMeshVertex axes), metres.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace gt2 {

struct Dent {
    std::array<float, 3> point{};   // dent centre
    std::array<float, 3> normal{};  // unit; direction the surface is pushed (inward)
    float depth = 0;                // metres, <= kDentDepthCap
};

class VisualDamage {
public:
    static constexpr std::size_t kMaxDents = 12;
    static constexpr float kDentRadius = 0.30f;    // falloff radius, m
    static constexpr float kDentDepthCap = 0.03f;  // per-dent and per-vertex cap, m
    static constexpr float kMergeRadius = 0.15f;   // two events closer than this become one dent, m

    void Add(const Dent& dent);        // merge or append
    void Clear() { dents_.clear(); }
    bool Empty() const { return dents_.empty(); }
    std::span<const Dent> Dents() const { return dents_; }
    void Displace(float pos[3]) const; // pristine position in, displaced out (identity when Empty)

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

}  // namespace gt2
