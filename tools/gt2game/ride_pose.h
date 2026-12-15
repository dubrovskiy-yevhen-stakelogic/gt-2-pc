#pragma once

#include "game/camera/race_camera.h"
#include "game/sim/race_sim.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace gt2game {

// Advance once per simulation tick. The render loop can sample the result any number of times.
class RidePose {
    using Pose = gt2::sim::CarPose;
    using Camera = gt2::camera::RaceCamera;
    using Vec = std::array<double, 3>;
    Pose last_{}, pose_{};
    Camera camera_{};
    Vec velocity_{}, chaseVelocity_{}, chaseLag_{};
    int32_t cameraTravel_ = 0;
    unsigned samples_ = 0, contactTicks_ = 0;

    template<class Matrix>
    static void SmoothAxes(Matrix& current, const Matrix& previous, double contact) {
        Vec back{}, up{};
        double change = 0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                change = std::max(change, std::abs(double(current[i][j]) - previous[i][j]));
        if (change == 0) return;
        // A wall scrape can reverse the yaw correction on consecutive ticks.
        const double weight = std::min(.65 + .16 * contact, (32.0 + 144.0 * contact) / change);
        for (int i = 0; i < 3; ++i) {
            back[i] = std::lerp(double(current[i][2]), double(previous[i][2]), weight);
            up[i] = std::lerp(double(current[i][1]), double(previous[i][1]), weight);
        }
        auto normalize = [](Vec& a) {
            const double length = std::hypot(a[0], a[1], a[2]);
            if (length < 1) return false;
            for (double& v : a) v /= length;
            return true;
        };
        if (!normalize(back)) return;
        const double dot = up[0]*back[0] + up[1]*back[1] + up[2]*back[2];
        for (int i = 0; i < 3; ++i) up[i] -= dot * back[i];
        if (!normalize(up)) return;
        for (int i = 0; i < 3; ++i) {
            const int j = (i+1)%3, k = (i+2)%3;
            current[i][0] = int16_t(std::lround(4096 * (up[j]*back[k] - up[k]*back[j])));
            current[i][1] = int16_t(std::lround(4096 * up[i]));
            current[i][2] = int16_t(std::lround(4096 * back[i]));
        }
    }

public:
    void Reset() { samples_ = contactTicks_ = 0; }
    bool Active() const { return samples_ != 0; }
    const Camera& View(const Camera& raw) const { return samples_ ? camera_ : raw; }
    Pose Body(const Pose& raw) const { return samples_ ? pose_ : raw; }
    Pose Ground(Pose ground) const {
        if (samples_) for (int i : {0, 2})
            ground.worldPosition[i] += pose_.worldPosition[i] - last_.worldPosition[i];
        return ground;
    }

    void Step(const Pose& raw, const Camera& cam, bool touching = false) {
        Step(raw, cam, touching, [](Pose&) {});
    }

    template<class Fit>
    void Step(const Pose& raw, const Camera& cam, bool touching, Fit fit) {
        if (samples_ && (cam.position != camera_.position || cam.lookBack != camera_.lookBack ||
                         cam.target != camera_.target || cam.hideTarget != camera_.hideTarget))
            Reset();
        for (int i = 0; i < 3; ++i)
            if (std::abs(double(raw.worldPosition[i]) - last_.worldPosition[i]) > 20*65536) Reset();
        if (!samples_) {
            last_ = pose_ = raw;
            fit(pose_);
            last_.worldPosition[1] = pose_.worldPosition[1];
            chaseVelocity_ = chaseLag_ = {};
            cameraTravel_ = 0;
            camera_ = cam;
            for (int i = 0; i < 3; ++i)
                camera_.view.t[i] += pose_.worldPosition[i] - raw.worldPosition[i];
            samples_ = 1;
            return;
        }
        const bool impact = touching && !contactTicks_;
        if (touching) contactTicks_ = 10;
        else if (contactTicks_) --contactTicks_;
        const double contact = std::min(1., contactTicks_ / 6.);
        Pose next = raw;
        Camera view = cam;
        SmoothAxes(next.rotation, pose_.rotation, contact);
        SmoothAxes(view.view.m, camera_.view.m, contact);
        Vec offset{};
        // Resolve suspension at the displayed heading and horizontal position.
        // The camera arm and body must use the same road-constrained pivot.
        for (int i : {0, 2}) {
            const double travel = double(raw.worldPosition[i]) - last_.worldPosition[i];
            if (samples_ == 1) velocity_[i] = travel;
            const double error = double(raw.worldPosition[i]) - pose_.worldPosition[i] - velocity_[i];
            const double limit = .08 * 65536;
            const double residual = (impact ? .32 : .58 + .20 * contact) * error;
            const double correction = std::clamp(residual, -limit, limit);
            if (residual != correction || (impact && std::abs(error) > limit))
                velocity_[i] = travel;
            else
                velocity_[i] += (.12 - .08 * contact) * error;
            next.worldPosition[i] -= int32_t(std::lround(correction));
        }
        fit(next);
        const int32_t fittedY = next.worldPosition[1];
        if (samples_ == 1) velocity_[1] = double(fittedY) - last_.worldPosition[1];
        // A landing can reverse vertical velocity in one tick. Track the fitted
        // height continuously across contact transitions, including rebound.
        const double errorY = double(fittedY) - pose_.worldPosition[1] + cameraTravel_ - velocity_[1];
        constexpr double gain = .36;
        velocity_[1] += .5 * gain * gain * errorY;
        const double limitY = .04 * 65536;
        const int32_t lag = int32_t(std::lround(std::clamp((1 - gain) * errorY, -limitY, limitY)));
        // Only the chase arm can travel past the suspension stop.
        constexpr int32_t freeTravel = int32_t(.02 * 65536 + .5);
        const int32_t bodyLag = std::clamp(lag, -freeTravel, 0);
        next.worldPosition[1] -= bodyLag;
        cameraTravel_ = lag - bodyLag;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                offset[j] += (double(cam.view.t[i]) - raw.worldPosition[i]) * cam.view.m[i][j] / 4096;
        // Rotate the camera arm around the same pivot as the displayed body.
        for (int i = 0; i < 3; ++i) {
            double delta = double(next.worldPosition[i]) - raw.worldPosition[i];
            for (int j = 0; j < 3; ++j)
                delta += offset[j] * (view.view.m[i][j] - cam.view.m[i][j]) / 4096;
            view.view.t[i] += int32_t(std::lround(delta));
        }
        view.view.t[1] -= cameraTravel_;
        if (cam.position == 1 || cam.position == 2) {
            // Absorb abrupt changes in chase velocity without moving the car.
            for (int i : {0, 2}) {
                const double travel = double(view.view.t[i]) - camera_.view.t[i] - chaseLag_[i];
                if (samples_ == 1) chaseVelocity_[i] = travel;
                const double impulse = travel - chaseVelocity_[i];
                chaseVelocity_[i] += .55 * impulse;
                const double limit = .30 * 65536;
                // Leave ordinary steering and suspension corrections on the shared pivot.
                constexpr double allowance = .06 * 65536;
                const double excess = impulse - std::clamp(impulse, -allowance, allowance);
                chaseLag_[i] = std::clamp(.52 * chaseLag_[i] + .38 * excess, -limit, limit);
                view.view.t[i] -= int32_t(std::lround(chaseLag_[i]));
            }
        }
        last_ = raw;
        last_.worldPosition[1] = fittedY;
        pose_ = next;
        camera_ = view;
        samples_ = 2;
    }
};

} // namespace gt2game
