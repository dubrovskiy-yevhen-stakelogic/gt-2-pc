#pragma once
// Native ports of the race view setup in the draw list of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): the view matrix RaceArcade::vf105 -> 0x0033eab8 builds in VU0 context 0
// (identity, CameraManager::vf03 0x00373548: camera vf14 = multiply by the camera matrix cam + 256, then by
// manager + 2688) and 0x00397d50 -> 0x0049f7d8 / 0x0049f658 / 0x004a5f48, which write the GS camera rows:
// 0x0084b020 / 0x0084b030 / 0x0084b040 = transposed rotation (w 0), 0x0084b050 = eye (w = matrix w), the basis
// 0x0084aff0..0x0084b01f and the sky rows 0x0084afc0..0x0084afef (their w lanes carry stale stack / register lanes
// of the original), 0x00624da8 (sky angle), 0x00624dac / 0x00624db0 (0x0049f640). sp arguments: entry stack pointer.
#include <cstdint>

#include "game/camera/cam_core.h"

namespace gt4::game::camera {

constexpr uint32_t kViewRows = 0x0084b020u;   // right, up, forward (transposed rotation), eye

// 0x00373548 (after 0x004a5348(0) + 0x004a7454 in 0x0033eab8): current matrix (vf28..vf31) = view matrix.
void ViewMatrix(Cam& c, uint32_t manager);
// 0x0049f7d8(f12..f17)
void ViewRows(Cam& c, const uint32_t f[6], uint32_t sp);
// 0x0049f658(x, y, z)
void SkyRows(Cam& c, uint32_t x, uint32_t y, uint32_t z, uint32_t sp);
// 0x004a5f48(y, x): octant-continuous pseudo angle in [0, 8).
uint32_t PseudoAngle(uint32_t y, uint32_t x);
// Head of 0x0033eab8(race, ...): manager (race vf +208 = RaceBase::vf26 0x00387e38, + 128) + 2568 (lens block
// +72, far clip) = course pack (race +108 -> +128 -> +4) +128 -> +32. Refuses (no write) for another race class.
void DrawFarClip(Cam& c, uint32_t race);
// RacePS2Base::vf76 0x0033c9c8(race) (frame thread, once per frame): head tracking rotation (0x001024a8 device
// angles, 0x001025e8 matrix) -> manager + 2624 .. + 2687. No device in the native race: angles 0.
void HeadTrackMatrix(Cam& c, uint32_t race);
// 0x00397d50(obj): 0x0049f7d8(0, 1, 0, 1, 0, 0) and 0x0049f640(obj[+3776], obj[+3780]).
void ViewSetup(Cam& c, uint32_t obj, uint32_t sp);

// ---- projection (VU0 context 1 of 0x0033eab8) ----
// 0x003fb4c0(lens, a1): current matrix = S x L x P x current (0x004a7698 three times): P = perspective rows
// (1 0 0 0) (0 1 0 0) (0 0 -(f+n)/(f-n) -1) (0 0 -2fn/(f-n) 0) with n = lens +68, f = lens +72; L = lens +0..+63;
// S = diag(s, s, 1, 1), s = lens +76 (x lens +64 when a1 != 0). Frame words (P, then S) at sp - 160.
void LensPerspective(Cam& c, uint32_t lens, uint32_t a1, uint32_t sp);
// 0x00379aa8: K = (int)((-log(m11) / ln 2 + [0x00623874]) * 256) of the current matrix -> scratchpad 0x70002044
// (0x004a4550 case 10, the texture LOD K); the matrix is stored at sp - 80.
void LensLodK(Cam& c, uint32_t sp);
// CameraVariable::vf13 0x00379588(cam, lens) (CameraDesigner::vf13 0x0037c098 calls it): 128-byte lens copy at
// sp - 160 with near x cam +28, far x cam +32, zoom = cam +36 -> LensPerspective(copy, 1), LensLodK.
void VariableProjection(Cam& c, uint32_t cam, uint32_t lens, uint32_t sp);
// CameraOnBoard::vf13 0x0037a208(cam, lens): 128-byte lens copy at sp - 144, zoom = cam +36 ->
// LensPerspective(copy, byte cam +614), LensLodK.
void OnBoardProjection(Cam& c, uint32_t cam, uint32_t lens, uint32_t sp);
// CameraManager::vf02 0x00373490(f12): f12 == 0 -> camera vf +104 (CameraDesigner / CameraVariable / CameraOnBoard
// above). Not in the measured coverage, refused: no current camera (LensPerspective(manager + 2496, 0)), f12 != 0
// (camera vf +128).
void ManagerProjection(Cam& c, uint32_t manager, uint32_t f12, uint32_t sp);
// Context-1 part of 0x0033eab8(race, f12) at entry sp entrySp: 0x004a5348(1), identity, vf02, 0x004a7698(race +
// 0xe36c); out = the context-1 matrix then (the value 0x00456918 reads); then context 0 again (0x00456918's
// own switches; its LOD factor 0x008465e4 is renderer state and not ported).
void DrawProjection(Cam& c, uint32_t race, uint32_t f12, uint32_t entrySp, uint32_t out[16]);
// Mirror view condition of 0x0033eab8 (0x0033ef10..0x0033f0a4), evaluated without its writes (race +0xe324 /
// +0xe328 / the mirror rectangle): RacePS2Base::vf118 0x00341cc8 = ratio (vf119) > 0.01 && race +3272 == 0 &&
// CameraManager::vf52 0x00373e30 (current camera vf29: CameraVariable 0; CameraOnBoard 0x0037bb50 = byte +616 == 0 &&
// byte +621);
// RacePS2Base::vf120 (the mirror pass) runs when that holds and ratio > 0.999. ratio: RaceArcade::vf119 0x0038bcd8
// (1.0 without the object at race +0xe420). The transition clears GS depth only; it has no mirror scene.
bool MirrorShown(const Cam& c, uint32_t race, uint32_t* ratio);
uint32_t MirrorRatio(const Cam& c, uint32_t race); // vf119, raw EE f0 including live HUD envelope
// The camera-manager state the mirror pass RacePS2Base::vf120 0x00341e50(race, a1, a2) leaves behind: lens far
// manager +2568 = 120.0 (a2 == 0, the race frame's call) / 60.0, set before its projection; the next frame's
// DrawFarClip resets it. The rest of the pass (mirror projection, view rows 0x00397d48, rendering, scratchpad LOD K)
// is display and not ported.
void MirrorPassFar(Cam& c, uint32_t race, uint32_t a2);

} // namespace gt4::game::camera
