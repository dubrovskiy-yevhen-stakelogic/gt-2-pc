#include "race_bridge.h"
#include "gt2_course_surface.h"
#include "gt2_vehicle_parameters.h"
#include "game/race/dynamics.h"
#include "game/physics/motion.h"
#include "game/physics/engine.h"
#include "game/physics/speed_update.h"
#include "game/sim/drivetrain.h"
#include "game/sim/fixed.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace gt4::host {
namespace {
constexpr float Angle=4096.f/6.2831853071795864769f;
int32_t Fixed(float f){
    const double v=std::round(double(f)*4096.0);
    if(!std::isfinite(v) || v<std::numeric_limits<int32_t>::min() || v>std::numeric_limits<int32_t>::max())throw std::runtime_error("GT4 motion outside GT2 coordinates");
    return int32_t(v);
}
int16_t AngleOf(float f){return int16_t(std::lround(std::remainder(f,6.2831853071795864769f)*Angle));}
float Read(const game::physics::GuestRam& g,uint32_t p){return std::bit_cast<float>(g.U32(p));}
void Write(const game::physics::GuestRam& g,uint32_t p,float f){if(!std::isfinite(f))throw std::runtime_error("Nonfinite host car state");g.SetU32(p,std::bit_cast<uint32_t>(f));}
float Pedal(uint16_t value,bool analog){return analog?std::clamp(float(value)/4096.f,0.f,1.f):float(value!=0);}
}
RaceBridge::RaceBridge(const std::filesystem::path& data,const std::string& course,gt2::sim::RaceSim& race,std::span<const std::string> labels,bool hostCourse,bool preserveMotion,std::span<const gt2::sim::CarParams> hostParams):arena_(data),hostDistances_(hostCourse){
    if(race.StepRate()!=30 && race.StepRate()!=60)throw std::runtime_error("Unsupported host physics frequency");
    nativeSteps_=60/unsigned(race.StepRate());
    if(labels.size()!=race.CarCount())throw std::runtime_error("GT4 adapter needs one identity per race entry");
    const auto first=std::find_if(labels.begin(),labels.end(),[](const auto& s){return !s.empty();});
    if(first==labels.end())throw std::runtime_error("GT4 adapter has no native cars");
    if(hostCourse){
        arena_.LoadHostCourse(BuildGt2Runway(race.Course().Surface(),race.Course().Extras().courseLength/65536.f),race.DirtCourse());
        VehicleArena::HostLines lines;
        for(size_t i=0;i<lines.size();++i){
            const auto& source=race.RaceLines()[i];
            lines[i].reserve(source.size());
            for(const auto& s:source){
                lines[i].push_back({s.x/4096.f,s.y/4096.f,s.curvature/4096.f,s.heading/Angle,
                    s.distance/65536.f,s.reserved0C/4096.f,s.bank/Angle,s.gradient/Angle,
                    uint8_t(s.type),uint8_t(s.surface==6?5:s.surface),s.reserved13});
            }
        }
        // Some reverse layouts keep the forward arcs in descending lap order.
        const auto descending=[](const auto& line){
            return line.size()>1 && std::adjacent_find(line.begin(),line.end(),[](const auto& a,const auto& b){
                return a.distance<=b.distance;
            })==line.end();
        };
        if(descending(lines[6])){
            for(unsigned lane:{1u,2u,6u}){
                auto& line=lines[lane];
                if(!descending(line))continue;
                std::reverse(line.begin(),line.end());
                const auto firstPoint=line.front();
                for(size_t j=0;j<line.size();++j){
                    auto& point=line[j];
                    const auto& arc=j+1<line.size()?line[j+1]:firstPoint;
                    point.radius=-arc.radius;
                    point.type=arc.type;
                    point.heading+=point.heading<0?3.14159265f:-3.14159265f;
                    point.bank=-point.bank;
                    point.gradient=-point.gradient;
                }
            }
            std::swap(lines[1],lines[2]);
        }
        hostDriver_=!arena_.BuildHostLines(lines);
    }
    else arena_.LoadCourse(course);
    owned_.reserve(labels.size());hostInputs_.resize(labels.size());
    for(size_t i=0;i<labels.size();++i){
        const auto& b=race.CarAt(i).body;const bool own=!labels[i].empty();owned_.push_back(own);
        const auto& label=own?labels[i]:*first;
        if(label=="@gt2" && own){
            if(i>=hostParams.size())throw std::runtime_error("Missing host car parameters");
            arena_.Add("r32_skyline_gtr_v_93",!hostDriver_ && b.controlClass!=0,[&](uint8_t* target){BuildGt2VehicleParameters(target,hostParams[i],b);});
        } else arena_.Add(label=="@gt2"?"r32_skyline_gtr_v_93":label,!hostDriver_ && own && b.controlClass!=0);
        const int rollingKmh = own && preserveMotion ? int(std::lround(b.forwardSpeed*3.6/4096)) : 0;
        arena_.Place(i,b.position[0]/4096.f,b.position[2]/4096.f,-b.position[1]/4096.f,b.heading/Angle,rollingKmh);
        // Host grid coordinates already identify the car origin; compensate the
        // original setup's grid nose adjustment without running its reset again.
        Observe(i,b,!own);
        if(own && preserveMotion){
            const auto g=arena_.Guest();const auto car=arena_.Vehicles()[i].car;
            Write(g,car+0x66c,b.pitch/Angle);Write(g,car+0x670,b.roll/Angle);
            Write(g,car+0x680,b.yawRate/(Angle*128.f));
            Write(g,car+0x56c,b.steerAngle/Angle);
            Write(g,car+0x58c,b.throttle/4096.f);Write(g,car+0x590,b.brake/4096.f);
            Write(g,car+0x594,b.handbrake/4096.f);
            const uint32_t spec=g.U32(car+16),entry=0x620478+84*g.U8(spec+0x30);
            if(rollingKmh<=0 || (b.transmissionMode==1 && b.gear>0 && b.gear<=g.U8(spec+564+2))){
                g.SetU16(car+0x5fe,uint16_t(b.engineRpm));
                Write(g,car+0x600,b.engineRpm*6.2831853071795864769f/60.f);
                g.SetU8(car+0x624,b.gear);
            }
            for(unsigned w=0;w<4;++w){
                const auto wheel=car+0x164+0xec*w;
                Write(g,wheel,b.wheels[w].steerAngle/Angle);
                Write(g,wheel+0x20,b.wheels[w].rimSpeed/4096.f);
                Write(g,wheel+0x24,b.wheels[w].rotation/Angle);
            }
            game::PhysWheelVelocities(g.At(car),g.At(spec),g.At(entry),g.At(0x6205c8),g.U32(0x620784),g.U32(0x620788));
            if(!game::PhysAxleRimSpeeds(g.At(car),g.At(spec),g.At(entry)))
                throw std::runtime_error("Invalid axle layout during physics switch");
        }
    }
}
void RaceBridge::Observe(size_t slot,const gt2::sim::CarBody& b,bool dimensions,bool visual){
    const auto g=arena_.Guest();const auto car=arena_.Vehicles()[slot].car;
    for(unsigned k=0;k<3;++k){
        Write(g,car+0x104+4*k,b.position[k]/4096.f);
        if(visual)Write(g,car+0x134+4*k,b.visualPosition[k]/4096.f);
        Write(g,car+0x648+4*k,b.velocity[k]/4096.f);
        if(visual)for(unsigned row=0;row<3;++row){
            Write(g,car+0x110+12*row+4*k,b.basis[row][k]/4096.f);
            Write(g,car+0x140+12*row+4*k,b.visualBasis[row][k]/4096.f);
        }
    }
    Write(g,car+0x674,b.heading/Angle);Write(g,car+0x640,b.forwardSpeed/4096.f);
    Write(g,car+0x644,b.lateralSpeed/4096.f);Write(g,car+0x754,b.forwardSpeed/4096.f);
    Write(g,car+0x5a8,b.courseDistance/65536.f);
    if(dimensions){
        const auto spec=g.U32(car+16);
        Write(g,spec,b.frontExtent/4096.f);Write(g,spec+4,b.rearExtent/4096.f);
        Write(g,spec+8,b.width/4096.f);Write(g,spec+12,b.height/4096.f);
    }
}
void RaceBridge::Publish(size_t slot,gt2::sim::CarBody& b,bool pose){
    const auto g=arena_.Guest();const auto car=arena_.Vehicles()[slot].car;
    for(unsigned k=0;k<3;++k){
        b.velocity[k]=Fixed(Read(g,car+0x648+4*k));
        if(pose){
            b.position[k]=Fixed(Read(g,car+0x104+4*k));
            b.visualPosition[k]=Fixed(Read(g,car+0x134+4*k));
            for(unsigned row=0;row<3;++row){
                b.basis[row][k]=int16_t(std::clamp(Fixed(Read(g,car+0x110+12*row+4*k)),-4096,4096));
                b.visualBasis[row][k]=int16_t(std::clamp(Fixed(Read(g,car+0x140+12*row+4*k)),-4096,4096));
            }
        }
    }
    b.forwardSpeed=Fixed(Read(g,car+0x640));b.lateralSpeed=Fixed(Read(g,car+0x644));
    b.speedReadout=uint16_t(std::min<int64_t>(65535,(std::abs(int64_t(b.forwardSpeed))*0xDFBDD)>>24));
    b.maxSpeedReadout=std::max(b.maxSpeedReadout,b.speedReadout);
    b.engineRpm=g.S16(car+0x5fe);b.engineSpeed=int32_t(b.engineRpm)*4096/60;b.gear=g.U8(car+0x624);
    b.throttle=int16_t(std::clamp(Fixed(Read(g,car+0x58c)),0,4096));
    b.brake=int16_t(std::clamp(Fixed(Read(g,car+0x590)),0,4096));
    b.handbrake=int16_t(std::clamp(Fixed(Read(g,car+0x594)),0,4096));
    b.steerAngle=AngleOf(Read(g,car+0x56c));b.steerInput=int8_t(g.U8(car+0x564));
    b.yawRate=int32_t(std::lround(Read(g,car+0x680)*Angle*128.f));
    if(pose){
        b.heading=AngleOf(Read(g,car+0x674));b.pitch=AngleOf(Read(g,car+0x66c));b.roll=AngleOf(Read(g,car+0x670));
    }
    const uint32_t spec=g.U32(car+16),entry=0x620478+84*g.U8(spec+0x30);
    for(unsigned i=0;i<4;++i){
        const auto wheel=car+0x164+0xec*i;
        auto& w=b.wheels[i];
        if(!pose){
            // GT2 computes sound and skid marks before the final pose is published.
            w.steerAngle=AngleOf(Read(g,wheel));
            w.slipAngle=AngleOf(Read(g,wheel+0x30));
            const auto rec=game::DynWheelRecordAddress(spec,g.At(spec),g.At(entry),i,g.U8(wheel+137));
            const float ratio=Read(g,wheel+0x38);
            const float peak=std::abs(Read(g,rec+(ratio<0?356:360)));
            // GT4 develops traction at nonzero slip. Only the excess past peak grip is a skid.
            float magnitude=std::abs(ratio);
            if(peak>0 && peak<1)
                magnitude=std::max(0.f,magnitude-peak)/(1-peak);
            w.slipRatio=int16_t(std::clamp(Fixed(std::copysign(magnitude,ratio)),-4096,4096));
            w.contactForwardSpeed=Fixed(Read(g,wheel+0x28));
            w.contactLateralSpeed=Fixed(Read(g,wheel+0x2c));
        }else{
            b.wheels[i].rotation=uint16_t(AngleOf(Read(g,wheel+0x24)))&4095u;
            b.wheels[i].rimSpeed=Fixed(Read(g,wheel+0x20));
            const auto axle=g.U8(entry+20+i);
            // PhysWheelBaseOffset and PhysWheelSuspensionLengths express the
            // wheel centre relative to the body using this rest-length offset.
            const float offset=Read(g,spec+792+88*axle)-Read(g,wheel+148)
                +Read(g,spec+708+4*axle)-Read(g,spec+732+4*axle);
            b.wheels[i].travel=int16_t(std::clamp(gt2::sim::AxleSuspensionOf(b,i/2).rideReference-Fixed(offset),-32768,32767));
            b.wheels[i].travelVelocity=int16_t(std::clamp(Fixed(Read(g,wheel+152)),-32768,32767));
        }
    }
}
void RaceBridge::HostDriverInput(size_t slot,const gt2::sim::CarBody& body,const gt2::sim::GearRequest& request){
    auto& input=hostInputs_.at(slot);
    input.steer=body.steerLock?std::clamp(float(body.steerAngle)/body.steerLock,-1.f,1.f):0.f;
    input.throttle=std::clamp(body.throttle/4096.f,0.f,1.f);
    input.brake=std::clamp(body.brake/4096.f,0.f,1.f);
    input.handbrake=std::clamp(body.handbrake/4096.f,0.f,1.f);
    input.reverse=request.reverse!=0;
}
void RaceBridge::Advance(std::span<gt2::sim::Car> cars,const gt2::sim::PadRecord* pads,bool held,int32_t (*deltas)[4]){
    if(cars.size()!=owned_.size())throw std::runtime_error("GT4 race size changed without rebuilding adapter");
    for(size_t i=0;i<cars.size();++i)if(!owned_[i])Observe(i,cars[i].body,true);
    if(held){
        const auto g=arena_.Guest();
        for(size_t i=0;i<cars.size();++i)if(owned_[i]){
            const auto& b=cars[i].body;
            const auto car=arena_.Vehicles()[i].car;
            g.SetU16(car+0x5fe,uint16_t(b.engineRpm));
            Write(g,car+0x600,b.engineRpm*6.2831853071795864769f/60.f);
            Write(g,car+0x58c,b.throttle/4096.f);
            std::fill_n(deltas[i],4,0);
        }
        return;
    }
    // GT2 integrates the previous contact push once per host step. Native cars
    // replace that velocity update, so feed the same impulse into their solver.
    const auto g=arena_.Guest();
    for(size_t i=0;i<cars.size();++i)if(owned_[i]){
        const auto& b=cars[i].body;
        if(!b.pushForce[0] && !b.pushForce[1])continue;
        const auto car=arena_.Vehicles()[i].car;
        for(unsigned k=0;k<2;++k){
            const auto dv=gt2::sim::Mul16Wide(gt2::sim::Mul12Wide(b.pushForce[k],b.inverseMass),b.stepTime);
            Write(g,car+0x648+4*k,Read(g,car+0x648+4*k)+dv/4096.f);
        }
        const uint32_t spec=g.U32(car+16),entry=0x620478+84*g.U8(spec+0x30);
        game::PhysBodyVelocity(g.At(car),g.At(spec),g.At(entry),g.At(0x6205c8),g.U32(0x620784),g.U32(0x620788));
    }
    for(unsigned tick=0;tick<nativeSteps_;++tick){
        arena_.UpdateAwareness();
        for(size_t i=0;i<cars.size();++i)if(owned_[i]){
            const gt2::sim::PadRecord p=pads?pads[i]:gt2::sim::PadRecord{};
            const float steer=p.flags&1?std::clamp(p.steer/4096.f,-1.f,1.f):p.steer>0?1.f:p.steer<0?-1.f:0.f;
            VehicleArena::Controls controls;
            controls.steer=steer;controls.throttle=Pedal(p.throttle,(p.flags&2)!=0);controls.brake=Pedal(p.brake,(p.flags&4)!=0);
            controls.handbrake=float(p.handbrake!=0);controls.reverse=p.reverse!=0;controls.manual=cars[i].body.transmissionMode==1;
            controls.autopilot=cars[i].body.controlClass==0 && cars[i].body.raceState!=0 && cars[i].body.penaltyFrames==0;
            controls.shift=tick==0?p.shift:0;
            // GT4's DualShock 2 mapper (0x004386f0 / 0x0043bbc0) reports the stick as
            // mode 2 and the pressure D-pad as mode 3. GT2 already applied the same
            // stick deadzone (DualShockAxis), so the stick value passes through linearly.
            controls.inputMode=(p.flags&gt2::sim::kWheelPad)?6:(p.flags&1)?2:3;
            if(hostDriver_ && (cars[i].body.controlClass!=0 || controls.autopilot))controls=hostInputs_[i];
            arena_.Step(i,controls);
        }
    }
    for(size_t i=0;i<cars.size();++i)if(owned_[i]){
        auto& b=cars[i].body;const auto car=arena_.Vehicles()[i].car;
        for(unsigned k=0;k<3;++k)deltas[i][k]=Fixed(Read(g,car+0x104+4*k))-b.position[k];
        const int heading=AngleOf(Read(g,car+0x674));
        deltas[i][3]=((heading-int(b.heading)+2048)&4095)-2048;
        Publish(i,b,false);
        // GT2's engine sound and exhaust effects read the load, turbo spool, blow-off
        // and flame state of its drivetrain step, which is discarded for native cars.
        // Advance that state from the native throttle and engine speed.
        gt2::sim::EngineTorqueStep(b,b.throttle,b.stepTime);
    }
}
void RaceBridge::AfterMovement(std::span<gt2::sim::Car> cars,bool held){
    for(size_t i=0;i<cars.size();++i)if(owned_[i]){
        auto& b=cars[i].body;
        const auto& vehicle=arena_.Vehicles()[i];
        const auto ram=arena_.Guest();
        if(hostDistances_)Write(ram,vehicle.car+0x5a8,b.courseDistance/65536.f);
        if(!held && (b.contactFlags&1)){
            const uint32_t solver=vehicle.conductor+0xda6c+12+ram.U8(vehicle.car+0x544)*0x4f0u;
            if(b.wallHitMask&3)ram.SetU32(solver+0x434,1);
            if(b.wallHitMask&12)ram.SetU32(solver+0x438,1);
        }
        if(!held && b.contactFlags){
            Observe(i,b,false,false);
            // GT2 contacts change world velocity without rebuilding body speed.
            // Refresh it before GT4's parked-car logic can discard the impulse.
            const auto g=arena_.Guest();const auto car=arena_.Vehicles()[i].car;
            const uint32_t spec=g.U32(car+16),entry=0x620478+84*g.U8(spec+0x30);
            // Contact resolution can rewind the heading. Both camera and tyres need the corrected basis.
            game::DynEulerToRows(g.At(car+0x110),g.At(car+0x11c),g.At(car+0x128),
                                 g.U32(car+0x66c),g.U32(car+0x670),g.U32(car+0x674));
            game::PhysChassisAttitude(g.At(car),g.At(spec),g.At(entry));
            game::PhysBodyVelocity(g.At(car),g.At(spec),g.At(entry),g.At(0x6205c8),g.U32(0x620784),g.U32(0x620788));
        }
    }
}
void RaceBridge::AfterContacts(std::span<gt2::sim::Car> cars,bool held){
    if(held)return;
    for(size_t i=0;i<cars.size();++i)if(owned_[i])Publish(i,cars[i].body,true);
}
}
