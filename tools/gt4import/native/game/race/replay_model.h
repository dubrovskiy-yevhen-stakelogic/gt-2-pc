#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/replay_transition.h"

namespace gt4::game::race {
void InitHumanPose(const GuestRam &ram, uint32_t pose);                                             // 00419068
void InitHumanModel(const GuestRam &ram, uint32_t human);                                           // 003b0a00
void InitRaceDriverModel(const GuestRam &ram, uint32_t human);                                      // 003b1858
void InitRaceCrewModel(const GuestRam &ram, uint32_t human);                                        // 003b1c68
void InitCarModelHandle(const GuestRam &ram, uint32_t handle);                                      // 00450980
uint32_t ModelPoolTake(const GuestRam &ram, uint32_t pool);                                         // 004638d8
void ModelPoolReturn(const GuestRam &ram, uint32_t pool, uint32_t block);                           // 00463908
uint32_t ReleaseSharedModel(const GuestRam &ram, uint32_t table, uint32_t part);                    // 003ed848
uint32_t DetachCarModel(const GuestRam &ram, uint32_t handle);                                      // 00450ad0
void ReleaseRaceModel(const GuestRam &ram, uint32_t model, ReplayExternals &ext);                   // 0038fb58
uint32_t CopyHumanWeights(const GuestRam &ram, uint32_t dst, uint32_t src);                         // 003b0510
uint32_t CopyHumanChannels(const GuestRam &ram, uint32_t dst, uint32_t src);                        // 003b05b8
uint32_t CopyHumanMotion(const GuestRam &ram, uint32_t dst, uint32_t src);                          // 003b0848
uint32_t CopyHumanPose(const GuestRam &ram, uint32_t dst, uint32_t src);                            // 00419810
uint32_t CopyHumanState(const GuestRam &ram, uint32_t dst, uint32_t src);                           // 003b08f8
void ResetHumanInstance(const GuestRam &ram, uint32_t human, ReplayExternals &ext);                 // 003b1030
void CreateHumanInstance(const GuestRam &ram, uint32_t human, ReplayExternals &ext);                // 003b0f00
uint32_t CopyHumanModel(const GuestRam &ram, uint32_t dst, uint32_t src, ReplayExternals &ext);     // 003b0b20
uint32_t CopyRaceHumanModel(const GuestRam &ram, uint32_t dst, uint32_t src, ReplayExternals &ext); // 003b1b88
} // namespace gt4::game::race
