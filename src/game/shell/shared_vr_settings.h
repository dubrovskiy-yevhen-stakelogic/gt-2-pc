#pragma once
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace gt2::shell {
inline std::string sharedVrSettingsPath;
inline bool SharedVrKey(const std::string& key) {
    if(key.starts_with("cockpit_car_height_") || key=="race_view" || key=="race_view_version" || key=="race_opponents" || key=="race_opponent_source" || key=="race_simulation_mode" || key.starts_with("vr_") || key.starts_with("pc_binding_") || key=="pc_custom_bindings" || key=="pc_brake_reverse" || key=="pc_steering_stick" || key=="pc_right_stick_pedals" || key=="gt4_model_set") return true;
    for(const char* name : {"cockpit","cockpit_wheel","cockpit_seat_height","cockpit_seat_back","cockpit_mirror","cockpit_side_mirrors","cockpit_clear_glass","cockpit_mirror_scale","hd_assets","units","adaptive","rumble","profiler","frame_rate","frame_cap","vsync",
                           "render_scale","render_height","msaa","texture_filter","texture_mapping","scenery_detail","draw_distance",
                           "mirror_draw_distance","static_course_cache","car_reflections","modern_car_reflections","distance_fade","edge_smoothing","bloom",
                           "lamp_glow","lamp_quality","lamp_volume","lamp_shadows","lamp_damage","depth_of_field"})
        if(key==name) return true;
    return false;
}
inline std::string VrPreferences(const std::string& text) {
    std::istringstream in(text); std::ostringstream out; std::string line;
    while(std::getline(in,line)) {
        if(!line.empty() && line.back()=='\r') line.pop_back();
        const auto eq=line.find('=');
        if(eq!=std::string::npos && SharedVrKey(line.substr(0,eq))) out<<line<<'\n';
    }
    return out.str();
}
inline std::string MigrateRaceViewPreferences(const std::string& text) {
    std::istringstream versionInput(text);
    std::string line;
    while (std::getline(versionInput, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "race_view_version=2") return text;
    }
    std::istringstream input(text);
    std::ostringstream output;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // The hood view occupies index 1; older chase and hidden views shift by one.
        if (line.size() == 11 && line.starts_with("race_view=") && line[10] >= '1' && line[10] <= '3')
            ++line[10];
        output << line << '\n';
    }
    output << "race_view_version=2\n";
    return output.str();
}
inline std::string ReadPreferences(const std::filesystem::path& path) {
    std::ifstream in(path); std::ostringstream out; out<<in.rdbuf(); return out.str();
}
inline void WritePreferences(const std::filesystem::path& path,const std::string& text) {
    if(!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    auto temp=path; temp += ".tmp";
    { std::ofstream out(temp,std::ios::trunc); out<<text; out.flush(); if(!out) throw std::runtime_error("cannot write preferences"); }
#ifdef _WIN32
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("cannot replace preferences");
#else
    std::filesystem::rename(temp,path);
#endif
}
inline void InitializeSharedVrSettings(const std::filesystem::path& saves,const std::string& defaults,const std::string& overlayDefaults) {
    sharedVrSettingsPath=(saves/"vr-settings.txt").string();
    if(std::filesystem::is_regular_file(sharedVrSettingsPath)) return;
    std::filesystem::path latest;
    for(const char* disc : {"arcade","simulation"}) {
        const auto path=saves/disc/"settings.txt.overlay";
        if(std::filesystem::is_regular_file(path) && (latest.empty() || std::filesystem::last_write_time(path)>std::filesystem::last_write_time(latest))) latest=path;
    }
    const auto base=latest.empty()?defaults:ReadPreferences(latest.parent_path()/"settings.txt");
    const auto overlay=latest.empty()?overlayDefaults:ReadPreferences(latest);
    WritePreferences(sharedVrSettingsPath,VrPreferences(defaults)+VrPreferences(base)+VrPreferences(overlay));
}
}
