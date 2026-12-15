#pragma once
#include <array>
#include <functional>
#include <filesystem>
#include <map>
#include <string>
#include <span>
#include <vector>
#include "game/physics/ai_guest.h"
#include "game/physics/carparams_specdb.h"
#include "game/physics/surface_effects.h"
namespace gt4::host {
// Host-owned allocation. Every car has its own native auxiliary tables; no
// seventh car is ever placed over the original six-slot conductor tables.
class VehicleArena {
public:
    static constexpr size_t Capacity=16;
    struct Vehicle { uint32_t car=0,parameters=0,conductor=0; std::string label; bool ai=false; };
    explicit VehicleArena(const std::filesystem::path& nativeData);
    void LoadCourse(const std::string& name);
    void LoadHostCourse(std::span<const uint8_t> runway, bool dirt = false);
    const Vehicle& Add(const std::string& label,bool ai=false, const std::function<void(uint8_t*)>& parameters = {});
    struct HostPoint { float x,y,radius,heading,distance,height,bank,gradient; uint8_t type,surface,attribute; };
    using HostLines=std::array<std::vector<HostPoint>,7>;
    bool BuildHostLines(const HostLines& lines);
    void UpdateAwareness();
    struct Controls { float steer=0,throttle=0,brake=0,handbrake=0; int8_t shift=0; bool reverse=false,manual=false,autopilot=false; uint8_t inputMode=6; };
    void Step(size_t slot,const Controls& controls);
    void Step(size_t slot,float steer,float throttle,float brake){Step(slot,Controls{steer,throttle,brake});}
    void Place(size_t slot,float x,float height,float z,float yaw,int rollingKmh=0);
    void PlaceAtOriginalGrid(size_t slot,size_t gridSlot);
    size_t OriginalGridSize();
    const std::map<std::string,uint32_t>& Labels()const{return labels_;}
    const std::vector<Vehicle>& Vehicles()const{return vehicles_;}
    game::physics::GuestRam Guest(){return {ram_.data(),scratch_.data()};}
private:
    std::filesystem::path root_;
    std::vector<uint8_t> ram_;
    std::array<uint8_t,16384> scratch_{};
    game::carparams::SpecDbSource db_;
    std::map<std::string,uint32_t> labels_;
    std::array<std::map<std::string,uint32_t>,2> tyreLabels_;
    std::vector<Vehicle> vehicles_;
    game::Vu0Random random_{};
    bool courseLoaded_=false,healthy_=true,requiresHostDriver_=false,hostDistances_=false,dirtCourse_=false;
};
}
