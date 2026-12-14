#include "gt2_course_surface.h"
#include "race_bridge.h"
#include "gt2formats/car_params.h"
#include "gt2formats/car_model.h"
#include "game/sim/disc_data.h"
#include "gt2formats/car_info.h"
#include <memory>
#include <chrono>
#include <fstream>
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
    auto race=std::make_unique<gt2::sim::RaceSim>();race->Setup(track,extras,constants,courseData,{params},{slot},options);
    const std::array<std::string,1> labels{"r32_skyline_gtr_v_93"};
    race->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*race,labels,true));
    gt2::sim::PadRecord pad{};pad.throttle=1;
    for(unsigned tick=0;tick<150;++tick){
        race->Step(&pad);
        const auto& b=race->CarAt(0).body;
        if(tick%30==0)std::cout<<"tick="<<tick<<" speed="<<b.forwardSpeed/4096.f<<" height="<<b.position[2]/4096.f<<" distance="<<b.courseDistance/65536.f<<std::endl;
    }
    if(race->CarAt(0).body.forwardSpeed<5*4096)throw std::runtime_error("GT4 player failed to accelerate in GT2 race loop");
    std::cout<<"GT4 player advanced through GT2 RaceSim on Seattle collision surface\n";
    {
        auto reverseRace=std::make_unique<gt2::sim::RaceSim>();
        reverseRace->Setup(track,extras,constants,courseData,{params},{slot},options);
        reverseRace->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*reverseRace,labels,true));
        gt2::sim::PadRecord reversePad{};reversePad.reverse=1;
        int32_t minimum=0;
        for(unsigned tick=0;tick<180;++tick){
            reverseRace->Step(&reversePad);
            minimum=std::min(minimum,reverseRace->CarAt(0).body.forwardSpeed);
        }
        std::cout<<"reverse minimum speed="<<minimum/4096.f<<'\n';
        if(minimum>-4096)throw std::runtime_error("GT4 reverse input did not move the player backwards");
    }
    {
        auto countdown=std::make_unique<gt2::sim::RaceSim>();
        auto startOptions=options;startOptions.countdown=true;
        countdown->Setup(track,extras,constants,courseData,{params},{slot},startOptions);
        countdown->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*countdown,labels,true));
        const auto initial=countdown->CarAt(0).body;
        unsigned held=0,driving=0;
        for(unsigned tick=0;tick<360;++tick){
            countdown->Step(&pad);
            const auto& body=countdown->CarAt(0).body;
            if(countdown->HoldFrames()){
                ++held;
                for(unsigned k=0;k<3;++k)if(std::abs(int64_t(body.position[k])-initial.position[k])>1)
                    throw std::runtime_error("GT4 player moved during countdown");
            }else ++driving;
        }
        if(!held || driving<150 || countdown->CarAt(0).body.forwardSpeed<5*4096)
            throw std::runtime_error("GT4 countdown did not release into driving");
        std::cout<<"countdown held="<<held<<" driving="<<driving<<" passed\n";
    }
    {
        auto manual=std::make_unique<gt2::sim::RaceSim>();auto manualSlot=slot;manualSlot.transmission=1;
        manual->Setup(track,extras,constants,courseData,{params},{manualSlot},options);
        manual->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*manual,labels,true));
        for(unsigned tick=0;tick<120;++tick)manual->Step(&pad);
        const auto before=manual->CarAt(0).body.gear;
        auto shifted=pad;shifted.shift=1;manual->Step(&shifted);
        for(unsigned tick=0;tick<60;++tick)manual->Step(&pad);
        if(manual->CarAt(0).body.gear<=before)throw std::runtime_error("Manual upshift did not reach GT4 drivetrain");
        auto braking=pad;braking.throttle=0;braking.brake=1;
        const auto speed=manual->CarAt(0).body.forwardSpeed;
        for(unsigned tick=0;tick<120;++tick)manual->Step(&braking);
        if(std::abs(manual->CarAt(0).body.forwardSpeed)>std::abs(speed)/4)
            throw std::runtime_error("GT4 player brakes did not stop the car");
        std::cout<<"manual upshift and player braking passed\n";
    }
    {
        std::array<int,2> turn{};
        for(unsigned direction=0;direction<2;++direction){
            auto steering=std::make_unique<gt2::sim::RaceSim>();
            steering->Setup(track,extras,constants,courseData,{params},{slot},options);
            steering->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*steering,labels,true));
            for(unsigned tick=0;tick<60;++tick)steering->Step(&pad);
            const auto heading=steering->CarAt(0).body.heading;
            auto turning=pad;turning.flags=1;turning.steer=direction?2048:-2048;
            for(unsigned tick=0;tick<24;++tick)steering->Step(&turning);
            const auto& body=steering->CarAt(0).body;
            turn[direction]=((int(body.heading)-heading+2048)&4095)-2048;
            if(std::abs(body.steerAngle)<8 || std::abs(turn[direction])<8)
                throw std::runtime_error("Player steering did not turn the native GT4 body");
        }
        std::cout<<"player steering heading changes="<<turn[0]<<","<<turn[1]<<'\n';
        if(int64_t(turn[0])*turn[1]>=0)throw std::runtime_error("Opposite player steering inputs did not turn opposite ways");
    }
    {
        std::array<gt2::sim::CarBody,2> results;
        for(unsigned mode=0;mode<2;++mode){
            auto rateShell=shell;rateShell.frameRateMode=uint8_t(mode);
            const auto rateConstants=gt2::sim::LoadSimConstants(overlay,exe,{},rateShell,false);
            auto timed=std::make_unique<gt2::sim::RaceSim>();
            timed->Setup(track,extras,rateConstants,courseData,{params},{slot},options);
            timed->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*timed,labels,true));
            for(int tick=0;tick<rateConstants.step.rate*3;++tick)timed->Step(&pad);
            results[mode]=timed->CarAt(0).body;
        }
        const auto speedDifference=std::abs(int64_t(results[0].forwardSpeed)-results[1].forwardSpeed);
        int64_t positionDifference=0;
        for(unsigned k=0;k<3;++k)
            positionDifference=std::max(positionDifference,std::abs(int64_t(results[0].position[k])-results[1].position[k]));
        std::cout<<"30/60 Hz equal-time speed difference="<<speedDifference/4096.f
                 <<" position difference="<<positionDifference/4096.f<<std::endl;
        if(speedDifference>409 || positionDifference>2048)
            throw std::runtime_error("GT4 physics time depends on the host simulation frequency");
    }
    {
        std::array<gt2::sim::CarBody,2> stopped;
        for(unsigned input=0;input<2;++input){
            auto finished=std::make_unique<gt2::sim::RaceSim>();
            finished->Setup(track,extras,constants,courseData,{params},{slot},options);
            finished->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*finished,labels,true));
            for(unsigned tick=0;tick<90;++tick)finished->Step(&pad);
            finished->CarAt(0).body.raceState=7;
            gt2::sim::PadRecord ignored{};
            if(input){ignored.throttle=1;ignored.steer=4096;ignored.brake=1;ignored.shift=1;ignored.reverse=1;}
            for(unsigned tick=0;tick<60;++tick)finished->Step(&ignored);
            stopped[input]=finished->CarAt(0).body;
        }
        for(unsigned k=0;k<3;++k)if(stopped[0].position[k]!=stopped[1].position[k])
            throw std::runtime_error("Finished native car still accepts player controls");
        if(stopped[0].gear!=stopped[1].gear || stopped[0].forwardSpeed!=stopped[1].forwardSpeed)
            throw std::runtime_error("Finished native drivetrain still accepts player controls");
        std::cout<<"finished native player ignores pedals, steering and gear input\n";
    }
    std::vector<gt2::sim::RaceSlot> grid;
    for(bool nativeLeader:{false,true}){
        auto collisionRace=std::make_unique<gt2::sim::RaceSim>();
        auto rear=gt2::sim::SlotFromTrackGrid(track,course,2,0);rear.entryKind=gt2::sim::kEntryPlayer1;rear.controlClass=0;
        auto front=slot;front.entryKind=gt2::sim::kEntryPlayer2;front.controlClass=0;
        collisionRace->Setup(track,extras,constants,courseData,{params,params},{rear,front},options);
        const std::array<std::string,2> identities{labels[0],nativeLeader?labels[0]:""};
        auto bridge=std::make_unique<gt4::host::RaceBridge>(argv[2],"",*collisionRace,identities,true);
        auto& collisionBody=collisionRace->CarAt(0).body;
        collisionBody.contactFlags=1;
        collisionBody.visualPosition[0]+=100*4096;
        auto entries=std::span<gt2::sim::Car>(&collisionRace->CarAt(0),2);
        bridge->AfterMovement(entries,false);
        bridge->AfterContacts(entries,false);
        if(std::abs(collisionBody.visualPosition[0]-collisionBody.position[0])>4)
            throw std::runtime_error("Collision reused stale host shadow pose");
        collisionRace->SetExternalDynamics(std::move(bridge));
        std::array<gt2::sim::PadRecord,2> collisionPads{};collisionPads[0].throttle=1;collisionPads[1].brake=1;
        unsigned contacts=0;int32_t pushed=0;
        for(unsigned tick=0;tick<180;++tick){
            collisionRace->Step(collisionPads.data());
            contacts+=collisionRace->CarAt(0).body.contactFlags!=0;
            pushed=std::max(pushed,std::abs(collisionRace->CarAt(1).body.forwardSpeed));
        }
        std::cout<<"collision leaderGT4="<<nativeLeader<<" contacts="<<contacts<<" pushedSpeed="<<pushed/4096.f<<'\n';
        if(!contacts || pushed<409)throw std::runtime_error("Mixed/native collision did not transfer response");
    }
    std::vector<gt2::sim::CarParams> fleet(16,params);
    std::vector<std::string> fleetLabels(16,"r32_skyline_gtr_v_93");
    const bool varied=argc>5 && std::string(argv[5])=="varied";
    const std::array<const char*,8> variedLabels{"r32_skyline_gtr_v_93","golf_gti_01","supra_rz_97","e_type_coupe_61",
        "r34_skyline_gtr_99","viper_gts_99","rx7_a3_eu_90","acura_nsx_91"};
    for(size_t i=0;i<16;++i){
        const auto nose=gt2::sim::CarNoseOffset(dimensions.bboxFront,dimensions.scaleShift);
        auto entry=gt2::sim::SlotFromTrackGrid(track,course,i,nose);
        entry.controlClass=2;grid.push_back(entry);
        if(i%2)fleetLabels[i].clear();
        else if(varied)fleetLabels[i]=variedLabels[i/2];
    }
    const bool traffic=argc>5 && std::string(argv[5])=="traffic";
    if(traffic){
        fleetLabels={"viper_gts_99","pennzoil_gtr_01","_190e_evo2_dtm_92","","motul_pitwork_z_04","raybrig_nsx_00","",
                     "_206_wrc_exxon_99","raybrig_nsx_00","corvette_z06_race_63","_240rs_gpb_rally_85","clio_sport_v6_00",
                     "gt40_race_69","mobil_nsx_01","xanavi_gtr_01","s800_rsc_68"};
    }
    std::array<std::array<unsigned,16>,16> overlap{};
    auto mixed=std::make_unique<gt2::sim::RaceSim>();mixed->Setup(track,extras,constants,courseData,fleet,grid,options);
    mixed->SetExternalDynamics(std::make_unique<gt4::host::RaceBridge>(argv[2],"",*mixed,fleetLabels,true));
    std::array<gt2::sim::PadRecord,16> pads{};
    const unsigned requestedFrames=argc>4?unsigned(std::stoul(argv[4])):600;
    const unsigned limit=requestedFrames>=7800?requestedFrames*2:requestedFrames;
    unsigned frames=0;
    std::ofstream telemetry;
    if(argc>6)telemetry.open(argv[6]);
    telemetry<<"tick,ms,contacts,slot,height,shadow,road,distance,speed\n";
    double totalMs=0, peakMs=0;
    std::array<int32_t,16> peak{};
    std::array<unsigned,16> wheelChanges{};
    std::array<uint16_t,16> previousRotation{};
    std::array<int,16> minimumTravel{},maximumTravel{};
    minimumTravel.fill(32767);maximumTravel.fill(-32768);
    for(unsigned tick=0;tick<limit;++tick){
        ++frames;
        const auto began=std::chrono::steady_clock::now();
        mixed->Step(pads.data());
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();
        totalMs+=ms;peakMs=std::max(peakMs,ms);
        for(size_t i=0;i<16;++i){
            const auto& body=mixed->CarAt(i).body;
            if(traffic)for(size_t j=0;j<i;++j){
                const auto& other=mixed->CarAt(j).body;
                const double dx=double(body.position[0])-other.position[0];
                const double dy=double(body.position[1])-other.position[1];
                const double dz=double(body.position[2])-other.position[2];
                constexpr double threshold=1.35*4096;
                const bool embedded=dx*dx+dy*dy<threshold*threshold && std::abs(dz)<2*4096;
                overlap[i][j]=embedded?overlap[i][j]+1:0;
                if(overlap[i][j]>=10)throw std::runtime_error("Sustained overlap between slots "+
                    std::to_string(j)+" and "+std::to_string(i)+" at tick "+std::to_string(tick));
            }
            if(telemetry)telemetry<<tick<<','<<ms<<','<<unsigned(body.contactFlags)<<','<<i<<','<<body.position[2]/4096.f<<','
                     <<body.visualPosition[2]/4096.f<<','<<body.wheels[0].surfaceHeightAvg/4096.f<<','
                     <<body.courseDistance/65536.f<<','<<body.forwardSpeed/4096.f<<'\n';
            peak[i]=std::max(peak[i],mixed->CarAt(i).body.forwardSpeed);
            const auto rotation=mixed->Wheels(i)[0].rotation;
            wheelChanges[i]+=rotation!=previousRotation[i];previousRotation[i]=rotation;
            for(const auto& wheel:mixed->Wheels(i)){
                minimumTravel[i]=std::min(minimumTravel[i],int(wheel.verticalOffset));
                maximumTravel[i]=std::max(maximumTravel[i],int(wheel.verticalOffset));
                if(std::abs(int(wheel.verticalOffset))>4096)throw std::runtime_error("Wheel centre escaped suspension range");
            }
        }
        if(requestedFrames>=7800 && tick>=requestedFrames){
            bool finished=true;for(size_t i=0;i<16;++i)finished=finished && mixed->CarAt(i).body.lap>=3;
            if(finished)break;
        }
        if(tick%300==0){const auto& b=mixed->CarAt(0).body;std::cout<<"mixed tick="<<tick<<" speed="<<b.forwardSpeed/4096.f<<" distance="<<b.courseDistance/65536.f<<" lap="<<int(b.lap)<<std::endl;}
    }
    std::cout<<"profile average_ms="<<totalMs/frames<<" peak_ms="<<peakMs<<std::endl;
    for(size_t i=0;i<16;++i){
        const auto& b=mixed->CarAt(i).body;
        std::cout<<"slot="<<i<<" gt4="<<!fleetLabels[i].empty()<<" peak="<<peak[i]/4096.f<<" distance="<<b.courseDistance/65536.f<<" lap="<<int(b.lap)<<'\n';
        if(peak[i]<5*4096)throw std::runtime_error("Mixed-grid AI failed to accelerate");
        if(wheelChanges[i]<frames/4)throw std::runtime_error("Mixed-grid wheel animation stayed frozen");
        if(maximumTravel[i]-minimumTravel[i]<4)throw std::runtime_error("Mixed-grid suspension stayed frozen");
        if(frames>=7800 && b.lap<3)throw std::runtime_error("Mixed-grid car failed to complete two laps");
    }

    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
