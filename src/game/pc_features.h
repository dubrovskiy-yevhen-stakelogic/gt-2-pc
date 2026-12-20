#pragma once
#include <cstdint>
namespace gt2::pc {
// Optional native menu overrides. Save-game bytes and earned records are never changed.
inline bool unlockCourses = false;
inline bool unlockCars = false;
inline bool expandedGarage = false;
inline bool unlockSimulationEvents = false;
inline bool simulationDamage = false; // Latched when loading a GT event; changing preferences must not change its replay.
inline bool skipRaceReplays = false; // no automatic replay after a race finish or a pause-menu exit
inline bool lampGlow = false, lampVolume = false, lampShadows = false, lampDamage = true;
inline int lampQuality = 0;
inline bool visualDamage = true; // dents on the car bodies from race impacts (presentation only); the Graphics and performance menu toggles it, GT2_VISUAL_DAMAGE=0 forces it off
// Car sound: Gain / Original (the port menu's Race settings). The player's car volumes (intake / exhaust + 30%, turbo /
// blow-off + 20%, tyres + 10%) ride RaceAudio::SetPlayerGainEnabled, which only the live race turns on: replays and the
// attract demo always keep the original mix.
inline bool carSoundGain = false;
// GT2+'s stock-turbo Turbo section (Change Parts, 0x8005F7C8). Auto applies the mod's fix only on a GT2+ disc;
// On applies it everywhere (A-Spec and retail included); Off keeps the retail menu on every disc.
enum class TurboSectionFix : uint8_t { kAuto, kOn, kOff };
inline TurboSectionFix turboSectionFix = TurboSectionFix::kAuto;
inline bool AppliesTurboSectionFix(bool isGt2PlusDisc) {
    return turboSectionFix == TurboSectionFix::kOn || (turboSectionFix == TurboSectionFix::kAuto && isGt2PlusDisc);
}
inline uint64_t unlockRevision = 0;
inline void SetUnlocks(bool courses, bool cars) {
    if (courses != unlockCourses || cars != unlockCars) ++unlockRevision;
    unlockCourses = courses;
    unlockCars = cars;
}
}
