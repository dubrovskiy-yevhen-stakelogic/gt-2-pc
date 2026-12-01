#pragma once
// Mot1 (GT4_Motion) option-track helpers of the camera port shared with other ports (CORE.GT4 US 1.01): defined in
// camera_pathanim.cpp next to the camera's own motion sampling.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

uint32_t MotOptRecordAt(const Cam& c, uint32_t opt, uint32_t time);                               // 0x0042a3d8
uint32_t MotOptAdvanceBy(const Cam& c, uint32_t opt, uint32_t time, int32_t level, uint32_t dt);  // 0x00429960
uint32_t MotStrcmp(const Cam& c, uint32_t a, uint32_t b);                                        // 0x0057f238
uint32_t MotChannelEval(Cam& c, uint32_t ch, uint32_t time);   // 0x0042daa0 (keeps the curve's cached key, curve +4)
void ConcourseCameraSample(Cam& c, uint32_t manager); // 0x004094c8

} // namespace gt4::game::camera
