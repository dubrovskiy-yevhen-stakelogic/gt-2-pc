#pragma once
#include "vehicle_arena.h"
#include "game/sim/race_sim.h"
namespace gt4::host {
// Offline circuit adapter. Native surfaces must match the imported GT4 course.
// Empty labels are GT2 cars: their actual host poses feed the native AI sensors.
class RaceBridge final : public gt2::sim::ExternalDynamics {
public:
    RaceBridge(const std::filesystem::path& data,const std::string& course,
               gt2::sim::RaceSim& race,std::span<const std::string> labels);
    bool Owns(size_t slot)const override{return owned_.at(slot);}
    void Advance(std::span<gt2::sim::Car> cars,const gt2::sim::PadRecord* pads,bool held,int32_t (*deltas)[4]) override;
    void AfterContacts(std::span<gt2::sim::Car> cars,bool held) override;
private:
    VehicleArena arena_;
    std::vector<bool> owned_;
    void Observe(size_t slot,const gt2::sim::CarBody& body,bool dimensions);
    void Publish(size_t slot,gt2::sim::CarBody& body,bool pose);
};
}
