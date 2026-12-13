// Checks for the visual car damage model: the dent list's merge and cap rules, the pure displacement
// it applies to pristine car-local vertex positions (gt2view/visual_damage.h), and the impact
// extraction from the simulation state (game/sim/impact_events.h).
#include "gt2view/visual_damage.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "game/sim/impact_events.h"

static int checks = 0;
static void Check(bool value, const char* message) {
    checks++;
    if (!value) throw std::runtime_error(message);
}

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
static bool NearM(float a, float b) { return std::fabs(a - b) <= 1e-3f; }

// Synthetic sim state of the impact extraction: a 2.0 m wide body, 2.0 m from the reference point to
// the front edge and 1.0 m to the rear edge (car lengths are 1/4096 m, car_body.h), heading 0. The
// attitude rows are BuildAttitudeMatrix(pitch = roll = heading = 0) (ground.cpp): forward +y,
// lateral +x, up +height. The footprint corners follow UpdateFootprint's heading-0 layout
// (front-left, front-right, rear-left, rear-right).
static gt2::sim::CarBody BodyAtHeadingZero() {
    gt2::sim::CarBody body{};
    body.width = 2 * 4096;
    body.frontExtent = 2 * 4096;
    body.rearExtent = 4096;
    body.basis[gt2::sim::kRowForward][1] = 0x1000;
    body.basis[gt2::sim::kRowLateral][0] = 0x1000;
    body.basis[gt2::sim::kRowUp][2] = 0x1000;
    body.position[0] = 3 * 4096;
    body.position[1] = -5 * 4096;
    body.footprint[0][0][0] = 2 * 4096;  // front-left: 1.0 m left, 2.0 m ahead
    body.footprint[0][0][1] = -3 * 4096;
    body.footprint[0][1][0] = 4 * 4096;  // front-right: 1.0 m right, 2.0 m ahead
    body.footprint[0][1][1] = -3 * 4096;
    body.footprint[0][2][0] = 2 * 4096;  // rear-left: 1.0 m left, 1.0 m behind
    body.footprint[0][2][1] = -6 * 4096;
    body.footprint[0][3][0] = 4 * 4096;  // rear-right
    body.footprint[0][3][1] = -6 * 4096;
    body.footprintSet = 0;
    return body;
}

// A step without car-car crossings: the pair tables read "none" at fraction 0x1000
// (race_sim.cpp InitContactState), and the corner records live in the current buffer.
static gt2::sim::ExpandedCarContactState NoContact() {
    gt2::sim::ExpandedCarContactState contact{};
    for (auto& row : contact.fraction)
        for (auto& fraction : row) fraction = 0x1000;
    contact.buffer = 0;
    return contact;
}

static void DentConstantsMatchSpec() {
    Check(gt2::VisualDamage::kMaxDents == 12, "the dent list holds 12 dents");
    Check(gt2::VisualDamage::kDentRadius == 1.00f, "the falloff radius is 1.00 m");
    Check(gt2::VisualDamage::kDentDepthCap == 0.35f, "the depth cap is 0.35 m");
    Check(gt2::VisualDamage::kMergeRadius == 0.15f, "the merge radius is 0.15 m");
}

static void DentFalloffShape() {
    Check(gt2::DentFalloff(0) == 1.0f, "the falloff is 1 at the dent centre");
    Check(Near(gt2::DentFalloff(0.50f), 0.5f), "the falloff is 0.5 at half the radius");
    Check(gt2::DentFalloff(1.00f) == 0.0f, "the falloff reaches 0 at the radius");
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
    capped.Add({{0, 0, 0}, {0, 0, 1}, 0.30f});
    capped.Add({{0.10f, 0, 0}, {0, 0, 1}, 0.30f});
    Check(capped.Dents().size() == 1, "the second pair also collapses into one dent");
    Check(capped.Dents()[0].depth == gt2::VisualDamage::kDentDepthCap,
          "the merged depth is clamped to kDentDepthCap");
    gt2::VisualDamage over;
    over.Add({{0, 0, 0}, {0, 0, 1}, 0.40f});
    Check(over.Dents()[0].depth == gt2::VisualDamage::kDentDepthCap, "a single event's depth is capped at kDentDepthCap");
}

static void DentListCapsAtMax() {
    gt2::VisualDamage damage;
    // 1 m apart: never within kMergeRadius until the list is full; beyond kMaxDents the nearest
    // dent absorbs each event regardless of distance (the merge-at-cap rule).
    for (int i = 0; i < 15; ++i) damage.Add({{float(i), 0, 0}, {0, 0, 1}, 0.01f});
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

static void WallImpactBelowThresholdIgnored() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallImpact = 0x154;  // one below kImpactThreshold
    body.contactFlags = 1;    // hit a wall this step
    body.hitCorner = 0;
    body.hitNormal0 = 0;
    body.hitNormal1 = -0x1000;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    Check(gt2::sim::ImpactEventsOf(body, contact, 0).empty(), "a wall impact below kImpactThreshold yields no event");
}

static void WallHitDentsAtFootprintCorner() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallImpact = 0x800;
    body.contactFlags = 1;  // hit a wall this step
    body.hitCorner = 0;  // the front-left footprint corner
    // A wall on the car's left (toward world -x) pushes the surface toward world +x: the wall
    // normal is world +x. The sim records the hit normal as (n1, -n0) of the wall normal
    // (track_collision.h) and reads the push direction as (-hitNormal1, hitNormal0)
    // (car_body.cpp MoveBody / UpdateScrapeDirection): world +x here, inward at the left flank.
    body.hitNormal0 = 0;
    body.hitNormal1 = -0x1000;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    const std::vector<gt2::sim::ImpactEvent> events = gt2::sim::ImpactEventsOf(body, contact, 0);
    Check(events.size() == 1, "a wall hit yields exactly one event");
    // The corner sits 1.0 m left and 2.0 m ahead of the reference point: model x = -1.0 (left),
    // z = -2.0 (front).
    Check(NearM(events[0].point[0], -1.0f) && NearM(events[0].point[1], gt2::sim::kImpactHeight) &&
              NearM(events[0].point[2], -2.0f),
          "the event point is the hit footprint corner in car-local model coordinates");
    Check(events[0].point[0] < 0 && events[0].point[2] < 0, "the front-left corner lands at x < 0, z < 0");
    Check(Near(events[0].normal[0], 1.0f) && Near(events[0].normal[1], 0.0f) && Near(events[0].normal[2], 0.0f),
          "the normal points inward (+x)");
    Check(Near(events[0].strength, 1.0f), "a kFullImpact wall hit carries the full strength");
    body.wallImpact = 0x4C5; // a measured real wall strike (race drive, ~55 km/h)
    Check(gt2::sim::ImpactEventsOf(body, contact, 0)[0].strength > 0.4f,
          "a realistic wall strike carries enough strength for a visible dent");
}

static void ScrapeProducesNoEvent() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallScrape = 0x1000;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    Check(gt2::sim::ImpactEventsOf(body, contact, 0).empty(), "a scrape without wall fields yields no event");
    // A rated step with the wall bit but without the hit normal (the car-car impulse lands in
    // wallImpact too) is not a wall dent: the gate needs both.
    body.wallImpact = 0x1000;
    body.contactFlags = 1;
    Check(gt2::sim::ImpactEventsOf(body, contact, 0).empty(), "wallImpact without a hit normal yields no event");
}

static void CarCarSidesMapToInwardNormals() {
    const float kNormals[4][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}};  // front, rear, left, right
    const float kEdgeX[4] = {1.0f, 1.0f, -1.0f, 1.0f};
    const float kEdgeZ[4] = {-2.0f, 1.0f, -2.0f, -2.0f};
    for (int side = 0; side < 4; ++side) {
        gt2::sim::CarBody body = BodyAtHeadingZero();
        body.wallImpact = 0x1000;
        body.contactFlags = 2;
        gt2::sim::ExpandedCarContactState contact = NoContact();
        contact.fraction[0][1] = 0x800;
        contact.corner[0][1] = 2;
        contact.side[0][1] = int8_t(side);
        contact.corners[0][1][2].x[0] = 3 * 4096;  // 3.0 m across and along: both clamp to the edge
        contact.corners[0][1][2].y[0] = 3 * 4096;
        const std::vector<gt2::sim::ImpactEvent> events = gt2::sim::ImpactEventsOf(body, contact, 0);
        Check(events.size() == 1, "one pair record yields one event");
        Check(Near(events[0].normal[0], kNormals[side][0]) && Near(events[0].normal[1], kNormals[side][1]) &&
                  Near(events[0].normal[2], kNormals[side][2]),
              "the swept side maps to its inward model axis");
        // The point sits on the impacted edge, clamped to the edge extents (width/2 = 1.0 m,
        // frontExtent = 2.0 m, rearExtent = 1.0 m).
        Check(NearM(events[0].point[0], kEdgeX[side]) && NearM(events[0].point[1], gt2::sim::kImpactHeight) &&
                  NearM(events[0].point[2], kEdgeZ[side]),
              "the event point clamps onto the impacted edge");
    }
}

// The car-car impulse accumulates into wallImpact, and hitNormal/hitCorner persist from the last wall
// contact: a car-car-only step must not fabricate a wall dent from those leftovers.
static void CarCarImpulseDoesNotFabricateWallDent() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallImpact = 0x300;
    body.contactFlags = 2;   // car-car contact only this step
    body.hitCorner = 0;
    body.hitNormal0 = 0;     // stale wall normal of an earlier hit
    body.hitNormal1 = -0x1000;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    contact.fraction[0][0] = 0x800;
    contact.corner[0][0] = 2;
    contact.side[0][0] = 0;
    contact.corners[0][0][2].x[0] = 0;
    contact.corners[0][0][2].y[0] = 2 * 4096;
    const std::vector<gt2::sim::ImpactEvent> events = gt2::sim::ImpactEventsOf(body, contact, 0);
    Check(events.size() == 1, "a car-car-only step yields exactly the pair event, no wall event");
    Check(Near(events[0].normal[0], 0) && Near(events[0].normal[1], 0) && Near(events[0].normal[2], 1),
          "the single event is the car-car front normal, not the stale wall normal");
}

// The same step can hit a wall and another car: the wall bit is set and both event sources land.
static void WallAndCarCarSameStepYieldBothEvents() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallImpact = 0x800;
    body.contactFlags = 3;  // wall and car-car this step
    body.hitCorner = 0;
    body.hitNormal0 = 0;
    body.hitNormal1 = -0x1000;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    contact.fraction[0][0] = 0x800;
    contact.corner[0][0] = 2;
    contact.side[0][0] = 0;
    contact.corners[0][0][2].x[0] = 0;
    contact.corners[0][0][2].y[0] = 2 * 4096;
    const std::vector<gt2::sim::ImpactEvent> events = gt2::sim::ImpactEventsOf(body, contact, 0);
    Check(events.size() == 2, "a same-step wall and car-car hit yields both events");
    Check(Near(events[0].normal[0], 1.0f), "the wall event comes first");
    Check(Near(events[1].normal[2], 1.0f), "the car-car event follows");
}

static void CarCarContactPerPair() {
    gt2::sim::CarBody body = BodyAtHeadingZero();
    body.wallImpact = 0x800;
    body.contactFlags = 2;
    gt2::sim::ExpandedCarContactState contact = NoContact();
    contact.fraction[0][2] = 0x800;
    contact.corner[0][2] = 1;
    contact.side[0][2] = 0;
    contact.corners[0][2][1].x[0] = 0;
    contact.corners[0][2][1].y[0] = 2 * 4096;
    contact.fraction[0][7] = 0x400;
    contact.corner[0][7] = 3;
    contact.side[0][7] = 3;
    contact.corners[0][7][3].x[0] = 4096;
    contact.corners[0][7][3].y[0] = -4096;
    const std::vector<gt2::sim::ImpactEvent> events = gt2::sim::ImpactEventsOf(body, contact, 0);
    Check(events.size() == 2, "one event per pair record with a crossing");
    Check(Near(events[0].strength, 1.0f),
          "car-car events carry the step's wallImpact strength");
    body.contactFlags = 0;
    Check(gt2::sim::ImpactEventsOf(body, contact, 0).empty(), "no car-car event without the contact flag");
    body.contactFlags = 2;
    body.wallImpact = 0x100; // below kImpactThreshold: a light rub, no visible dent
    Check(gt2::sim::ImpactEventsOf(body, contact, 0).empty(), "a below-threshold car-car rub yields no zero-depth events");
}

// Mesh helpers on synthetic SceneVertex buffers (gt2view/scene_types.h): the displacement skips
// wheel sub-ranges and is the identity without damage; the smooth-normal recompute welds by exact
// position and bends into a dent.
static void WheelRangesNeverMove() {
    // Twelve vertices (four triangles) laid out on the y = 0 plane around a dent at the origin;
    // indices 3..8 are one wheel sub-range (the wheel meshes draw in their own frames).
    std::vector<gt2view::SceneVertex> mesh(12);
    for (size_t i = 0; i < mesh.size(); ++i) {
        mesh[i].pos[0] = 0.02f * float(i % 4);
        mesh[i].pos[1] = 0.1f;
        mesh[i].pos[2] = 0.02f * float(i / 4);
    }
    const std::vector<gt2view::SceneVertex> pristine = mesh;
    const std::array<std::array<uint32_t, 2>, 4> wheelRanges{{{3, 6}, {0, 0}, {0, 0}, {0, 0}}};
    gt2::VisualDamage damage;
    damage.Add({{0, 0.1f, 0}, {0, 0, 1}, 0.02f});
    damage.DisplaceCarMesh(mesh, mesh.size(), &wheelRanges);
    Check(std::memcmp(mesh.data() + 3, pristine.data() + 3, 6 * sizeof(gt2view::SceneVertex)) == 0,
          "wheel sub-range vertices stay byte-identical");
    Check(std::memcmp(mesh.data(), pristine.data(), 3 * sizeof(gt2view::SceneVertex)) != 0,
          "body vertices before the wheel range are displaced");
    Check(std::memcmp(mesh.data() + 9, pristine.data() + 9, 3 * sizeof(gt2view::SceneVertex)) != 0,
          "body vertices after the wheel range are displaced");
}

static void EmptyDamageLeavesMeshUntouched() {
    std::vector<gt2view::SceneVertex> mesh(7);
    for (size_t i = 0; i < mesh.size(); ++i) {
        mesh[i].pos[0] = 0.3f * float(i);
        mesh[i].pos[1] = -0.5f;
        mesh[i].pos[2] = 1.25f * float(i % 3);
        mesh[i].texel[0] = float(i);
        mesh[i].color[1] = 0.5f;
        mesh[i].page = uint32_t(i) * 7;
        mesh[i].clut = uint32_t(i) * 11;
        mesh[i].flags = uint32_t(i) * 13;
    }
    const std::vector<gt2view::SceneVertex> pristine = mesh;
    const std::array<std::array<uint32_t, 2>, 4> wheelRanges{{{1, 3}, {0, 0}, {0, 0}, {0, 0}}};
    gt2::VisualDamage damage;
    damage.DisplaceCarMesh(mesh, mesh.size(), &wheelRanges);
    Check(std::memcmp(mesh.data(), pristine.data(), mesh.size() * sizeof(gt2view::SceneVertex)) == 0,
          "an empty damage list leaves the mesh byte-identical");
}

static void RecomputeNormalsUnitAndBent() {
    // A flat 1 x 1 m quad in the y = 0 plane, wound for +y normals, as two triangles whose
    // shared corners are duplicated (A and C each appear twice and weld by exact position). The
    // corners beyond A sit outside kDentRadius so the falloff moves only A.
    const float kA[3] = {0, 0, 0}, kB[3] = {1.0f, 0, 0}, kC[3] = {1.0f, 0, 1.0f}, kD[3] = {0, 0, 1.0f};
    const float* kCorners[6] = {kA, kC, kB, kA, kD, kC};
    std::vector<gt2view::SceneVertex> quad(6);
    for (size_t i = 0; i < quad.size(); ++i) std::copy_n(kCorners[i], 3, quad[i].pos);
    const std::vector<gt2view::SceneVertex> pristine = quad;
    // The authored normals the loader stores: face +y everywhere.
    std::vector<gt2view::NativeModelVertex> authored(6);
    for (auto& n : authored) n.normal = {0, 1, 0};
    const auto sameNormal = [](const gt2view::NativeModelVertex& a, const gt2view::NativeModelVertex& b) {
        return std::memcmp(a.normal.data(), b.normal.data(), sizeof(float) * 3) == 0;
    };

    // No vertex moved: the recompute writes nothing, so the authored normals stay bit-identical.
    std::vector<gt2view::NativeModelVertex> normals = authored;
    gt2::RecomputeSmoothNormals(quad, pristine, normals);
    for (size_t i = 0; i < normals.size(); ++i)
        Check(sameNormal(normals[i], authored[i]), "without displacement the authored normals stay bit-identical");

    // A dent at corner A pushed into the panel (-y), full depth; only A (indices 0 and 3) lies
    // inside the falloff, so only A moves and only A's normal may be rewritten.
    gt2::VisualDamage damage;
    damage.Add({{kA[0], kA[1], kA[2]}, {0, -1, 0}, gt2::VisualDamage::kDentDepthCap});
    damage.DisplaceCarMesh(quad, quad.size(), nullptr);
    gt2::RecomputeSmoothNormals(quad, pristine, normals);
    for (size_t i = 0; i < normals.size(); ++i) {
        const float length = std::sqrt(normals[i].normal[0] * normals[i].normal[0] +
                                        normals[i].normal[1] * normals[i].normal[1] +
                                        normals[i].normal[2] * normals[i].normal[2]);
        Check(Near(length, 1.0f), "the dented normals stay unit length");
        if (i == 0 || i == 3) continue;
        Check(sameNormal(normals[i], authored[i]),
              "an undisplaced vertex keeps its authored normal while its neighbour is dented");
    }
    for (size_t i : {size_t(0), size_t(3)}) {
        const std::array<float, 3> bent = normals[i].normal;
        Check(!(bent[0] == authored[i].normal[0] && bent[1] == authored[i].normal[1] &&
                bent[2] == authored[i].normal[2]),
              "the dent-region normal differs from the authored one");
        Check(authored[i].normal[1] - bent[1] > 0, "the dent-region normal bends toward the dent normal");
    }

    // The non-native reflection copies carry their sheen normal in the vertex colour; a displaced
    // one is re-encoded there and its parallel native attribute is never touched.
    std::vector<gt2view::SceneVertex> sheen = pristine;
    std::vector<gt2view::NativeModelVertex> sheenNormals = authored;
    for (size_t i : {size_t(0), size_t(3)}) {
        sheen[i].flags = gt2view::kModelReflection;
        std::copy_n(authored[i].normal.data(), 3, sheen[i].color);
    }
    damage.DisplaceCarMesh(sheen, sheen.size(), nullptr);
    gt2::RecomputeSmoothNormals(sheen, pristine, sheenNormals);
    for (size_t i = 0; i < sheenNormals.size(); ++i)
        Check(sameNormal(sheenNormals[i], authored[i]),
              "a colour-encoded sheen normal never overwrites the native attribute");
    for (size_t i : {size_t(0), size_t(3)}) {
        const float length = std::sqrt(sheen[i].color[0] * sheen[i].color[0] + sheen[i].color[1] * sheen[i].color[1] +
                                       sheen[i].color[2] * sheen[i].color[2]);
        Check(Near(length, 1.0f), "the dented sheen normal stays unit length");
        Check(sheen[i].color[1] < 1.0f, "the colour-encoded sheen normal follows the dent");
    }
    for (size_t i = 1; i < sheen.size(); ++i) {
        if (i == 3) continue;
        Check(std::memcmp(sheen[i].color, pristine[i].color, sizeof(float) * 3) == 0,
              "an undisplaced reflection vertex keeps its authored sheen colour");
    }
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
        WallImpactBelowThresholdIgnored();
        WallHitDentsAtFootprintCorner();
        ScrapeProducesNoEvent();
        CarCarSidesMapToInwardNormals();
        CarCarImpulseDoesNotFabricateWallDent();
        WallAndCarCarSameStepYieldBothEvents();
        CarCarContactPerPair();
        WheelRangesNeverMove();
        EmptyDamageLeavesMeshUntouched();
        RecomputeNormalsUnitAndBent();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
