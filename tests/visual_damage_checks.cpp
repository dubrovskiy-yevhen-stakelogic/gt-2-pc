// Checks for the visual dent model (gt2view/visual_damage.h): the dent list's merge and
// cap rules, and the pure displacement it applies to pristine car-local vertex positions.
#include "gt2view/visual_damage.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void Check(bool value, const char* message) {
    checks++;
    if (!value) throw std::runtime_error(message);
}

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

static void DentConstantsMatchSpec() {
    Check(gt2::VisualDamage::kMaxDents == 12, "the dent list holds 12 dents");
    Check(gt2::VisualDamage::kDentRadius == 0.30f, "the falloff radius is 0.30 m");
    Check(gt2::VisualDamage::kDentDepthCap == 0.03f, "the depth cap is 0.03 m");
    Check(gt2::VisualDamage::kMergeRadius == 0.15f, "the merge radius is 0.15 m");
}

static void DentFalloffShape() {
    Check(gt2::DentFalloff(0) == 1.0f, "the falloff is 1 at the dent centre");
    Check(Near(gt2::DentFalloff(0.15f), 0.5f), "the falloff is 0.5 at half the radius");
    Check(gt2::DentFalloff(0.30f) == 0.0f, "the falloff reaches 0 at the radius");
    Check(gt2::DentFalloff(1.0f) == 0.0f, "the falloff stays 0 beyond the radius");
}

static void DisplaceIsIdentityWhenEmpty() {
    gt2::VisualDamage damage;
    Check(damage.Empty(), "a fresh damage list is empty");
    float pos[3] = {0.25f, -1.5f, 3.75f};
    damage.Displace(pos);
    Check(pos[0] == 0.25f && pos[1] == -1.5f && pos[2] == 3.75f, "an empty list leaves the position untouched");
}

static void SingleDentDisplacesAlongNormal() {
    gt2::VisualDamage damage;
    damage.Add({{0, 0.2f, -1}, {0, 0, 1}, 0.02f});
    float centre[3] = {0, 0.2f, -1};
    damage.Displace(centre);
    Check(centre[0] == 0 && centre[1] == 0.2f && Near(centre[2], -0.98f), "the dent centre moves 0.02 m along its normal");
    float outside[3] = {1, 0.2f, -1};
    damage.Displace(outside);
    Check(outside[0] == 1 && outside[1] == 0.2f && outside[2] == -1, "a position outside the falloff radius is unchanged");
}

static void NearbyDentsMerge() {
    gt2::VisualDamage damage;
    damage.Add({{0, 0, 0}, {0, 0, 1}, 0.01f});
    damage.Add({{0.10f, 0, 0}, {0, 0, 1}, 0.01f});
    Check(damage.Dents().size() == 1, "events 0.10 m apart merge into one dent");
    const gt2::Dent& merged = damage.Dents()[0];
    Check(merged.depth == 0.02f, "the merged depth is the sum of the event depths");
    Check(Near(merged.point[0], 0.05f) && merged.point[1] == 0 && merged.point[2] == 0,
          "the merged centre is the depth-weighted midpoint");
    Check(Near(merged.normal[0], 0) && Near(merged.normal[1], 0) && Near(merged.normal[2], 1),
          "the merged normal is the depth-weighted direction");
    gt2::VisualDamage capped;
    capped.Add({{0, 0, 0}, {0, 0, 1}, 0.02f});
    capped.Add({{0.10f, 0, 0}, {0, 0, 1}, 0.02f});
    Check(capped.Dents().size() == 1, "the second pair also collapses into one dent");
    Check(capped.Dents()[0].depth == gt2::VisualDamage::kDentDepthCap,
          "the merged depth is clamped to kDentDepthCap");
    gt2::VisualDamage over;
    over.Add({{0, 0, 0}, {0, 0, 1}, 0.09f});
    Check(over.Dents()[0].depth == gt2::VisualDamage::kDentDepthCap, "a single event's depth is capped at kDentDepthCap");
}

static void DentListCapsAtMax() {
    gt2::VisualDamage damage;
    for (int i = 0; i < 15; ++i) damage.Add({{float(i), 0, 0}, {0, 0, 1}, 0.01f});  // 1 m apart: never merge
    Check(damage.Dents().size() == gt2::VisualDamage::kMaxDents, "the dent list caps at kMaxDents");
}

static void VertexDisplacementClamped() {
    // Three full-depth events at one point merge into a single capped dent.
    gt2::VisualDamage damage;
    for (int i = 0; i < 3; ++i) damage.Add({{0, 0, 0}, {0, 0, 1}, gt2::VisualDamage::kDentDepthCap});
    float pos[3] = {0, 0, 0};
    damage.Displace(pos);
    Check(pos[2] <= gt2::VisualDamage::kDentDepthCap + 1e-6f, "three overlapping dents at the same point stay within kDentDepthCap");
    Check(Near(pos[2], gt2::VisualDamage::kDentDepthCap), "the merged dent keeps the full kDentDepthCap");
    // Three separate dents (0.16 m apart: no merge) whose falloffs overlap at the sampled
    // vertex: the unclamped sum 0.03 * (1 + 2 * falloff(0.16)) exceeds the cap and must clamp.
    gt2::VisualDamage overlap;
    for (float x : {-0.16f, 0.0f, 0.16f}) overlap.Add({{x, 0, 0}, {0, 0, 1}, gt2::VisualDamage::kDentDepthCap});
    Check(overlap.Dents().size() == 3, "dents 0.16 m apart stay separate");
    float vertex[3] = {0, 0, 0};
    overlap.Displace(vertex);
    Check(vertex[2] <= gt2::VisualDamage::kDentDepthCap + 1e-6f, "the total displacement is clamped to kDentDepthCap");
    Check(Near(vertex[2], gt2::VisualDamage::kDentDepthCap), "the clamp keeps the full kDentDepthCap");
}

static void ClearResets() {
    gt2::VisualDamage damage;
    damage.Add({{0, 0.2f, -1}, {0, 0, 1}, 0.02f});
    damage.Clear();
    Check(damage.Empty(), "Clear empties the dent list");
    float pos[3] = {0, 0.2f, -1};
    damage.Displace(pos);
    Check(pos[0] == 0 && pos[1] == 0.2f && pos[2] == -1, "after Clear the displacement is the identity");
}

int main() {
    try {
        DentConstantsMatchSpec();
        DentFalloffShape();
        DisplaceIsIdentityWhenEmpty();
        SingleDentDisplacesAlongNormal();
        NearbyDentsMerge();
        DentListCapsAtMax();
        VertexDisplacementClamped();
        ClearResets();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
