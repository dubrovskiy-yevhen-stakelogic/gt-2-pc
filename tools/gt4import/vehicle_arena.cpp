#include "vehicle_arena.h"
#include "vehicle_awareness.h"
#include <bit>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include "gt4audio/core_image.h"
#include "game/menu/garage_car.h"
#include "game/physics/carparams_init.h"
#include "game/physics/carsetup.h"
#include "game/race/race_setup.h"
#include "game/race/car_setup_host.h"
#include "game/race/dynamics.h"
#include "game/course/runway.h"
#include "game/physics/ai_line_build.h"
#include "game/physics/ai_driver.h"
#include "game/race/race_vf27.h"
#include "game/physics/solver.h"
#include "game/physics/player_input.h"
#include "game/physics/car_input.h"
#include "game/physics/tyre_state.h"
#include "game/physics/step_misc.h"
#include "game/physics/steering.h"
#include "game/physics/throttle_limits.h"
#include "game/physics/drivetrain_step.h"
#include "game/physics/dynamics_step.h"
#include "game/physics/active_aero.h"
#include "game/physics/wheel_probe.h"
#include "game/physics/wheel_contact.h"
#include "game/physics/car_update.h"
#include "game/physics/collision_solver.h"
#include "game/physics/race_gaps.h"

namespace gt4::host {
namespace {
constexpr uint32_t ParamBase=0x1000000,CarBase=0x1100000,CondBase=0x1200000;
constexpr uint32_t Garage=0x1400000,Organization=0x1401000,Shell=0x1402000,Course=0x1500000,Pack=0x1501000,Frame=0x1510000,Surface=0x1600000,Environment=0x1502000,AiBlock=0x1520000,LineSet=0x1501800;
static_assert(ParamBase+VehicleArena::Capacity*0x4000<=CarBase);
static_assert(CarBase+VehicleArena::Capacity*0x2000<=CondBase);
static_assert(CondBase+VehicleArena::Capacity*0x11000<=Garage);
constexpr uint32_t EntryBase=0x1410000,EntryStride=0x3500,EntryList=0x1403000,EntryTable=0x1403100;
static_assert(EntryBase+VehicleArena::Capacity*EntryStride<Course);
using game::physics::GuestRam;
void AddIfSet(const GuestRam& g,uint32_t a,uint32_t delta){const auto v=g.U32(a);if(v)g.SetU32(a,v+delta);}
// Original 003e5818, extracted from game/boot/course_boot.cpp. No loader/UI dependencies.
void RelocateRunway(const GuestRam& g, uint32_t rnw) {
    const uint32_t delta = rnw - g.U32(rnw + 4);
    if (!delta) return;
    g.SetU32(rnw + 4, rnw);
    // +0x58..+0x84 (12 pointers), +0x8c wall index list, +0x90 pit boxes, +0x9c event layouts
    for (uint32_t off = 88; off <= 132; off += 4) AddIfSet(g, rnw + off, delta);
    AddIfSet(g, rnw + 140, delta);
    AddIfSet(g, rnw + 144, delta);
    AddIfSet(g, rnw + 156, delta);
    // 0x003e6ce0 per split list {count, ptr}
    for (uint32_t k = 0; k < g.U16(rnw + 56); ++k) AddIfSet(g, g.U32(rnw + 88) + 8 * k + 4, delta);
    // 0x003e6cc0 per kd leaf cell (16 bytes, pointer at +8)
    for (uint32_t k = 0; k < g.U16(rnw + 74); ++k) AddIfSet(g, g.U32(rnw + 124) + 16 * k + 8, delta);
    // 0x003e6d00 per event layout (32 bytes)
    for (uint32_t k = 0; k < g.U16(rnw + 84); ++k) {
        const uint32_t e = g.U32(rnw + 156) + 32 * k;
        AddIfSet(g, e + 20, delta);
        AddIfSet(g, e + 24, delta);
        AddIfSet(g, e + 28, delta);
        AddIfSet(g, e + 16, delta);
        // the original reloads the list pointer +20 inside its loop and relocates the first entry's +4 `count` times
        for (uint32_t n = 0; n < g.U16(e + 8); ++n) AddIfSet(g, g.U32(e + 20) + 4, delta);
    }
}

std::vector<uint8_t> Read(const std::filesystem::path& path,size_t limit=64u<<20){
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)throw std::runtime_error("Cannot read "+path.string());
    const auto size=in.tellg();if(size<0 || uint64_t(size)>limit)throw std::runtime_error("Invalid file size");
    std::vector<uint8_t> bytes(static_cast<size_t>(size));in.seekg(0);
    if(!bytes.empty() && !in.read(reinterpret_cast<char*>(bytes.data()),size))throw std::runtime_error("Truncated data");
    return bytes;
}
}
VehicleArena::VehicleArena(const std::filesystem::path& nativeData):root_(nativeData),ram_(32u<<20){
    audio::CoreImage core;std::string error;const auto bytes=Read(root_/"CORE.GT4");
    // Require the owned supported container, never an unverified RAM snapshot.
    if(audio::Sha1Hex(bytes)!="30031137ce494323816bb707b90d3ec0d07937d2" || !core.LoadBytes(bytes,&error))
        throw std::runtime_error("Unsupported GT4 constant image: "+error);
    for(const auto& segment:core.segments()){
        const uint32_t address=segment.address&0x1ffffff;
        if(uint64_t(address)+segment.bytes.size()>ParamBase)throw std::runtime_error("CORE overlaps host vehicle arena");
        std::memcpy(ram_.data()+address,segment.bytes.data(),segment.bytes.size());
    }
    const auto spec=root_/"vol/specdb/GT4_US2560";
    if(!db_.Load(spec.string(),"american",&error))throw std::runtime_error(error);
    std::map<uint32_t,std::string> labels;
    if(!specdb::LoadLabels(Read(spec/"GENERIC_CAR.idi"),&labels,&error))throw std::runtime_error(error);
    for(const auto& [key,label]:labels)labels_.emplace(label,key);
    for(unsigned axle=0;axle<2;++axle){
        std::map<uint32_t,std::string> tyreLabels;
        if(!specdb::LoadLabels(Read(spec/(axle==0?"FRONTTIRE.idi":"REARTIRE.idi")),&tyreLabels,&error))throw std::runtime_error(error);
        for(const auto& [key,label]:tyreLabels)tyreLabels_[axle].emplace(label,key);
    }
    const auto g=Guest();
    g.SetU32(Organization+96,EntryList);g.SetU32(EntryList+8,EntryTable);g.SetU32(Organization+128,Course);
    g.SetU32(Organization+132,Shell);g.SetU32(Shell+100,0x67bad8);
    game::carparams::RaceSettings({ram_.data()},0);
    game::setup::SetupGripTables(g);game::setup::SetupSteerTable(g,0x620b00,0x620af0,4,2);
    game::setup::SetupTyreTypes(g);game::setup::SetupSlipTables(g);game::setup::SetupBrakeConstants(g);
    game::setup::SetupPitTables(g);
    vehicles_.reserve(Capacity);
}
void VehicleArena::LoadCourse(const std::string& name){
    if(courseLoaded_ || !vehicles_.empty())throw std::runtime_error("Create a fresh arena to change course");
    if(name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)
        throw std::runtime_error("Invalid course name");
    const auto bytes=Read(root_/"surfaces"/(name+".rnw4"),ram_.size()-Surface);
    game::course::Runway runway;
    if(!runway.Attach(bytes.data(),bytes.size()) || runway.U32(4)!=0 || runway.U32(8)>bytes.size())
        throw std::runtime_error("Invalid original runway");
    std::memcpy(ram_.data()+Surface,bytes.data(),bytes.size());
    const auto g=Guest();g.SetU32(Course+176,0xffffffffu);g.SetU32(Course+4,Pack);g.SetU32(Pack+220,Surface);
    RelocateRunway(g,Surface);
    const auto environment=Read(root_/"environments"/(name+".env0"),Frame-Environment);
    if(environment.size()<2048 || std::memcmp(environment.data(),"Env0",4))throw std::runtime_error("Invalid course environment");
    std::memcpy(g.At(Environment),environment.data(),environment.size());g.SetU32(Pack+128,Environment);
    const auto ai=Read(root_/"vol/crs"/(name+".ad"),Surface-AiBlock);
    if(ai.size()<32)throw std::runtime_error("Invalid AI data");
    std::memcpy(g.At(AiBlock),ai.data(),ai.size());
    for(uint32_t i=1;i<=5;++i){
        const auto offset=g.U32(AiBlock+4*i);
        if(offset>=ai.size() || ai.size()-offset<(i==1?32u:128u))throw std::runtime_error("AI section outside data");
        g.SetU32(Course+152+4*i,AiBlock+offset);
    }
    if(!game::physics::AiLineBuild(g,LineSet,Course))throw std::runtime_error("Native AI line construction refused");
    courseLoaded_=true;
}
void VehicleArena::LoadHostCourse(std::span<const uint8_t> bytes,bool dirt){
    dirtCourse_=dirt;
    if(courseLoaded_ || !vehicles_.empty())throw std::runtime_error("Create a fresh arena to change course");
    game::course::Runway runway;
    if(bytes.size()>ram_.size()-Surface || !runway.Attach(bytes.data(),bytes.size()) || runway.U32(4)!=0 || runway.U32(8)!=bytes.size())
        throw std::runtime_error("Invalid host runway");
    std::memcpy(ram_.data()+Surface,bytes.data(),bytes.size());
    const auto g=Guest();g.SetU32(Course+176,0xffffffffu);g.SetU32(Course+4,Pack);g.SetU32(Pack+220,Surface);
    RelocateRunway(g,Surface);
    // Surface-effect defaults are filled from CORE by SetupSurfaceTables. No GT4
    // track geometry, AI line or environment is needed for a host-controlled car.
    g.SetU32(Pack+128,Environment);
    courseLoaded_=true;requiresHostDriver_=true;hostDistances_=true;
}
bool VehicleArena::BuildHostLines(const HostLines& lines){
    if(!requiresHostDriver_ || !vehicles_.empty())throw std::logic_error("Build lines before placing cars");
    const auto& main=lines[6];
    if(main.size()<2)return false;
    for(size_t i=1;i<main.size();++i)if(main[i].distance<=main[i-1].distance)return false;
    for(const auto& line:lines)if(line.size()>254)return false;
    constexpr uint32_t table=AiBlock+32;
    static_assert(64+7*255*64<=Surface-AiBlock);
    const auto g=Guest();
    g.SetU32(Course+156,AiBlock);
    g.SetU32(AiBlock,0x4e4c4441u);
    g.SetU32(AiBlock+4,AiBlock);
    g.SetU32(AiBlock+20,8);
    g.SetU32(AiBlock+24,table);
    uint32_t cursor=AiBlock+64;
    for(size_t lane=0;lane<lines.size();++lane){
        const auto& line=lines[lane];
        if(line.size()<2)continue;
        g.SetU32(table+4*uint32_t(lane),cursor);
        g.SetU32(cursor,uint32_t(line.size()));
        cursor+=64;
        for(const auto& s:line){
            const auto put=[&](unsigned offset,float value){g.SetU32(cursor+offset,std::bit_cast<uint32_t>(value));};
            g.SetU8(cursor,uint8_t(s.type && lane!=5 ? (s.radius>0?1:2) : s.type));
            put(4,s.x);
            put(8,s.y);
            put(12,s.height);
            g.SetU8(cursor+18,s.surface);
            g.SetU8(cursor+19,s.attribute);
            put(20,s.distance);
            put(28,s.bank);
            put(32,s.gradient);
            put(24,s.radius);
            put(36,s.heading);
            cursor+=64;
        }
    }
    requiresHostDriver_=!game::physics::AiLineBuild(g,LineSet,Course,true);
    return !requiresHostDriver_;
}
const VehicleArena::Vehicle& VehicleArena::Add(const std::string& label,bool ai,const std::function<void(uint8_t*)>& parameters){
    if(requiresHostDriver_ && ai)throw std::runtime_error("Host courses require host driver controls");
    if(vehicles_.size()>=Capacity)throw std::runtime_error("Native vehicle capacity exceeded");
    const auto it=labels_.find(label);if(it==labels_.end())throw std::runtime_error("Unknown native car: "+label);
    const auto slot=uint32_t(vehicles_.size());
    Vehicle vehicle{CondBase+slot*0x11000+0x6698,ParamBase+slot*0x4000,CondBase+slot*0x11000,label,ai};
    const auto g=Guest();const game::carparams::Guest cp{ram_.data()};
    game::setup::CarEntryInit(g,vehicle.car,vehicle.conductor,Organization,vehicle.parameters+0x600);
    game::menu::GarageCarConstruct(cp,Garage);
    if(!game::menu::GarageCarFromKey(cp,Garage,it->second,Garage,db_))throw std::runtime_error("Cannot build native car: "+label);
    if(dirtCourse_){
        // RaceGTmode::vf92 selects tyre category 11 on dirt courses.
        for(unsigned axle=0;axle<2;++axle){
            const std::string prefix=(axle==0?"ft_":"rt_")+label+"_";
            for(auto tyre=tyreLabels_[axle].lower_bound(prefix);tyre!=tyreLabels_[axle].end() && tyre->first.starts_with(prefix);++tyre){
                std::array<uint8_t,65536> row{};
                const uint64_t key=(uint64_t(25+axle)<<32)|tyre->second;
                if(db_.Fetch(key,row.data())>(axle==0?58u:56u) && row[axle==0?58:56]==11){
                    g.SetU32(Garage+0x60+8*axle,tyre->second);g.SetU32(Garage+0x64+8*axle,25+axle);break;
                }
            }
        }
    }
    game::carparams::BuildFrame frame;
    game::carparams::SetupCar(cp,vehicle.parameters,g.At(Garage),db_,frame,0);
    if(parameters){parameters(g.At(vehicle.parameters));game::carparams::PhysInit(cp,vehicle.parameters+0x600,vehicle.parameters,0,0,0x6203c8,0);}
    if(ai)game::carparams::PhysInit(cp,vehicle.parameters+0x600,vehicle.parameters,2,0,0x6203c8,0);
    g.SetU8(vehicle.car+0x56a,ai?2:0);
    g.SetU8(vehicle.car+0x5b3,1);
    g.SetU32(vehicle.conductor,Organization);
    g.SetU32(vehicle.conductor+0x10140,0x679ce8); // original single-player virtual table
    g.SetU32(vehicle.conductor+0xcbd8,Course);
    g.SetU8(vehicle.conductor+0xcbdd,dirtCourse_?2:0);
    g.SetU32(vehicle.car+8,Course);
    const auto input=CarBase+slot*0x2000;
    g.SetU32(vehicle.car+12,input);g.SetU32(input+208,0x686618);g.SetU32(input+460,1);
    g.SetU32(vehicle.conductor+0xf8a0,1);
    std::memcpy(g.At(vehicle.conductor+0xf818),g.At(0x6203c8),0x70);
    const auto entry=EntryBase+slot*EntryStride;
    g.SetU32(entry+0x343c,input);g.SetU32(entry+0x3450,1);g.SetU32(entry+0x3454,1);
    std::memcpy(g.At(vehicle.conductor+0xda50),g.At(LineSet),16);
    game::setup::SetupSurfaceTables(g,vehicle.conductor);
    game::setup::SetupChassisTables(g,vehicle.conductor);
    game::setup::SetupGearAssist(g,vehicle.conductor);
    game::setup::SetupRaceClocks(g,vehicle.conductor);
    game::setup::SetupSoundTables(g);
    game::setup::AiTuneInit(g);
    g.SetU32(vehicle.conductor+0x10024,vehicle.conductor+0xfb2c);
    game::setup::AiDriveParams(g,vehicle.car+20,g.U8(vehicle.parameters+0x631),0);
    game::setup::AiMassParams(g,vehicle.car+20,vehicle.parameters+0x600);
    g.SetU32(vehicle.car+0x548,0x3f800000);
    game::DynSetTimeScale(g.At(vehicle.car));
    game::carparams::RaceCarReset(cp,vehicle.car);
    vehicles_.push_back(std::move(vehicle));
    return vehicles_.back();
}
void VehicleArena::Place(size_t slot,float x,float height,float z,float yaw,int rollingKmh){
    if(!courseLoaded_ || slot>=vehicles_.size())throw std::runtime_error("Course and vehicle required before placement");
    const auto g=Guest();const auto car=vehicles_[slot].car;
    const uint32_t pose[]={std::bit_cast<uint32_t>(x),std::bit_cast<uint32_t>(-z),std::bit_cast<uint32_t>(height),std::bit_cast<uint32_t>(yaw)};
    game::setup::NativeRaceHost host(g);
    const auto& vehicle=vehicles_[slot];
    g.SetU32(EntryTable,EntryBase+uint32_t(slot)*EntryStride);
    game::carparams::RaceCarArgs args;
    args.dyn=car;args.cprm=vehicle.parameters;args.a2=0xffffffffu;
    args.mode=vehicle.ai?2:0;args.sp=Frame+0x800;
    std::memcpy(args.pose,pose,sizeof pose);
    std::memset(g.At(args.sp),0,24);
    if(rollingKmh>0)g.SetU32(args.sp+8,uint32_t(rollingKmh));
    std::string why;
    if(!game::setup::NativeCarSetupAccepts(g,args,&why))throw std::runtime_error("Native setup refused: "+why);
    game::carparams::RaceCarSetup({ram_.data()},args,host);
    if(!host.error.empty())throw std::runtime_error("Native placement refused: "+host.error);
    game::carparams::RaceCarHistoryReset({ram_.data()},car);
    game::physics::SolverGatherCars(g.At(vehicles_[slot].conductor));
    game::setup::SolverInit(g,vehicles_[slot].conductor+0xda6c,vehicles_[slot].conductor,Course);
    if(!game::setup::AiResetAccepts(g,car+20,7))throw std::runtime_error("Native AI reset refused");
    game::setup::AiReset(g,car+20,7);
    game::setup::AiStartFlag(g,car,0);
}
size_t VehicleArena::OriginalGridSize(){
    if(!courseLoaded_)throw std::runtime_error("Course required");
    return Guest().U16(Surface+0x3a);
}
void VehicleArena::PlaceAtOriginalGrid(size_t slot,size_t gridSlot){
    if(gridSlot>=OriginalGridSize())throw std::runtime_error("Original grid slot out of range");
    const auto g=Guest();const auto record=g.U32(Surface+0x5c)+16*uint32_t(gridSlot);
    const auto f=[&](uint32_t p){return std::bit_cast<float>(g.U32(p));};
    Place(slot,f(record),f(record+4),f(record+8),f(record+12)+3.14159265358979323846f);
}

void VehicleArena::UpdateAwareness(){
    if(!healthy_)throw std::runtime_error("Native world is not ready");
    healthy_=false;
    std::vector<uint32_t> addresses;
    for(const auto& v:vehicles_)addresses.push_back(v.car);
    UpdateVehicleAwareness(Guest(),addresses);
    healthy_=true;
}
void VehicleArena::Step(size_t slot,const Controls& controls){
    const auto [steer,throttle,brake,handbrake,shift,reverse,manual,autopilot,inputMode]=controls;
    if(!healthy_ || !courseLoaded_ || slot>=vehicles_.size())throw std::runtime_error("Native world is not ready");
    if(!std::isfinite(steer) || !std::isfinite(throttle) || !std::isfinite(brake) || !std::isfinite(handbrake))throw std::runtime_error("Nonfinite input");
    healthy_=false; // Any refusal invalidates this world; never continue partially applied physics.
    auto g=Guest();const auto car=vehicles_[slot].car,cond=vehicles_[slot].conductor;
    g.carContext=this;g.carLookup=[](const void* context,uint32_t,uint32_t index){
        const auto& arena=*static_cast<const VehicleArena*>(context);
        if(index>=arena.vehicles_.size())throw std::runtime_error("GT4 AI target outside host race");
        return arena.vehicles_[index].car;
    };
    const game::GuestBytes mem{&g,[](const void* context,uint32_t address,uint32_t size)->uint8_t*{
        const auto& ram=*static_cast<const game::physics::GuestRam*>(context);
        if((address>>28)==7)return uint64_t(address&0x3fff)+size<=0x4000?ram.At(address):nullptr;
        return uint64_t(address&0x1fffffff)+size<=0x2000000?ram.At(address):nullptr;
    }};
    using namespace game;using namespace game::physics;
    PhysStepSnapshot(g,car);
    if(!PhysTyreStep(mem,car))throw std::runtime_error("Native tyre step refused");
    constexpr uint32_t input=Frame+0x200;
    // Bit 0 marks a proportional steering value; GT4 sets it for both the stick
    // (mode 2) and the pressure D-pad (mode 3), whose full press is +-4096.
    std::memset(g.At(input),0,32);g.SetU8(input,0x1f);g.SetU8(input+1,inputMode);g.SetU8(input+3,inputMode);
    g.SetU16(input+4,uint16_t(int16_t(std::lround(std::clamp(steer,-1.f,1.f)*4096.f))));
    g.SetU16(input+8,uint16_t(std::lround(std::clamp(throttle,0.f,1.f)*4096.f)));
    g.SetU16(input+10,uint16_t(std::lround(std::clamp(brake,0.f,1.f)*4096.f)));
    g.SetU16(input+12,reverse?4096:0);g.SetU8(input+2,uint8_t(std::clamp(int(shift),-1,1)));
    g.SetU16(input+14,uint16_t(std::lround(std::clamp(handbrake,0.f,1.f)*4096.f)));
    const bool ai=vehicles_[slot].ai || autopilot;
    if(requiresHostDriver_ && ai)throw std::runtime_error("Native AI has no line for this host course");
    g.SetU8(car+0x546,ai?0:manual?1:0);
    if(!game::physics::PhysSpecType1Absent(g,car))throw std::runtime_error("Native vehicle layout is not supported by the original port");
    if(ai){
        auto aiGuest=g;aiGuest.carContext=this;
        aiGuest.carLookup=[](const void* context,uint32_t,uint32_t index){
            const auto& arena=*static_cast<const VehicleArena*>(context);
            if(index>=arena.vehicles_.size())throw std::runtime_error("GT4 AI target outside host race");
            return arena.vehicles_[index].car;
        };
        g.SetU32(cond+0xf8a0,uint32_t(vehicles_.size()));
        g.SetU8(input+1,2);AiTakeUnsupported();AiCarControl(aiGuest,car,input);AiApplyOutputs(aiGuest,car+20);
        g.SetU32(cond+0xf8a0,1);
        if(AiTakeUnsupported())throw std::runtime_error("Native AI refused car state");
    }else{CarPadButtons(g,car+260,input);AiDrive(g,car+20);CarPlayerInput(g,car,input);AiGearHint(g,car+20);}
    CarGroundPoint(g,car);
    PhysSteering(mem,car);PhysWheelSlips(g,car);
    if(!PhysThrottleLimits(g,car))throw std::runtime_error("Native driver aids refused");
    if(!PhysDrivetrainStep(mem,car))throw std::runtime_error("Native drivetrain refused");
    PhysWheelHeat(g,car);PhysClearCounter1544(g,car);
    SolverGatherCars(g.At(cond));SolverTakeUnsupported();
    SolverStepSingle(g,cond+0xda6c,0);RacePoseSync(g,cond);
    if(SolverTakeUnsupported())throw std::runtime_error("Native wall solver refused");
    PhysActiveAero(g,car);PhysWheelProbeSetup(g,car);PhysWheelProbeDrops(g,car);
    if(!PhysWheelContacts(mem,car))throw std::runtime_error("Native wheel contact refused");
    if(!PhysCarUpdate(mem,car,random_)){
        std::ostringstream why;const auto spec=g.U32(car+16);const auto table=0x620478+84*g.U8(spec+0x30);
        why<<"Native car update refused slot="<<slot<<" missing="<<mem.missing()<<" wheels="<<unsigned(g.U8(table+1))
           <<" axles="<<unsigned(g.U8(table+2))<<" inputTarget="<<std::hex<<g.U32(g.U32(g.U32(car+12)+208)+36)<<std::dec;
        for(unsigned i=0;i<g.U8(table+1);++i)why<<" wheel"<<i<<" speed="<<std::bit_cast<float>(g.U32(car+356+236*i+32));
        throw std::runtime_error(why.str());
    }
    PhysTyreTemp(g,car);PhysTyreWobble(g,car);
    if(mem.missing())throw std::runtime_error("Native vehicle accessed missing memory");
    for(uint32_t at: {0x104u,0x108u,0x10cu,0x640u,0x648u,0x64cu,0x650u})
        if(!std::isfinite(std::bit_cast<float>(g.U32(car+at))))throw std::runtime_error("Nonfinite native vehicle state");
    if(!hostDistances_){
        uint32_t point[4]={g.U32(car+0x104),g.U32(car+0x10c),g.U32(car+0x108)^0x80000000u,g.U32(car+0x5ac)};
        g.SetU32(car+0x5a8,CoursePointDistance(g,Course,point));g.SetU32(car+0x5ac,point[3]);
    }
    g.SetU32(cond+0xf898,g.U32(cond+0xf898)+50);g.SetU32(cond+0xf89c,g.U32(cond+0xf89c)+50);
    healthy_=true;
}

}
