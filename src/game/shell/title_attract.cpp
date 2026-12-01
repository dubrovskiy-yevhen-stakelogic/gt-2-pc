#include "game/shell/title_attract.h"

#include <iterator>
#include <stdexcept>

#include "gt2formats/exe_profile.h"
#include "gt2vfs/gtfs.h"

namespace gt2::shell {

TitleAttract::Step TitleAttract::Next(int demoCount) {
    Step s;
    if (arcade_) { // 0x8001156C: lb +0x10, + 1, >= 4 -> 0; 0 -> 0x8005D9AC(5) (does not return: the index stays)
        cycle = cycle + 1 < 4 ? cycle + 1 : 0;
        if (cycle == 0) {
            s.movie = true;
            return s;
        }
    }
    if (demoCount <= 0) throw std::runtime_error("attract: the demo file holds no replay");
    s.demo = demoIndex; // 0x80020E14 / 0x80020A98(file, 0x801055C0 / 0x801052C0, index)
    demoIndex = demoIndex + 1 < demoCount ? demoIndex + 1 : 0;
    return s;
}

std::string AttractDemoFilePath(const GuestImage& ovl1, const GtfsVolume& vol, uint8_t language) {
    if (ovl1.profile && (ovl1.profile->build == ExeBuild::kArcadeEu || ovl1.profile->build == ExeBuild::kSimEu)) {
        const std::string path = "arcade/demofile_eu.gmr.gz";
        if (!vol.Find(path)) throw std::runtime_error("attract: European demo file is missing");
        return path;
    }
    // 0x80020DCC / 0x80020A50: lbu career + 0 (language), lw table[language]. The numbers are file slots of that build's
    // boot table (US Simulation v1.2 0x24 / 0x25 / 0x23 for jp / us / eu; the reference US Arcade 0x1D / 0x1E / 0x1C; its
    // v1.1 revision 0x1F / 0x20 / 0x1E); every build resolves the same three files, so the language selects the path.
    static constexpr const char* kDemo[] = {"arcade/demofile_jp.gmr", "arcade/demofile_us.gmr", "arcade/demofile_eu.gmr"};
    if (language >= std::size(kDemo)) throw std::runtime_error("attract: no demo file of language " + std::to_string(language));
    const std::string path = kDemo[language];
    if (const GtfsEntry* entry = vol.Find(path)) return entry->path;
    if (const GtfsEntry* entry = vol.Find(path + ".gz")) return entry->path;
    throw std::runtime_error("attract: " + path + " is missing");
}

} // namespace gt2::shell
