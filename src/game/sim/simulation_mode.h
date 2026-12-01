#pragma once
#include <cstdint>
namespace gt2::sim {
// Catalogue origin is stable even when a GT2 car uses a GT4 replacement mesh.
enum class VehicleOrigin : uint8_t { Gt2, Gt4 };
enum class SimulationMode : uint8_t { Gt2, Gt4, Hybrid };
enum class SimulationBackend : uint8_t { Gt2, Gt4 };
constexpr SimulationMode ParseSimulationMode(int value) {
    return value>=0 && value<=2 ? SimulationMode(value) : SimulationMode::Gt2;
}
constexpr SimulationBackend BackendFor(SimulationMode mode, VehicleOrigin origin) {
    return mode==SimulationMode::Gt4 || (mode==SimulationMode::Hybrid && origin==VehicleOrigin::Gt4)
        ? SimulationBackend::Gt4 : SimulationBackend::Gt2;
}
constexpr const char* SimulationModeLabel(SimulationMode mode) {
    return mode==SimulationMode::Gt4 ? "GT4" : mode==SimulationMode::Hybrid ? "Hybrid" : "GT2";
}
// Physics and AI use the same selected backend. Human cars retain player input until the normal race-state AI handoff.
// Availability is supplied by the race adapter, not by the presence of exported assets.
constexpr bool CanUseSimulationMode(SimulationMode mode, bool gt4AdapterReady) {
    return mode==SimulationMode::Gt2 || gt4AdapterReady;
}
}
