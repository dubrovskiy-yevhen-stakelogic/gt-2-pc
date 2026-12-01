#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/replay_transition.h"

namespace gt4::game::race {
uint32_t ReplayBuffer(const GuestRam &ram, uint32_t slot);                                                  // 003466b8
uint32_t ReplayPage(const GuestRam &ram, uint32_t slot, uint32_t page);                                     // 003466d8
void CopyReplayBuffer(const GuestRam &ram, uint32_t destination, uint32_t source);                          // 00346708
void SelectReplayPage(const GuestRam &ram, uint32_t manager, uint32_t page);                                // 00346890
void ResetReplayStream(const GuestRam &ram, uint32_t stream);                                               // 00345be0
void ResetReplayManager(const GuestRam &ram, uint32_t manager);                                             // 00346b70
void BindReplayCar(const GuestRam &ram, uint32_t info, uint32_t car);                                       // 003b6ae8
void InitReplayLaps(const GuestRam &ram, uint32_t history, uint32_t mode);                                  // 003bba30
void StoreReplayBestLap(const GuestRam &ram, uint32_t info);                                                // 003b4fa0
uint32_t CopyReplayCurve(const GuestRam &ram, uint32_t destination, uint32_t source);                       // 003919a8
uint32_t CopyReplaySound(const GuestRam &ram, uint32_t destination, uint32_t source, ReplayExternals &ext); // 00462cc0
uint32_t CopyReplayCarAudio(const GuestRam &ram, uint32_t destination, uint32_t source,
                            ReplayExternals &ext); // 003930d8
void CopyReplayEntry(const GuestRam &ram, uint32_t destination, uint32_t source, uint32_t save,
                     ReplayExternals &ext); // 003b5070; model clone 003b5020 remains external
uint32_t CloneReplayModel(const GuestRam &ram, uint32_t destination, uint32_t source,
                          ReplayExternals &ext); // 0038fa88, model lifecycle/resource boundaries
void CloneReplayEntryModel(const GuestRam &ram, uint32_t entry, uint32_t source,
                           ReplayExternals &ext); // 003b5020
} // namespace gt4::game::race
