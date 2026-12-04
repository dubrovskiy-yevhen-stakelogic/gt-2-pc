#include "game/sim/race_sim.h"
#include "gt2formats/car_model.h"
#include "gt2formats/car_params.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv){try{
    if(argc<2){std::cout<<"SKIP: owned Simulation disc required\n";return 0;}
    gt2::DiscImage disc(argv[1]);gt2::GtfsVolume vol(disc);
    const auto body=gt2::BodyDimensionsOf(gt2::ParseCarModel(vol.Read("carobj/nr32n.cdo")));
    const auto nose=gt2::sim::CarNoseOffset(body.bboxFront,body.scaleShift);
    for(const char* name:{"Gtest","mountain","parma","shortway","Rshortway","rev_short","2p_shortway"}){
        const auto tro=vol.Read(std::string("crsobj/")+name+".tro");const auto track=gt2::ParseTrack(tro);
        const auto extras=gt2::sim::BuildCourseExtras(track,tro);const gt2::sim::NativeCourse course(track,extras);
        for(size_t count:{6u,8u,12u,16u}){
            std::vector<gt2::sim::RaceSlot> slots;
            for(size_t i=0;i<count;++i){
                const auto slot=gt2::sim::SlotFromTrackGrid(track,course,i,nose);
                if(i<6){
                    gt2::sim::GridPlacement original;original.pole=track.startGrid[0];original.position=track.startGrid[i];
                    original.startAngle=track.startAngle;original.noseZ=nose;
                    const auto expected=gt2::sim::PlaceOnGrid(track,course,original);
                    if(slot.x!=expected.x || slot.y!=expected.y || slot.chunkHint!=expected.chunkHint ||
                       slot.headingSin!=expected.headingSin || slot.headingCos!=expected.headingCos)
                        throw std::runtime_error("authored six-car grid changed");
                }
                for(int side:{-1,0,1})for(int end:{-1,0,1}){
                    gt2::sim::ContactQuery q{};
                    q.x=slot.x*16+slot.headingCos*(side*20)+slot.headingSin*(end*40);
                    q.y=slot.y*16+slot.headingSin*(side*20)-slot.headingCos*(end*40);
                    q.chunkIndex=uint16_t(slot.chunkHint);gt2::sim::QueryContact(course.Surface(),q);
                    if(q.surface!=0 || (q.attribute2&2)){
                        std::cerr<<name<<" count="<<count<<" slot="<<i<<" sample="<<side<<','<<end<<" surface="<<int(q.surface)<<'\n';
                        throw std::runtime_error("start-grid footprint is outside asphalt");
                    }
                }
                for(const auto& previous:slots){
                    const int64_t dx=int64_t(slot.x)-previous.x,dy=int64_t(slot.y)-previous.y;
                    if(dx*dx+dy*dy<int64_t(4*4096)*(4*4096))throw std::runtime_error("grid correction overlaps another car");
                }
                if(!slots.empty()){
                    const int64_t dx=int64_t(slot.x)-slots.back().x,dy=int64_t(slot.y)-slots.back().y;
                    if(dx*dx+dy*dy>int64_t(40*4096)*(40*4096))throw std::runtime_error("start grid rows are not continuous");
                }
                slots.push_back(slot);
            }
            std::cout<<name<<" field="<<count<<": all footprints on asphalt, authored grid unchanged, rows continuous, no overlap\n";
        }
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
