#pragma once
// Presentation facts of one simulation step: the impacts a car took, in the car-local model axes
// (+Y up, -Z front, -X left - CarMeshVertex's axes, gt2export/car_mesh.h), metres. A read-only view
// of the simulation state (car_body.h / car_contact.h); no geometry policy beyond the strength.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <vector>

#include "game/sim/car_body.h"
#include "game/sim/car_contact.h"

namespace gt2::sim {

constexpr int32_t kImpactThreshold = 0x155; // car_body.cpp:216, the wheel-damage threshold
// wallImpact of a hard wall strike (a real race contact at ~55 km/h measures ~0x4C5, an unmitigated
// crash far less than 0x1000); full dent depth from this value up. Normalising against 0x1000 left every
// realistic dent in the millimetres (measured: 7 mm centre, 2 mm at the vertices, no visible pixel change).
constexpr int32_t kFullImpact = 0x600;
constexpr float kImpactHeight = 0.45f;     // model-space height of a dent centre (mid-flank between sill and shoulder)

struct ImpactEvent {
    std::array<float, 3> point{};   // car-local model axes, m (fields map 1:1 onto gt2::Dent)
    std::array<float, 3> normal{};  // unit, inward
    float strength = 0;             // (0,1]: (wallImpact - kImpactThreshold) / (kFullImpact - kImpactThreshold), clamped
};

namespace detail {

// A world-plan vector (4096 = 1.0: 1/4096 m lengths or 12-bit unit normals) into the car's frame in
// real units, via the attitude rows (0 forward, 1 lateral, 2 up - car_body.h kRow*).
inline void ToCarFrame(const int16_t rows[3][4], int32_t x, int32_t y, float out[3]) {
    const double xm = double(x) / 4096.0, ym = double(y) / 4096.0;
    for (int k = 0; k < 3; ++k) out[k] = float((double(rows[k][0]) * xm + double(rows[k][1]) * ym) / 4096.0);
}

// Car frame (forward, lateral, up) into the model axes: x = lateral (the attitude's lateral row is
// the model's +X right axis - race_sim.cpp ConvertPose builds the render matrix's right column from
// it), z = -forward, y = up. A front-left footprint corner therefore lands at x < 0, z < 0, and a
// left-side impact pushes the surface toward +x.
inline std::array<float, 3> ToModel(const float frame[3]) { return {frame[1], frame[2], -frame[0]}; }

// Car-body plan lengths are 1/4096 m (car_body.h).
inline float Metres(int32_t fixed) { return float(fixed) / 4096.0f; }

// The step's impact strength in [0,1]; car_contact.cpp adds the car-car impulse to wallImpact too.
inline float StrengthOf(int32_t wallImpact) {
    return std::clamp((float(wallImpact) - float(kImpactThreshold)) / float(kFullImpact - kImpactThreshold), 0.0f, 1.0f);
}

}  // namespace detail

// The dent events of one step for the car at `car` in the contact tables: the wall hit at the flagged
// footprint corner plus one event per car-car pair record that crossed an edge this step.
inline std::vector<ImpactEvent> ImpactEventsOf(const CarBody& body, const ExpandedCarContactState& contact, int car) {
    if (car < 0 || size_t(car) >= std::size(contact.fraction))
        throw std::out_of_range("impact events: car index exceeds the contact capacity");
    std::vector<ImpactEvent> events;
    const float strength = detail::StrengthOf(body.wallImpact);

    // Wall: the rated hit at the flagged footprint corner. bit 0 of contactFlags is the step's wall
    // indicator (car_body.cpp MovePass); wallImpact also accumulates car-car impulses (car_contact.cpp)
    // and the hit normal/corner persist across steps, so the wall event needs the per-step bit.
    // The hit-normal pair holds the wall normal
    // in the sim's (n1, -n0) convention (track_collision.h); the direction the wall pushes the
    // surface is (-hitNormal1, hitNormal0) (car_body.cpp MoveBody / UpdateScrapeDirection), which is
    // the dent's inward normal. Scrapes (wallScrape alone) and zero pairs are not dents.
    if ((body.contactFlags & 1) && body.wallImpact >= kImpactThreshold && (body.hitNormal0 != 0 || body.hitNormal1 != 0)) {
        const int32_t* corner = body.footprint[body.footprintSet][body.hitCorner];
        float frame[3];
        detail::ToCarFrame(body.basis, int32_t(uint32_t(corner[0]) - uint32_t(body.position[0])),
                           int32_t(uint32_t(corner[1]) - uint32_t(body.position[1])), frame);
        ImpactEvent event;
        event.point = {frame[1], kImpactHeight, -frame[0]};
        detail::ToCarFrame(body.basis, -int32_t(body.hitNormal1), int32_t(body.hitNormal0), frame);
        event.normal = detail::ToModel(frame);
        const float length = std::sqrt(event.normal[0] * event.normal[0] + event.normal[1] * event.normal[1] +
                                       event.normal[2] * event.normal[2]);
        if (length > 0)
            for (float& component : event.normal) component /= length;
        event.strength = strength;
        events.push_back(event);
    }

    // Car-car: one event per pair record that crossed an edge this step (fraction 0x1000 is the
    // "none" marker, race_sim.cpp InitContactState). The normal is the inward axis of the swept side;
    // the point is the crossing corner's recorded across/along clamped onto the impacted edge.
    // Below the wheel-damage threshold (light rubbing) the strength is 0: a zero-depth dent must not
    // occupy one of the 12 slots or force a mesh rebuild, so the pair records are skipped.
    if ((body.contactFlags & 2) && strength > 0) {
        const float half = detail::Metres(body.width) / 2.0f, front = detail::Metres(body.frontExtent),
                    rear = detail::Metres(body.rearExtent);
        for (size_t slot = 0; slot < std::size(contact.fraction[0]); ++slot) {
            if (contact.fraction[car][slot] == 0x1000) continue;
            const int side = contact.side[car][slot], cornerIndex = contact.corner[car][slot];
            // SweepCarPairs writes the fraction, corner and side together (0xFF = none).
            if (unsigned(side) > 3u || unsigned(cornerIndex) > 3u) continue;
            const ContactCorner& record = contact.corners[car][slot][size_t(cornerIndex)];
            const float across = detail::Metres(record.x[contact.buffer]),
                        along = detail::Metres(record.y[contact.buffer]);
            ImpactEvent event;
            switch (side) {
                case 0:
                    event.point = {std::clamp(across, -half, half), kImpactHeight, -front};
                    event.normal = {0, 0, 1};
                    break;
                case 1:
                    event.point = {std::clamp(across, -half, half), kImpactHeight, rear};
                    event.normal = {0, 0, -1};
                    break;
                case 2:
                    event.point = {-half, kImpactHeight, -std::clamp(along, -rear, front)};
                    event.normal = {1, 0, 0};
                    break;
                default:
                    event.point = {half, kImpactHeight, -std::clamp(along, -rear, front)};
                    event.normal = {-1, 0, 0};
                    break;
            }
            event.strength = strength;
            events.push_back(event);
        }
    }
    return events;
}

}  // namespace gt2::sim
