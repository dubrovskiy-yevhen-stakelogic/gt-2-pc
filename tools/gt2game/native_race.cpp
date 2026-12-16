#include "native_race.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include "gt2formats/json.h"
#include "gt2formats/model_set.h"
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <map>
#include <stdexcept>
#ifdef GT2_NATIVE_GT4
#include "race_bridge.h"
#endif
namespace gt2game {
gt2::sim::SimulationMode RequestedSimulationMode() {
    using namespace gt2;
    const char* requested=std::getenv("GT2_EXPERIMENTAL_PHYSICS");
    if(!requested || !*requested)return sim::SimulationMode::Gt2;
    const std::string mode(requested);
    if(mode=="hybrid")return sim::SimulationMode::Hybrid;
    if(mode=="gt4")return sim::SimulationMode::Gt4;
    if(mode=="gt2")return sim::SimulationMode::Gt2;
    throw std::invalid_argument("GT2_EXPERIMENTAL_PHYSICS must be gt2, gt4 or hybrid");
}
void AttachNativeRace(gt2::sim::RaceSim& race,const gt2::DiscImage& disc,const gt2::GtfsVolume& vol,
                      const RaceData& data,gt2::sim::SimulationMode mode, bool preserveMotion){
    using namespace gt2::sim;
    if(mode==SimulationMode::Gt2){race.SetExternalDynamics(nullptr);return;}
#ifndef GT2_NATIVE_GT4
    (void)disc; (void)vol; (void)data; (void)preserveMotion;
    throw std::runtime_error("GT4 physics is unavailable in this build.");
#else
    std::vector<std::string> labels(race.CarCount());bool any=false;
    std::map<std::string,std::string> catalogue,models;
    if(vol.Has("carparam/gt4_expansion.json")){
        const auto bytes=vol.Read("carparam/gt4_expansion.json");
        const auto document=gt2::json::Parse(std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
        const auto& cars=document.Require("cars");
        for(size_t i=0;i<cars.Size();++i){const auto& c=cars.At(i);catalogue.emplace(c.Require("id").AsString(),c.Require("label").AsString());models.emplace(c.StringOr("code",""),c.Require("label").AsString());}
    }
    std::map<std::string,std::string> replacements;
    if(gt2::gt4ModelSetEnabled && gt2::Gt4ModelSetInstalled()){
        const auto manifest=gt2::json::ReadFile((gt2::gt4ModelSetRoot/"manifest.json").string());
        const auto& entries=manifest.Require("cars");
        for(const auto& id:data.carIds)if(const auto* entry=entries.Get(id.c_str())){
            const auto model=models.find(entry->StringOr("gt4Model",""));
            if(model!=models.end())replacements.emplace(id,model->second);
        }
    }
    for(size_t i=0;i<labels.size();++i){
        if(race.HasGhost() && race.CarAt(i).body.contactType==2)continue;
        const auto& id=data.carIds.at(i);
        const auto imported=catalogue.find(id),replacement=replacements.find(id);
        const bool native=imported!=catalogue.end() && vol.IsExpansionAsset("carobj/"+id+".cdo");
        const bool replaced=replacement!=replacements.end();
        if(BackendFor(mode,native || replaced?VehicleOrigin::Gt4:VehicleOrigin::Gt2)==SimulationBackend::Gt2)continue;
        labels[i]=native?imported->second:replaced?replacement->second:"@gt2";
        if(labels[i]=="@gt2" && i>=data.params.size())throw std::runtime_error("Missing GT2 vehicle parameters for GT4 physics.");
        any=true;
    }
    if(!any){race.SetExternalDynamics(nullptr);return;} // A GT2-only field has no native state.
    const bool hostCourse=!data.trackName.starts_with("gt4_");
    std::filesystem::path root;
    if(const char* configured=std::getenv("GT2_GT4_NATIVE_DATA"))root=configured;
    else if(!gt2::gt4ModelSetRoot.empty() && (hostCourse || std::filesystem::is_regular_file(gt2::gt4ModelSetRoot/"physics/vol/crs"/(data.trackName.substr(4)+".ad"))) &&
            std::filesystem::is_regular_file(gt2::gt4ModelSetRoot/"physics/COMPONENTS.json"))
        root=gt2::gt4ModelSetRoot/"physics";
    else {
        const std::filesystem::path discRoot=disc.DataDirectory();
        for(const auto& path: {discRoot/"gt4-native",discRoot.parent_path()/"gt4-native",std::filesystem::path("native-data")})
            if(std::filesystem::is_regular_file(path/"COMPONENTS.json")){root=path;break;}
    }
    if(root.empty())throw std::runtime_error("Run Export GT4 Data with GT4 USA v1.01 to enable experimental physics and AI.");
    const auto manifest=gt2::json::ReadFile((root/"COMPONENTS.json").string());
    if(manifest.Require("format").AsString()!="gt4-native-source-data" || manifest.IntAt("version")<3)
        throw std::runtime_error("Update the GT4 native data to format version 3 or later.");
    bool physics=false,ai=false;const auto& components=manifest.Require("components");
    for(size_t i=0;i<components.Size();++i){physics|=components.At(i).AsString()=="physics";ai|=components.At(i).AsString()=="ai";}
    if(!physics || (!hostCourse && !ai))throw std::runtime_error("Required GT4 physics or course AI data is missing.");
    race.SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(root,hostCourse?std::string():data.trackName.substr(4),race,labels,hostCourse,preserveMotion,data.params));
    for(size_t i=0;i<labels.size();++i)
        std::printf("physics: slot %zu (%s): %s%s%s\n",i,data.carIds[i].c_str(),labels[i].empty()?"GT2":"GT4",labels[i].empty()?"":" / ",labels[i].c_str());
    std::printf("physics: legacy replay export disabled for native dynamics\n");
#endif
}
}
