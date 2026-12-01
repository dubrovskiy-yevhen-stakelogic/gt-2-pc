#pragma once
// Internal functions of the race camera port, exposed for the per-function capture rows (tools/gt4verify
// camera_rows.cpp). Same conventions as cam_core.h; each name carries the original's address.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

// camera_view.cpp
void ViewSampleCar(Cam& c, uint32_t view);                                   // 0x003fbe70
void ViewEvents(Cam& c, uint32_t view, uint32_t frame);                       // 0x003fc320 (frame = its sp)
void EventTimer(Cam& c, uint32_t view, uint32_t index, uint32_t trigger, uint32_t f12, uint32_t f13, uint32_t f14,
                uint32_t f15, uint32_t f16);                                  // 0x003fc168
uint32_t CameraSpecFlag(Cam& c, uint32_t obj, int32_t index);                 // 0x003fcab0
uint32_t Cubic(const Cam& c, uint32_t p, uint32_t t);                         // 0x0036f778

// camera_designer.cpp
uint32_t Curve(const Cam& c, uint32_t curve, uint32_t x);                     // 0x003ddbc8
void Spring(Cam& c, uint32_t p, uint32_t x);                                  // 0x00385098
void AngleFollow(Cam& c, uint32_t p, uint32_t state, uint32_t noisy, uint32_t target, uint32_t weight);  // 0x00384ee8
void Noise(Cam& c, uint32_t q, uint32_t state, uint32_t a, uint32_t b);       // 0x00384c48
void History(Cam& c, uint32_t h, uint32_t x);                                 // 0x00384db8
uint32_t NearCurve(uint32_t x);                                               // 0x0036edb0
uint32_t Fov(uint32_t a, uint32_t b, uint32_t c);                             // 0x0036ebe8
uint32_t Wrap360(uint32_t x);                                                 // 0x0036ead8
uint32_t AngleDiff(uint32_t a, uint32_t b);                                   // 0x0036eb98
uint32_t CarDepth(Cam& c, uint32_t target, uint32_t matrix);                  // 0x003fd260
void DesignerUpdate(Cam& c, uint32_t cam, uint32_t view, uint32_t frame);     // 0x0037c138 (frame = its sp)
uint32_t EventB(Cam& c, uint32_t car, uint32_t a1, uint32_t a2, uint32_t a3);   // 0x003fd528 (camera_view.cpp)
void DesignerLens(Cam& c, uint32_t cam);                                      // 0x003794a8
void MatStoreGuest(Cam& c, uint32_t a);                                       // 0x004a7550

void SpringInit(Cam& c, uint32_t p, uint32_t f12, uint32_t f13, uint32_t f14, uint32_t f15, uint32_t f16,
                uint32_t f17, uint32_t f18);                                  // 0x00385058
void AngleInit(Cam& c, uint32_t p, uint32_t rng, uint32_t f12, uint32_t f13, uint32_t f14);  // 0x00384e58

// camera_onboard.cpp (CameraSys::CameraOnBoard)
uint32_t OnBoardUpdate(Cam& c, uint32_t cam, uint32_t race, uint32_t pad, uint32_t view, uint32_t sp);  // 0x0037a458 vf10
void OnBoardLens(Cam& c, uint32_t cam);                                       // 0x0037a170 vf12

// camera_pathanim.cpp (CameraSys::CameraPathanim, the standing-start countdown camera)
void PathanimStart(Cam& c, uint32_t cam, uint32_t view, uint32_t course, int32_t frames, uint32_t replay);   // 0x0037d338 vf39
uint32_t PathanimUpdate(Cam& c, uint32_t cam, uint32_t sp);                  // 0x0037d620 vf10

// camera_setup.cpp
void SoundLevelsReset(Cam& c, uint32_t p, uint32_t org);                      // 0x004009f0
void ShakeReset(Cam& c, uint32_t p, uint32_t rng);                            // 0x00400758
void CameraVariableReset(Cam& c, uint32_t o);                                 // 0x00378cb8

// camera_manager.cpp
uint32_t Vf27(const Cam& c, uint32_t mgr, uint32_t k);                        // 0x00373700 (CameraManager vf +0xd8)
void Mode0(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t k, uint32_t flags, uint32_t sp);  // 0x00374e90
void Mode1(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t k, uint32_t flags, uint32_t sp);  // 0x003751f0
void Mode3(Cam& c, uint32_t mgr, uint32_t race, uint32_t k, uint32_t flags, uint32_t sp);  // 0x00375860
void Vf22(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t a3, uint32_t entrySp);           // 0x00372df8

} // namespace gt4::game::camera
