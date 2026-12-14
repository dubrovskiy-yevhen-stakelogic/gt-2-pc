#pragma once

namespace gt2game {
inline bool aiCatchUp = true;
inline bool AiCatchUpEnabled() { return aiCatchUp; }
inline bool cpuVariation = false; // "CPU Variation": the optional persona AI layer (default off)
inline bool CpuVariationEnabled() { return cpuVariation; }
}
