#pragma once
#include "vehicle_arena.h"
#include "game/sim/race_sim.h"
namespace gt4::host {
// Offline circuit adapter for native GT4 or converted GT2 collision surfaces.
// Empty labels are GT2 cars: their actual host poses feed the native AI sensors.
class RaceBridge final : public gt2::sim::ExternalDynamics {
public:
    RaceBridge(const std::filesystem::path& data,const std::string& course,
               gt2::sim::RaceSim& race,std::span<const std::string> labels,bool hostCourse=false,bool preserveMotion=false, std::span<const gt2::sim::CarParams> hostParams = {});
    bool Owns(size_t slot)const override{return owned_.at(slot);}
    bool HostDriverFallback() const override { return hostDriver_; }
    bool UsesHostDriver(size_t slot)const override{return hostDriver_ && owned_.at(slot);}
    void HostDriverInput(size_t slot,const gt2::sim::CarBody& body,const gt2::sim::GearRequest& request) override;
    void Advance(std::span<gt2::sim::Car> cars,const gt2::sim::PadRecord* pads,bool held,int32_t (*deltas)[4]) override;
    void AfterMovement(std::span<gt2::sim::Car> cars,bool held) override;
    void AfterContacts(std::span<gt2::sim::Car> cars,bool held) override;
private:
    VehicleArena arena_;
    bool hostDriver_=false,hostDistances_=false;
    unsigned nativeSteps_=2;
    std::vector<bool> owned_;
    std::vector<VehicleArena::Controls> hostInputs_;
    void Observe(size_t slot,const gt2::sim::CarBody& body,bool dimensions,bool visual=true);
    void Publish(size_t slot,gt2::sim::CarBody& body,bool pose);
};
}
