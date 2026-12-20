#pragma once
#include <filesystem>
#include <cstdlib>
#include "gt2formats/generated_sponsor_aliases.h"
#include <array>
#include <string_view>
#include <string>

namespace gt2::generated {
// Independent from offline HD media/upscaling. Opt-in, presentation only.
inline bool enabled = false;
inline bool allowed = true;
enum Category : unsigned { Road, Vegetation, Buildings, Trackside, Signs, Horizon, Hud, Count };
inline constexpr std::array<std::string_view,Count> keys{"road","vegetation","buildings","trackside","signs","horizon","hud"};
inline constexpr std::array<const char*,Count> labels{"Road and terrain","Vegetation","Buildings","Trackside objects","Signs and markings","Sky and horizon","Race HUD"};
inline constexpr unsigned allCategories=(1u << Count)-1;
inline unsigned categories=allCategories;
inline unsigned ActiveMask() { return enabled && allowed ? categories : 0; }
inline std::filesystem::path root;
inline bool Enabled() { return enabled && allowed; }
inline void SetEnabled(bool value) { enabled = value; }
// Fixed course adverts and race-selected sponsors share replacement artwork.
inline std::string SponsorImageFor(std::string_view file) {
    constexpr std::string_view hex="0123456789abcdef";
    for(size_t i=0;i+40<=file.size();++i) {
        if(i && file[i-1]!='-')continue;
        const auto hash=file.substr(i,40);
        if(hash.find_first_not_of(hex)!=std::string_view::npos ||
           (i+40<file.size() && file[i+40]!='-' && file[i+40]!='.'))continue;
        for(const auto& alias:sponsorAliases)
            if(hash==alias.source)return std::string(alias.replacement)+".png";
        return std::string(hash)+".png";
    }
    return {};
}
inline std::filesystem::path CourseImagePath(const std::string& course,const std::string& file) {
    const auto local=root/course/file;
    if(std::filesystem::is_regular_file(local))return local;
    {
        const auto sponsor=SponsorImageFor(file);
        if(!sponsor.empty()) {
            const auto sharedSponsor=root/"_sponsors"/sponsor;
            if(std::filesystem::is_regular_file(sharedSponsor))return sharedSponsor;
        }
    }
    return root/"_shared"/file;
}
inline std::filesystem::path PackForMode(const std::filesystem::path& textures,const std::string& mode) {
    if(std::filesystem::is_directory(textures/mode))return textures/mode;
    // A dataset install folder ("simulation-aspec", "arcade-plus") uses the
    // pack of its retail mode unless the pack names the dataset itself.
    const auto base=mode.substr(0,mode.find('-'));
    return base!=mode && std::filesystem::is_directory(textures/base)?textures/base:textures;
}
inline std::filesystem::path discDir;
inline std::string discMode;
inline std::filesystem::path TextureDirectory(const std::filesystem::path& path) {
    auto local=path/"textures";
    if(std::filesystem::is_directory(local))return local;
    const char* overrideRoot=std::getenv("GT2_TEXTURE_PACK_ROOT");
    return overrideRoot && *overrideRoot ? std::filesystem::absolute(overrideRoot) : path.parent_path()/"textures";
}
inline std::filesystem::path DatasetPack(const std::filesystem::path& parent,const std::string& mode) {
    // A combined disc can switch modes without changing its install directory.
    auto name=discDir.filename();
    if(name=="simulation" || name=="arcade")return parent/mode;
    return parent/name;
}
inline std::filesystem::path ResolvePack(const std::string& mode) {
    namespace fs=std::filesystem;
    const auto parent=TextureDirectory(discDir);
    const auto named=DatasetPack(parent,mode);
    if(fs::is_directory(named))return named;
    if(!mode.empty() && fs::is_directory(parent/mode))return parent/mode;
    if(fs::is_directory(parent) && ((!fs::is_directory(parent/"simulation") && !fs::is_directory(parent/"arcade"))
        || fs::is_directory(parent/"_shared") || fs::is_directory(parent/"_gpu") || fs::is_directory(parent/"_hud")))
        return parent;
    return discDir/"generated-world";
}
inline void SelectPack(const std::string& mode) {
    discMode=mode;
    root=ResolvePack(mode);
}
inline bool PackAvailable() {
    if(discDir.empty())return false;
    try { return std::filesystem::is_directory(ResolvePack(discMode)); }
    catch(const std::filesystem::filesystem_error&) { return false; }
}
inline void SetRoot(const std::string& discPath) {
    auto path=std::filesystem::absolute(discPath).lexically_normal();
    if(!path.has_filename() || !std::filesystem::is_directory(path))path=path.parent_path();
    discDir=path;
    const auto mode=path.filename().string();
    SelectPack(mode.substr(0,mode.find('-')));
}
}
