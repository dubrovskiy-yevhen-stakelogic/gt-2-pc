#include "../tools/gt2game/native_race.h"
#include "gt2formats/car_params.h"
#include "gt2formats/car_info.h"
#include "gt2formats/model_set.h"
#include "game/sim/disc_data.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include <cstdlib>
#include <iostream>
#include <cstring>
#include <cmath>
#include <memory>
#include <bit>
#include <fstream>
#include "gt2_vehicle_parameters.h"
#include "vehicle_arena.h"
#include "gt2_course_surface.h"

int main(int argc,char** argv){try{
    if(argc<3)throw std::runtime_error("disc, native data, [course]");
#ifdef _WIN32
    _putenv_s("GT2_GT4_NATIVE_DATA",argv[2]);
#else
    setenv("GT2_GT4_NATIVE_DATA",argv[2],1);
#endif
    if(argc==4 && std::string(argv[3])=="handling"){
        gt2::Track flat;flat.chunks.resize(1);auto& chunk=flat.chunks[0];chunk.direction[0]=4096;
        chunk.road.vertices={{-30000,-30000,0},{30000,-30000,0},{30000,30000,0},{-30000,30000,0}};
        gt2::TrackPolygon polygon;polygon.primCode=8;polygon.flags=5<<9;polygon.vertex={0,1,2,3};chunk.road.polygons.push_back(polygon);
        gt2::sim::CourseSurface surface;surface.track=&flat;surface.grids.resize(1);surface.grids[0].cells[0]={0};
        const auto runway=gt4::host::BuildGt2Runway(surface,1000);
        for(bool dirt:{false,true})for(float throttle:{.3f,1.f})for(float steer:{-1.f,1.f}){
            gt4::host::VehicleArena arena(argv[2]);arena.LoadHostCourse(runway,dirt);
            const auto vehicle=arena.Add("corolla_wrc_98");arena.Place(0,0,0,0,0);
            const auto g=arena.Guest();const auto f=[&](uint32_t offset){return std::bit_cast<float>(g.U32(vehicle.car+offset));};
            if(dirt && (g.U32(0x1400060)!=46006 || g.U32(0x1400068)!=46000 || g.U8(vehicle.conductor+0xcbdd)!=2))
                throw std::runtime_error("Corolla dirt setup does not select its original dirt tyres and race kind");
            if(dirt && (g.U8(vehicle.parameters+0x1b8) || g.U8(vehicle.parameters+0x1c2)))
                throw std::runtime_error("Dirt placement left automatic stability/traction aids enabled");
            float angle=0,previous=f(0x674),minimum=1000;unsigned slowFrames=0,maxSlowFrames=0;
            for(unsigned tick=0;tick<900;++tick){
                gt4::host::VehicleArena::Controls input;input.inputMode=3;input.throttle=throttle;input.steer=steer;
                arena.Step(0,input);const float yaw=f(0x674);angle+=std::remainder(yaw-previous,6.2831853f);previous=yaw;
                if(tick>300){
                    const float speed=std::hypot(f(0x640),f(0x644));minimum=std::min(minimum,speed);
                    slowFrames=speed<.5f?slowFrames+1:0;maxSlowFrames=std::max(maxSlowFrames,slowFrames);
                }
                if(f(0x590)>.0001f || f(0x594)>.0001f)throw std::runtime_error("Steering applies unintended brakes");
            }
            std::cout<<"Dirt circle setup="<<dirt<<" throttle="<<throttle<<" steer="<<steer<<" minSpeed="<<minimum<<" finalSpeed="<<f(0x640)<<" turnRadians="<<angle<<" maxSlowFrames="<<maxSlowFrames<<"\n";
            if(dirt && (maxSlowFrames>60 || (throttle<.5f && minimum<1.5f) || std::abs(angle)<6.2831853f))throw std::runtime_error("Corolla stalls or cannot complete a dirt circle");
        }
        return 0;
    }
    if(argc>5){
        gt2::Track flat;flat.chunks.resize(1);auto& c=flat.chunks[0];c.direction[0]=4096;
        c.road.vertices={{-30000,-30000,0},{30000,-30000,0},{30000,30000,0},{-30000,30000,0}};
        gt2::TrackPolygon poly;poly.primCode=8;poly.flags=argc>6?unsigned(std::stoi(argv[6]))<<9:0;poly.vertex={0,1,2,3};c.road.polygons.push_back(poly);
        gt2::sim::CourseSurface surface;surface.track=&flat;surface.grids.resize(1);surface.grids[0].cells[0]={0};
        gt4::host::VehicleArena arena(argv[2]);arena.LoadHostCourse(gt4::host::BuildGt2Runway(surface,1000));
        const auto car=arena.Add("corolla_wrc_98").car;arena.Place(0,0,0,0,0);
        const auto g=arena.Guest();const auto f=[&](uint32_t at){return std::bit_cast<float>(g.U32(car+at));};
        std::ofstream out(argv[4]);
        for(unsigned t=0;t<900;++t){
            gt4::host::VehicleArena::Controls input;input.inputMode=3;input.throttle=argc>7?std::stof(argv[7]):1.f;input.steer=std::stof(argv[5]);
            arena.Step(0,input);
            out<<t<<','<<f(0x640)<<','<<f(0x644)<<','<<f(0x56c)<<','<<f(0x58c)<<','<<f(0x590)<<','<<f(0x594)<<','<<f(0x598)<<','<<g.U16(car+0x5fe)<<','<<unsigned(g.U8(car+0x624))<<','<<f(0x104)<<','<<f(0x108)<<','<<f(0x680);
            for(unsigned w=0;w<4;++w)for(unsigned off:{0u,32u,56u,72u,100u,104u,108u})out<<','<<f(356+236*w+off);
            out<<'\n';
        }
        return 0;
    }
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    gt2::SetGt4ModelSetRoot(argv[1],{});
    const std::string trackName=argc>3?argv[3]:"tahiti_d_new";
    const auto tro=vol.Read("crsobj/"+trackName+".tro");const auto track=gt2::ParseTrack(tro);
    const auto extras=gt2::sim::BuildCourseExtras(track,tro);gt2::sim::NativeCourse course(track,extras);
    const auto overlay=gt2::LoadOverlayImage(disc,0),exe=gt2::LoadExeImage(disc);
    auto courseData=gt2::sim::BuildRaceCourseData(track,extras,gt2::ParseTrackRaceData(tro),overlay,trackName!="seattle");
    gt2::sim::ShellState shell;shell.gameMode=2;
    const auto tables=gt2::CarParamTables::Load(vol);
    gt2game::RaceData data;data.trackName=trackName;data.carIds={"t2cwr","t2cxr","ademn","a28bn","z0909"};
    std::vector<gt2::sim::RaceSlot> slots;
    for(size_t i=0;i<data.carIds.size();++i){
        const auto& id=data.carIds[i];
        auto config=gt2::StockCarConfig(tables,gt2::PackCarId(id));
        data.params.push_back(gt2::BuildCarParams(vol,tables,config));
        const auto dimensions=gt2::BodyDimensionsOf(gt2::ParseCarModel(vol.Read("carobj/"+id+".cdo")));
        auto slot=gt2::sim::SlotFromTrackGrid(track,course,i,gt2::sim::CarNoseOffset(dimensions.bboxFront,dimensions.scaleShift));
        slot.entryKind=i?gt2::sim::kEntryAi:gt2::sim::kEntryPlayer1;slot.controlClass=i?2:0;slots.push_back(slot);
    }
    auto race=std::make_unique<gt2::sim::RaceSim>();gt2::sim::RaceShellOptions options;options.countdown=false;
    if(trackName=="seattle" && argc==4){
        const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
        auto gridOptions=options;
        gridOptions.countdown=true;
        race->Setup(track,extras,constants,courseData,data.params,slots,gridOptions);
        gt2game::AttachNativeRace(*race,disc,vol,data,gt2::sim::SimulationMode::Gt4);
        const auto start=race->Pose(0);
        std::vector<gt2::sim::PadRecord> launch(slots.size());
        launch[0].flags=7;
        int idle=0,peak=0;
        while(race->HoldFrames()>2){
            launch[0].throttle=race->HoldFrames()<=100?4096:0;
            race->Step(launch.data());
            const auto& body=race->CarAt(0).body;
            if(race->HoldFrames()>100)idle=body.engineRpm;
            else peak=std::max(peak,int(body.engineRpm));
            const auto pos=race->Pose(0).worldPosition;
            if(pos[0]!=start.worldPosition[0] || pos[2]!=start.worldPosition[2])
                throw std::runtime_error("Grid moved before green");
        }
        std::cout<<"Countdown idle "<<idle<<" peak "<<peak<<std::endl;
        if(!race->UsesExternalDynamics(0) || idle<300 || peak<idle+1000)
            throw std::runtime_error("Native countdown did not rev under throttle");
        for(int i=0;i<45;++i)race->Step(launch.data());
        if(race->CarAt(0).body.forwardSpeed<4096)throw std::runtime_error("Native car failed to launch");
    }
    if(argc==5 && std::string(argv[4])=="circle"){
        gt2::gt4ModelSetEnabled=true;data.params.resize(1);slots.resize(1);data.carIds.resize(1);
        for(auto mode:{gt2::sim::SimulationMode::Gt2,gt2::sim::SimulationMode::Gt4}){
            const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
            race->Setup(track,extras,constants,courseData,data.params,slots,options);
            gt2game::AttachNativeRace(*race,disc,vol,data,mode);
            for(unsigned t=0;t<600;++t){gt2::sim::PadRecord p{};p.flags=7;p.throttle=1229;p.steer=4096;race->Step(&p);const auto& b=race->CarAt(0).body;
                std::cout<<"circle,"<<int(mode)<<','<<t<<','<<b.forwardSpeed/4096.f<<','<<b.throttle<<','<<b.brake<<','<<b.engineRpm<<','<<b.steerAngle<<','<<int(b.contactFlags)<<','<<b.position[0]/4096.f<<','<<b.position[1]/4096.f<<','<<b.heading<<'\n';}
        }return 0;
    }
    for(unsigned rate=0;rate<2;++rate)for(bool replacement:{false,true}){
        gt2::gt4ModelSetEnabled=replacement;shell.frameRateMode=uint8_t(rate);
        const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
        race->Setup(track,extras,constants,courseData,data.params,slots,options);
        if(rate==0 && !replacement){
            gt4::host::VehicleArena arena(argv[2]);
            arena.LoadHostCourse(gt4::host::BuildGt2Runway(course.Surface(),extras.courseLength/65536.f));
            for(size_t slot=0;slot<4;++slot){
                const auto& p=data.params[slot];const auto& body=race->CarAt(slot).body;
                const auto& v=arena.Add("r32_skyline_gtr_v_93",false,[&](uint8_t* out){gt4::host::BuildGt2VehicleParameters(out,p,body);});
                const auto g=arena.Guest();
                const auto f=[&](uint32_t offset){return std::bit_cast<float>(g.U32(v.parameters+0x600+offset));};
                if(g.U16(v.parameters+0x20)!=p.weightKg || g.U8(v.parameters+0x128)!=p.driveType)
                    throw std::runtime_error("Converted mass or drivetrain differs from host car");
                if(std::abs(f(0x240)-p.engineInertia*.01f)>.0001f || std::abs(f(0x278)-body.gearRatio[1]/4096.f)>.01f)
                    throw std::runtime_error("Converted inertia or first gear uses wrong units");
                for(unsigned axle=0;axle<2;++axle)
                    if(std::abs(f(0x2c4+4*axle)-body.wheelRadius[axle]/4096.f)>.006f)
                        throw std::runtime_error("Converted tyre radius differs from host wheel");
            }
        }
        for(auto mode:{gt2::sim::SimulationMode::Gt4,gt2::sim::SimulationMode::Hybrid,gt2::sim::SimulationMode::Gt2,gt2::sim::SimulationMode::Hybrid}){
            std::vector<gt2::sim::CarBody> before;
            for(size_t i=0;i<slots.size();++i)before.push_back(race->CarAt(i).body);
            gt2game::AttachNativeRace(*race,disc,vol,data,mode,true);
            for(size_t i=0;i<slots.size();++i){
                const bool expected=mode==gt2::sim::SimulationMode::Gt4 || (mode==gt2::sim::SimulationMode::Hybrid && (replacement || i==4));
                if(race->UsesExternalDynamics(i)!=expected)throw std::runtime_error("Wrong solver assignment for "+data.carIds[i]);
                if(std::memcmp(&before[i],&race->CarAt(i).body,sizeof before[i]))throw std::runtime_error("Switch changed host state");
            }
            gt2::sim::PadRecord pad{};pad.throttle=1;
            float peak=0;
            for(unsigned tick=0;tick<unsigned(constants.step.rate)*3;++tick){
                race->Step(&pad);const auto& b=race->CarAt(0).body;peak=std::max(peak,b.forwardSpeed/4096.f);
                if(std::abs(b.forwardSpeed)>4096*150 || std::abs(b.position[2]-before[0].position[2])>4096*30)
                    throw std::runtime_error("Unstable native motion");
            }
            if(peak<1 || (mode==gt2::sim::SimulationMode::Gt4 && peak<10))throw std::runtime_error("Player did not accelerate");
            std::cout<<trackName<<" "<<constants.step.rate<<" Hz replacements="<<replacement<<" "<<gt2::sim::SimulationModeLabel(mode)<<" peak="<<peak<<" rpm="<<race->CarAt(0).body.engineRpm<<" gear="<<int(race->CarAt(0).body.gear)<<"\n";
        }
    }
    data.carIds={"t2cxr","t2cxr"};data.params.resize(2);data.params[0]=data.params[1];
    slots.resize(2);slots[1].entryKind=gt2::sim::kEntryGhost;slots[1].controlClass=0;
    shell.gameMode=6;gt2::gt4ModelSetEnabled=true;
    for(unsigned rate=0;rate<2;++rate){
        shell.frameRateMode=uint8_t(rate);
        const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
        race->Setup(track,extras,constants,courseData,data.params,slots,options);
        if(!race->HasGhost())throw std::runtime_error("Rally fixture has no ghost session");
        const auto reference=race->Ghost().reference;
        gt2game::AttachNativeRace(*race,disc,vol,data,gt2::sim::SimulationMode::Hybrid);
        if(!race->UsesExternalDynamics(0) || race->UsesExternalDynamics(1) || race->Ghost().legacyCompatible)
            throw std::runtime_error("Rally player/ghost ownership is incorrect");
        const auto ring=race->Ghost().ring;
        gt2::sim::PadRecord pads[2]{};pads[0].throttle=1;
        int peakLoad=0,peakExhaust=0;
        for(unsigned tick=0;tick<unsigned(constants.step.rate)*3;++tick){
            race->Step(pads);const auto& b=race->CarAt(0).body;
            peakLoad=std::max(peakLoad,int(b.engineLoad));peakExhaust=std::max(peakExhaust,int(b.engineVisual1));
        }
        if(race->CarAt(0).body.forwardSpeed<10*4096)throw std::runtime_error("Native Rally player did not accelerate");
        // GT2's engine/exhaust sound volume follows the load of the discarded GT2 drivetrain step.
        if(peakLoad<0x800 || peakExhaust<96)throw std::runtime_error("Native player engine sound load stayed idle");
        gt2::sim::GhostLapLine(race->Shell().Context(),race->CarAt(0).body,9000,0,0,0,true);
        race->EndGhostRace();
        gt2game::AttachNativeRace(*race,disc,vol,data,gt2::sim::SimulationMode::Gt2,true);
        for(unsigned tick=0;tick<30;++tick)race->Step(pads);
        race->EndGhostRace();
        if(race->Ghost().legacyCompatible || race->Ghost().ring!=ring || race->Ghost().reference!=reference)
            throw std::runtime_error("Native Rally polluted the legacy ghost recording");
        race->Setup(track,extras,constants,courseData,data.params,slots,options);
        if(!race->Ghost().legacyCompatible)throw std::runtime_error("Fresh GT2 race did not restore legacy recording");
        const auto freshRing=race->Ghost().ring;
        for(unsigned tick=0;tick<30;++tick)race->Step(pads);
        if(race->Ghost().ring==freshRing)throw std::runtime_error("Fresh GT2 session no longer records input");
        std::cout<<trackName<<" Rally session "<<constants.step.rate<<" Hz: native player, no invalid legacy replay\n";
    }
    std::ofstream telemetry;
    if(argc>4)telemetry.open(argv[4]);
    int cameraError=0,steerJump=0;
    for(unsigned rate=0;rate<2;++rate)for(unsigned input=0;input<3;++input){
        shell.frameRateMode=uint8_t(rate);
        const auto constants=gt2::sim::LoadSimConstants(overlay,exe,{},shell,false);
        race->Setup(track,extras,constants,courseData,data.params,slots,options);
        gt2game::AttachNativeRace(*race,disc,vol,data,gt2::sim::SimulationMode::Hybrid);
        int previousSteer=0,peakSteer=0;
        for(unsigned tick=0;tick<unsigned(constants.step.rate)*5;++tick){
            gt2::sim::PadRecord pads[2]{};
            pads[0].flags=input==0?6:input==1?7:7|gt2::sim::kWheelPad;
            pads[0].throttle=4096;
            const unsigned turnTick=unsigned(constants.step.rate)*3;
            pads[0].steer=tick>=turnTick && tick<turnTick+unsigned(constants.step.rate)/2?1024:0;
            race->Step(pads);const auto& b=race->CarAt(0).body;
            const auto wrap=[](int v){return ((v+2048)&4095)-2048;};
            const int error=std::abs(wrap(int(b.pitch)-b.viewPitchOffset-b.viewPitch));
            cameraError=std::max(cameraError,error);
            if(input!=2 && tick==turnTick)steerJump=std::max(steerJump,std::abs(int(b.steerAngle)-previousSteer));
            peakSteer=std::max(peakSteer,std::abs(int(b.steerAngle)));
            previousSteer=b.steerAngle;
            if(telemetry)telemetry<<constants.step.rate<<','<<input<<','<<tick<<','<<b.pitch<<','<<b.viewPitch<<','<<b.viewPitchOffset<<','<<error<<','<<b.steerAngle<<','<<b.forwardSpeed/4096.f<<'\n';
        }
        if(peakSteer<5)throw std::runtime_error("Rally steering input was lost");
        if(input==2 && peakSteer<100)throw std::runtime_error("Direct wheel steering was incorrectly limited as a gamepad");
        std::cout<<"Rally handling "<<constants.step.rate<<" Hz input="<<input<<" peak steer="<<peakSteer<<"\n";
    }
    std::cout<<"Rally camera mismatch="<<cameraError<<" pad first-step angle="<<steerJump<<"\n";
    if(cameraError>1)throw std::runtime_error("Camera follows discarded suspension pose");
    if(steerJump>40)throw std::runtime_error("Gamepad bypasses native steering response");
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
