#pragma once
#include <algorithm>
#include <ostream>
#include <string_view>
#include <vector>

namespace gt2game {
struct QuestRefreshProfiles {
    int gt2 = 45, gt4 = 36, native = 72;
    bool imported = false;

    void Load(std::string_view key, std::string_view value) {
        if (key == "vr_refresh") {
            // Older versions encoded the single AppSW choice as half the display rate.
            if (value == "36" || value == "72") native = 72;
            else if (value == "45" || value == "90") native = 90;
            else if (value == "80") native = 80;
            else if (value == "120") native = 120;
        } else if (key == "vr_appsw_gt2" || key == "vr_appsw_gt4") {
            auto& rate = key == "vr_appsw_gt4" ? gt4 : gt2;
            if (value == "0") rate = 0;
            if (value == "36") rate = 36;
            if (value == "45") rate = 45;
        }
    }
    void Save(std::ostream& out) const {
        out << "vr_refresh=" << native << "\nvr_appsw_gt2=" << gt2 << "\nvr_appsw_gt4=" << gt4 << '\n';
    }
    int Rate(const std::vector<int>& offered) const {
        const int mode = imported ? gt4 : gt2;
        if (mode && std::find(offered.begin(), offered.end(), mode) != offered.end()) return mode;
        if (std::find(offered.begin(), offered.end(), native) != offered.end()) return native;
        for (int hz : offered) if (hz >= 72) return hz;
        return 0;
    }
    bool Cycle(int& value, bool appSW, const std::vector<int>& offered, int direction) const {
        std::vector<int> choices;
        if (appSW) choices.push_back(0);
        for (int hz : offered)
            if ((hz == 36 || hz == 45) == appSW) choices.push_back(hz);
        if (choices.empty()) return false;
        const auto it = std::find(choices.begin(), choices.end(), value);
        const int count = int(choices.size());
        const int next = it == choices.end() ? 0 : (int(it - choices.begin()) + direction + count) % count;
        if (choices[next] == value) return false;
        value = choices[next];
        return true;
    }
};
} // namespace gt2game
