#include "gt2_course_surface.h"
#include "game/career/results.h"
#include "race_bridge.h"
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
    const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
    const auto courseData=gt2::sim::BuildRaceCourseData(track,extras,gt2::ParseTrackRaceData(tro),overlay,false);
    const auto model=gt2::ParseCarModel(vol.Read("carobj/nr32n.cdo"));
    const auto dimensions=gt2::BodyDimensionsOf(model);
    auto slot=gt2::sim::SlotFromTrackGrid(track,course,0,gt2::sim::CarNoseOffset(dimensions.bboxFront,dimensions.scaleShift));
    slot.entryKind=gt2::sim::kEntryPlayer1;slot.controlClass=0;
    gt2::sim::RaceShellOptions options;options.countdown=false;
    const size_t carCount=argc>4 && std::string(argv[4])=="solo"?1:16;
    std::vector<gt2::sim::RaceSlot> grid;
    std::vector<gt2::sim::CarParams> fleet(carCount,params);
    std::vector<std::string> labels(carCount);
    for(size_t i=0;i<carCount;++i){
        auto entry=gt2::sim::SlotFromTrackGrid(track,course,i,0);
        entry.entryKind=i?gt2::sim::kEntryAi:gt2::sim::kEntryPlayer1;
        entry.controlClass=2;grid.push_back(entry);
        if(i%2==0)labels[i]="r32_skyline_gtr_v_93";
    }
    options.lapCount=1;
    auto race=std::make_unique<gt2::sim::RaceSim>();
    race->Setup(track,extras,constants,courseData,fleet,grid,options);
    race->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*race,labels,true));
    unsigned finishEvents=0;
    race->Shell().Hooks().user=&finishEvents;
    race->Shell().Hooks().finished=[](void* user,int car,int,int32_t){if(car==0)++*static_cast<unsigned*>(user);};
    std::array<gt2::sim::PadRecord,16> pads{};
    unsigned ticks=0;
    for(;ticks<12000 && !race->Shell().State().finishPosition;++ticks){
        race->Step(pads.data());
        if(ticks%600==0)std::cout<<"career tick="<<ticks<<" lap="<<int(race->CarAt(0).body.lap)<<std::endl;
    }
    const auto& results=race->Shell().State();
    const int position=results.finishPosition;
    if(position<1 || size_t(position)>carCount || finishEvents!=1 || !race->CarAt(0).body.finishFlag)
        throw std::runtime_error("Native career player did not produce one valid finish");
    if(results.results[0].finishTime<=0 || results.results[0].position!=position)
        throw std::runtime_error("Native career finish lost player results");
    auto record=std::make_unique<gt2::career::CareerRecord>();
    auto garage=std::make_unique<gt2::career::GarageBlock>();
    gt2::career::PrizeBlock prizes{};
    for(unsigned i=0;i<6;++i)prizes.prize[i]=int32_t(6000-i*1000);
    garage->money=10000;gt2::career::AddRaceEntry(*record);
    const auto award=gt2::career::ApplyRaceResult(*record,*garage,prizes,position,0,race->RaceClock());
    const int expected=position<=6?prizes.prize[position-1]:0;
    if(award.position!=position || award.prize!=expected || garage->money!=10000+expected || record->races!=1)
        throw std::runtime_error("Native career result did not reach prize and statistics accounting");
    const auto time=results.results[0].finishTime;
    for(unsigned tick=0;tick<300 && !race->RaceTaskOver();++tick)race->Step(pads.data());
    if(finishEvents!=1 || race->Shell().State().finishPosition!=position || race->Shell().State().results[0].finishTime!=time)
        throw std::runtime_error("Cooldown changed the career finish result");
    std::cout<<"career finish ticks="<<ticks<<" position="<<position<<" time="<<time<<" prize="<<award.prize<<" passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
