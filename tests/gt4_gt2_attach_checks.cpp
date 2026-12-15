#include "gt2_course_surface.h"
#include "race_bridge.h"
#include "../tools/gt2game/native_race.h"
#include <cstdlib>
#include "gt2formats/car_params.h"
#include "gt2formats/car_model.h"
#include "game/sim/disc_data.h"
#include "gt2formats/car_info.h"
#include <memory>
#include "game/sim/race_sim.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include <bit>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv){try{
    if(argc<3)throw std::runtime_error("GT2 disc directory, GT4 native data directory, [course]");
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    const auto tro=vol.Read("crsobj/"+std::string(argc>3?argv[3]:"seattle")+".tro");const auto track=gt2::ParseTrack(tro);
    const auto extras=gt2::sim::BuildCourseExtras(track,tro);const gt2::sim::NativeCourse course(track,extras);
    const auto tables=gt2::CarParamTables::Load(vol);
    auto config=gt2::StockCarConfig(tables,gt2::PackCarId("nr32n"));
    const auto params=gt2::BuildCarParams(vol,tables,config);
    const auto overlay=gt2::LoadOverlayImage(disc,0),exe=gt2::LoadExeImage(disc);
    gt2::sim::ShellState shell;shell.gameMode=2;
    const auto courseData=gt2::sim::BuildRaceCourseData(track,extras,gt2::ParseTrackRaceData(tro),overlay,false);
    const auto model=gt2::ParseCarModel(vol.Read("carobj/nr32n.cdo"));
    const auto dimensions=gt2::BodyDimensionsOf(model);
    auto slot=gt2::sim::SlotFromTrackGrid(track,course,0,gt2::sim::CarNoseOffset(dimensions.bboxFront,dimensions.scaleShift));
    slot.entryKind=gt2::sim::kEntryPlayer1;slot.controlClass=0;
    gt2::sim::RaceShellOptions options;options.countdown=false;
    if(argc<3)throw std::runtime_error("GT2 disc and prepared native-data required");
#ifdef _WIN32
    _putenv_s("GT2_GT4_NATIVE_DATA",argv[2]);
#else
    setenv("GT2_GT4_NATIVE_DATA",argv[2],1);
#endif
    const std::array<std::string,1> labels{"r32_skyline_gtr_v_93"};
    auto actual=std::make_unique<gt2::sim::RaceSim>();
    auto expected=std::make_unique<gt2::sim::RaceSim>();
    for(bool simulationEvent:{false,true})for(unsigned rateMode=0;rateMode<2;++rateMode)for(unsigned retry=0;retry<3;++retry){
        shell.frameRateMode=uint8_t(rateMode);
        const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
        actual->Setup(track,extras,constants,courseData,{params},{slot},options);
        expected->Setup(track,extras,constants,courseData,{params},{slot},options);
        gt2game::RaceData data;data.trackName="seattle";data.carIds={"z0909"};data.simulationEvent=simulationEvent;
        if(!vol.IsExpansionAsset("carobj/z0909.cdo"))throw std::runtime_error("R32 expansion fixture missing");
        gt2game::AttachNativeRace(*actual,disc,vol,data,gt2::sim::SimulationMode::Hybrid);
        expected->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*expected,labels,true));
        gt2::sim::PadRecord pad{};pad.throttle=1;
        for(unsigned tick=0;tick<unsigned(constants.step.rate)*3;++tick){
            actual->Step(&pad);expected->Step(&pad);
            const auto& a=actual->CarAt(0).body;const auto& b=expected->CarAt(0).body;
            for(unsigned k=0;k<3;++k)if(a.position[k]!=b.position[k])throw std::runtime_error("Production Hybrid differs from native adapter");
            if(a.engineRpm!=b.engineRpm || a.forwardSpeed!=b.forwardSpeed)throw std::runtime_error("Production Hybrid left GT2 drivetrain active");
        }
        const auto nativeBody=actual->CarAt(0).body;
        expected->Setup(track,extras,constants,courseData,{params},{slot},options);
        for(unsigned tick=0;tick<unsigned(constants.step.rate)*3;++tick)expected->Step(&pad);
        const auto& originalBody=expected->CarAt(0).body;
        if(nativeBody.forwardSpeed==originalBody.forwardSpeed && nativeBody.engineRpm==originalBody.engineRpm)
            throw std::runtime_error("GT2 and GT4 produced identical drivetrain results");
        if(retry==0)std::cout<<"Same 3-second throttle input: GT2 "<<originalBody.forwardSpeed/4096.f
            <<" m/s, GT4 "<<nativeBody.forwardSpeed/4096.f<<" m/s\n";
        for(unsigned toggle=0;toggle<4;++toggle){
            const auto mode=toggle%2?gt2::sim::SimulationMode::Hybrid:gt2::sim::SimulationMode::Gt2;
            const auto before=actual->CarAt(0).body;
            const auto resultBefore=actual->Shell().State().results[0];
            gt2game::AttachNativeRace(*actual,disc,vol,data,mode,true);
            if(actual->UsesExternalDynamics(0)!=(mode!=gt2::sim::SimulationMode::Gt2))
                throw std::runtime_error("Live switch did not change player physics ownership");
            if(std::memcmp(&before,&actual->CarAt(0).body,sizeof before)!=0 ||
               std::memcmp(&resultBefore,&actual->Shell().State().results[0],sizeof resultBefore)!=0)
                throw std::runtime_error("Live switch altered car state or race results");
            actual->Step(&pad);
            const auto& after=actual->CarAt(0).body;
            if(mode==gt2::sim::SimulationMode::Hybrid && before.forwardSpeed>8*4096){
                for(unsigned i=0;i<4;++i)
                    if(before.wheels[i].rimSpeed*4>before.forwardSpeed*3 &&
                       after.wheels[i].rimSpeed*2<before.forwardSpeed)
                        throw std::runtime_error("Live switch locked a rolling wheel");
            }
            if(std::abs(after.forwardSpeed-before.forwardSpeed)>4096*3)
                throw std::runtime_error("Live switch caused a speed discontinuity");
            for(unsigned k=0;k<3;++k)if(std::abs(after.position[k]-before.position[k])>4096*3)
                throw std::runtime_error("Live switch teleported the player");
            pad.flags=1;pad.steer=toggle%2?256:-256;
            for(unsigned tick=0;tick<unsigned(constants.step.rate)/2;++tick)actual->Step(&pad);
            if(mode==gt2::sim::SimulationMode::Hybrid){
                const auto& front=actual->CarAt(0).body.wheels[0];
                if(front.slipAngle==before.wheels[0].slipAngle && front.slipRatio==before.wheels[0].slipRatio)
                    throw std::runtime_error("Live switch retained stale tyre slip through a steering change");
            }
            pad.steer=0;
        }
        if(!retry && !simulationEvent){
            auto probe=std::make_unique<gt2::sim::RaceSim>();
            probe->Setup(track,extras,constants,courseData,{params},{slot},options);
            gt2game::AttachNativeRace(*probe,disc,vol,data,gt2::sim::SimulationMode::Hybrid);
            const int hz=constants.step.rate;
            gt2::sim::PadRecord input{};input.throttle=1;input.flags=1;
            for(int t=0;t<3*hz;++t)probe->Step(&input);
            gt2game::AttachNativeRace(*probe,disc,vol,data,gt2::sim::SimulationMode::Gt2,true);
            for(int t=0;t<hz;++t)probe->Step(&input);
            const auto& body=probe->CarAt(0).body;
            if(body.steerAngle || body.wheels[0].steerAngle || body.wheels[1].steerAngle)
                throw std::runtime_error("GT2 steering failed to centre after Hybrid");
            gt2game::AttachNativeRace(*probe,disc,vol,data,gt2::sim::SimulationMode::Hybrid,true);
            input.steer=4096;
            unsigned hits=0;
            for(int t=0;t<3*hz;++t){
                probe->Step(&input);
                const auto& car=probe->CarAt(0).body;
                if(!car.contactFlags)continue;
                ++hits;
                const double yaw=std::atan2(-double(car.basis[0][0]),double(car.basis[0][1]));
                const double error=std::remainder(yaw*4096/(2*std::acos(-1.))-car.heading,4096.);
                if(std::abs(error)>1)throw std::runtime_error("Camera basis out of sync with collision heading");
            }
            if(argc==3 && !hits)throw std::runtime_error("Seattle wall contact not exercised");
            std::cout<<"Checked "<<hits<<" contact steps at "<<hz<<" Hz\n";
        }
        // Invalid catalogue identity must leave the previous solver intact.
        gt2game::RaceData invalid=data;invalid.carIds[0]="nr32n";
        bool refused=false;
        try{gt2game::AttachNativeRace(*actual,disc,vol,invalid,gt2::sim::SimulationMode::Gt4,true);}
        catch(const std::exception&){refused=true;}
        if(!refused || !actual->UsesExternalDynamics(0))throw std::runtime_error("Failed switch lost active solver");
        gt2game::AttachNativeRace(*actual,disc,vol,invalid,gt2::sim::SimulationMode::Hybrid,true);
        if(actual->UsesExternalDynamics(0))throw std::runtime_error("Original GT2 car retained GT4 solver");
        std::cout<<(simulationEvent?"GT Mode":"Arcade")<<" "<<constants.step.rate<<" Hz: production Hybrid matches native GT4 player on GT2 Seattle\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
