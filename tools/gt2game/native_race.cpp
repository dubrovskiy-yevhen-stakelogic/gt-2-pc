#include "native_race.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include "gt2formats/json.h"
#include <cstdlib>
#include <filesystem>
#include <map>
#include <stdexcept>
#ifdef GT2_NATIVE_GT4
#include "race_bridge.h"
#endif
namespace gt2game {
void AttachNativeRace(gt2::sim::RaceSim& race,const gt2::DiscImage& disc,const gt2::GtfsVolume& vol,
                      const RaceData& data,gt2::sim::SimulationMode mode){
    using namespace gt2::sim;
    if(mode==SimulationMode::Gt2 || data.simulationEvent)return;
#ifndef GT2_NATIVE_GT4
    (void)race;(void)disc;(void)vol;
    throw std::runtime_error("GT4 physics is unavailable in this build.");
#else
    std::vector<std::string> labels(race.CarCount());bool any=false;
    std::map<std::string,std::string> catalogue;
    if(vol.Has("carparam/gt4_expansion.json")){
        const auto bytes=vol.Read("carparam/gt4_expansion.json");
        const auto document=gt2::json::Parse(std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
        const auto& cars=document.Require("cars");
        for(size_t i=0;i<cars.Size();++i){const auto& c=cars.At(i);catalogue.emplace(c.Require("id").AsString(),c.Require("label").AsString());}
    }
    for(size_t i=0;i<labels.size();++i){
        const auto& id=data.carIds.at(i);
        const auto origin=vol.IsExpansionAsset("carobj/"+id+".cdo")?VehicleOrigin::Gt4:VehicleOrigin::Gt2;
        if(BackendFor(mode,origin)==SimulationBackend::Gt2)continue;
        const auto found=catalogue.find(id);
        if(origin!=VehicleOrigin::Gt4 || found==catalogue.end())
            throw std::runtime_error("GT4 physics needs GT4 catalogue cars. Use Hybrid for mixed grids.");
        labels[i]=found->second;any=true;
    }
    if(!any)return; // Hybrid with an entirely GT2 field has no native state.
    if(!data.trackName.starts_with("gt4_"))throw std::runtime_error("GT4 physics needs an exported GT4 course.");
    std::filesystem::path root;
    if(const char* configured=std::getenv("GT2_GT4_NATIVE_DATA"))root=configured;
    else {
        const std::filesystem::path discRoot=disc.DataDirectory();
        for(const auto& path: {discRoot/"gt4-native",discRoot.parent_path()/"gt4-native",std::filesystem::path("native-data")})
            if(std::filesystem::is_regular_file(path/"COMPONENTS.json")){root=path;break;}
    }
    if(root.empty())throw std::runtime_error("Export Physics + AI and install native-data as runtime/gt4-native.");
    const auto manifest=gt2::json::ReadFile((root/"COMPONENTS.json").string());
    if(manifest.Require("format").AsString()!="gt4-native-source-data" || manifest.IntAt("version")<3)
        throw std::runtime_error("Update the GT4 Physics + AI export (Env0 data required).");
    bool physics=false,ai=false;const auto& components=manifest.Require("components");
    for(size_t i=0;i<components.Size();++i){physics|=components.At(i).AsString()=="physics";ai|=components.At(i).AsString()=="ai";}
    if(!physics || !ai)throw std::runtime_error("This combined setting requires both Physics and AI exports.");
    race.SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(root,data.trackName.substr(4),race,labels));
#endif
}
}
