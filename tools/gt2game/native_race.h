#pragma once
#include "race_common.h"
#include "game/sim/simulation_mode.h"
namespace gt2game {
gt2::sim::SimulationMode RequestedSimulationMode();
void AttachNativeRace(gt2::sim::RaceSim& race,const gt2::DiscImage& disc,const gt2::GtfsVolume& vol,
                      const RaceData& data,gt2::sim::SimulationMode mode, bool preserveMotion = false);
}
