#include "game/shell/gt4_grid.h"
#include "game/camera/race_camera.h"
#include "game/sim/contact_neighborhood.h"
#include "gt2formats/track_json.h"
#include "game/sim/race_sim.h"
#include "game/sim/track_collision.h"
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <exception>
#include <stdexcept>
int main(int argc,char** argv) {
 try {
  for (int opponents : gt2::shell::kOpponentChoices) {
   for (bool solo : {false,true}) {
    const auto slots=gt2::shell::Gt4GridSlots(gt2::shell::Gt4GridSize(solo,opponents));
    if(slots.size()!=size_t(solo ? 1 : opponents+1) || slots.front()!=slots.size()-1)
     throw std::runtime_error("incorrect GT4 player grid position");
    for(size_t i=0;i<slots.size();++i)
     if(slots[i]!=slots.size()-1-i)throw std::runtime_error("incorrect GT4 opponent grid position");
   }
  }
  if(argc!=2 && argc!=3)return 2;
  {gt2::TrackChunk a,b;a.hasRouteEdges=b.hasRouteEdges=true;
   a.routeLeft={0,0,0};a.routeRight={20*65536,0,0};b.routeLeft={5*65536,0,40*65536};b.routeRight={30*65536,0,30*65536};
   const int32_t point[3]={int32_t(16.55*65536),0,int32_t(9.9*65536)};double t=0;
   if(!gt2::sim::ImportedRouteParam(a,b,point,t) || std::fabs(t-.3)>.00001)throw std::runtime_error("imported distance strip inverse failed");
  }

  {
   using namespace gt2::camera;
   CameraCar car{};
   for(int i=0;i<3;++i) car.pose.m[i][i]=4096;
   CameraConstants constants{};
   CameraWorld world{};
   world.constants=&constants;
   world.cars={&car,1};
   for(int metres:{-4096,-2049,-2048,-2047,0,2047,2048,2049,4096}) {
    car.pose.t[0]=metres*65536+123;
    car.pose.t[2]=-car.pose.t[0];
    for(uint8_t view:{uint8_t(1),uint8_t(2)}) {
     RaceCamera cam{};
     cam.target=0;
     RaceView(cam,view,world);
     if(cam.view.t[0]!=car.pose.t[0] || cam.view.t[2]!=car.pose.t[2])
      throw std::runtime_error("chase camera wrapped at a world coordinate boundary");
    }
   }
  }
  auto f=gt2::ReadCourseFile(argv[1]); auto ex=gt2::sim::BuildCourseExtras(f.track,{});
  gt2::sim::NativeCourse course(f.track,ex); auto reference=course.Surface();reference.fineLookup.clear();reference.surfaceBounds.clear();reference.routeBounds.clear();reference.routeCandidates.clear(); size_t samples=0,miss=0,bad=0; double maxError=0;
  gt2::sim::ContactNeighborhood nearby;
  const bool gridOnly = argc == 3 && std::string(argv[2]) == "--grid";
  if (!gridOnly) for(size_t ci=0;ci<f.track.chunks.size();ci++) {
   const auto& ch=f.track.chunks[ci];
   {
    using namespace gt2::camera;
    CameraCar car{};
    for(int i=0;i<3;++i) {
     car.pose.m[i][i]=4096;
     car.pose.t[i]=ch.origin[i];
    }
    CameraConstants constants{};
    CameraWorld world{};
    world.constants=&constants;
    world.cars={&car,1};
    for(uint8_t view:{uint8_t(1),uint8_t(2)}) {
     RaceCamera cam{};
     cam.target=0;
     RaceView(cam,view,world);
     for(int i=0;i<3;++i) if(cam.view.t[i]!=ch.origin[i])
      throw std::runtime_error("camera origin differs from track chunk");
    }
   }
   if(f.track.heightAwareContacts) {
    gt2::sim::GridPlacement grid{};
    grid.position=grid.pole=ch.origin;
    const auto slot=gt2::sim::PlaceOnGrid(f.track,course,grid);
    if(slot.x!=(ch.origin[0]>>4) || slot.y!=((-int64_t(ch.origin[2]))>>4))
     throw std::runtime_error("grid coordinates wrapped at track chunk");
   }
   for(const auto& p:ch.road.polygons) {
    double xyz[3]={};
    for(int k=0;k<3;k++){auto v=gt2::TrackVertexToWorld(ch,ch.road.vertices[p.vertex[size_t(k)]]);for(int a=0;a<3;a++)xyz[a]+=v[size_t(a)]/3.;}
    gt2::sim::ContactQuery q{};q.chunkIndex=uint16_t(ci);q.x=int32_t(std::llround(xyz[0]*65536));q.y=int32_t(std::llround(-xyz[2]*65536));q.height=int32_t(std::llround(xyz[1]*65536));const auto input=q;course.Contact(q);samples++;
    auto local = input;
    nearby.Query(course.Surface(), local);
    if (std::memcmp(&q, &local, sizeof(q))) throw std::runtime_error("local contact differs from full search");
    auto expected = input;
    gt2::sim::QueryContact(reference, expected);
    if (std::memcmp(&q, &expected, sizeof(q))) throw std::runtime_error("cached contact differs from ordered reference");
    if (samples % 17 == 0) {
        const auto v = gt2::TrackVertexToWorld(ch, ch.road.vertices[p.vertex[0]]);
        auto edge = input;
        edge.x = int32_t(std::llround(v[0] * 65536));
        edge.y = int32_t(std::llround(-v[2] * 65536));
        edge.height = int32_t(std::llround(v[1] * 65536));
        expected = edge;
        gt2::sim::QueryContact(reference, expected);
        nearby.Query(course.Surface(), edge);
        if (std::memcmp(&edge, &expected, sizeof(edge))) throw std::runtime_error("contact differs at triangle boundary");
    }
    if(q.surfaceHeight==gt2::sim::kNoSurfaceHeight){if(miss++<8)std::printf("MISS chunk %zu %.3f %.3f\n",ci,xyz[0],xyz[2]);continue;}
    const int32_t point[3]={q.x,q.height,int32_t(-q.y)}; double err=std::fabs(q.surfaceHeight/65536.-xyz[1]);if(err>maxError)maxError=err;if(err>0.1){if(bad++<8)std::printf("HEIGHT chunk %zu poly %zu error %.3f own %.3f xyz %.3f %.3f %.3f\n",ci,size_t(&p-ch.road.polygons.data()),err,gt2::sim::InterpolateRoadHeight(ch,p,point)/65536.-xyz[1],xyz[0],xyz[1],xyz[2]);}
   }
  }
  std::printf("surface probes %zu, misses %zu, height errors %zu, maximum error %.6f m\n",samples,miss,bad,maxError);
  // Source GT4 start records must remain car origins for every model length.
  for(size_t i=0;i<f.track.startGrid.size();++i) {
    if(i>0 && f.track.startGrid[i]==std::array<int32_t,3>{})continue;
    const auto slot=gt2::sim::SlotFromTrackGrid(f.track,course,i,2*65536);
    if(slot.x!=(f.track.startGrid[i][0]>>4) || slot.y!=(-f.track.startGrid[i][2]>>4))throw std::runtime_error("imported grid shifted by car nose");
    int32_t chunk=slot.chunkHint;
    if(course.GroundHeight(slot.x,slot.y,chunk)==gt2::sim::kNoSurfaceHeight)throw std::runtime_error("imported grid has no surface");
  }
  size_t marks=0;
  while(marks<6 && f.track.startGrid[marks]!=std::array<int32_t,3>{}) ++marks;
  std::vector<std::array<int32_t,3>> gridPositions(f.track.startGrid.begin(),f.track.startGrid.begin()+marks);
  const size_t requested=argc<3 || gridOnly?16:size_t(std::atoi(argv[2]));
  for(size_t i=marks;i<requested;++i) {
    const auto placement=gt2::sim::ExtendedTrackGridPlacement(f.track,course,i,2*65536);
    if (std::string(argv[1]).ends_with("gt4_paris_rally.json") && placement.startAngle != f.track.startAngle)
      throw std::runtime_error("Paris grid extends into the corner");
    if(std::string(argv[1]).ends_with("hongkong.json")) {
      const auto& rear=f.track.startGrid[5];
      const auto& p=placement.position;
      if(std::hypot(double(p[0])-rear[0],double(p[2])-rear[2])>40*65536)
        throw std::runtime_error("Hong Kong grid extends past the start approach");
      if(i>=marks+2) {
        const auto& prev=gridPositions[i-2];
        const double gap=std::hypot(double(p[0])-prev[0],double(p[2])-prev[2])/65536;
        if(gap<5.3 || gap>9.)throw std::runtime_error("Hong Kong grid lane discontinuity");
      }
    }
    if(std::string(argv[1]).find("tsukuba")!=std::string::npos) {
      const auto& last=f.track.startGrid[4+i%2];const auto& prev=f.track.startGrid[2+i%2];
      for(size_t k:{size_t(0),size_t(2)})if(placement.position[k]!=int32_t(int64_t(last[k])+int64_t(i/2-2)*(int64_t(last[k])-prev[k])))throw std::runtime_error("Tsukuba start columns drift away from authored straight");
      if(placement.startAngle!=f.track.startAngle)throw std::runtime_error("Tsukuba cars do not face along start straight");
    }
    std::printf("grid %zu: %.3f %.3f %.3f angle %.3f\n",i,placement.position[0]/65536.,placement.position[1]/65536.,placement.position[2]/65536.,placement.startAngle*360./4096);

    for(const auto& other:gridPositions)if(std::hypot(double(placement.position[0])-other[0],double(placement.position[2])-other[2])<4*65536 && std::abs(double(placement.position[1])-other[1])<3*65536)throw std::runtime_error("expanded grid cars overlap: "+std::to_string(i)+" with "+std::to_string(&other-gridPositions.data()));
    gridPositions.push_back(placement.position);
    const auto slot=gt2::sim::PlaceOnGrid(f.track,course,placement);
    int32_t hint=slot.chunkHint;
    if(course.GroundHeight(slot.x,slot.y,hint)==gt2::sim::kNoSurfaceHeight)throw std::runtime_error("expanded imported grid has no surface");
  }
  for (int opponents : gt2::shell::kOpponentChoices) {
    if (size_t(opponents) >= requested) continue;
    using namespace gt2::camera;
    CameraCar car{};
    for (int k=0; k<3; ++k) {
      car.pose.m[k][k] = 4096;
      car.pose.t[k] = gridPositions[opponents][k];
    }
    car.chunk = gt2::sim::SlotFromTrackGrid(f.track,course,opponents,0).chunkHint;
    CameraConstants constants{};
    CameraWorld world{};
    world.track = &f.track;
    world.constants = &constants;
    world.cars = {&car,1};
    world.holdInitial = 540;
    RaceCamera cam{};
    cam.target = 0;
    for (int hold=540; hold>=120; --hold) {
      const auto previous = cam.view;
      world.hold = uint16_t(hold);
      StartIntro(cam,world);
      const auto& eye = cam.view.t;
      if (hold < 540 && std::hypot(double(eye[0])-previous.t[0],double(eye[2])-previous.t[2]) > 65536)
        throw std::runtime_error("intro camera jumped at field "+std::to_string(hold));
      if (hold < 215) continue;
      const auto& a = f.track.chunks.at(cam.chunk);
      const auto& b = f.track.chunks.at(a.next);
      const double dx=double(b.origin[0])-a.origin[0], dz=double(b.origin[2])-a.origin[2];
      const double x=double(eye[0])-a.origin[0], z=double(eye[2])-a.origin[2];
      if (std::abs(x*dz-z*dx) > 65536*std::hypot(dx,dz))
        throw std::runtime_error("intro camera left course at field "+std::to_string(hold));
    }
  }
  if (gridOnly) return 0;
  size_t walls=0,wallMiss=0;
  for(const auto& ch:f.track.chunks)for(const auto& wall:ch.boundaries) {
    auto a=gt2::TrackVertexToWorld(ch,ch.road.vertices[wall.vertexA]);
    auto b=gt2::TrackVertexToWorld(ch,ch.road.vertices[wall.vertexB]);
    double dx=b[0]-a[0],dz=b[2]-a[2],length=std::hypot(dx,dz);if(length<.001)continue;
    double mx=(a[0]+b[0])*.5,mz=(a[2]+b[2])*.5,nx=dz/length,nz=-dx/length;
    gt2::sim::SweepSegment segments[4]{};
    for(auto& seg:segments){seg.x0=int32_t(std::llround((mx+nx*.25)*65536));seg.y0=int32_t(std::llround((mz+nz*.25)*65536));seg.x1=int32_t(std::llround((mx-nx*.25)*65536));seg.y1=int32_t(std::llround((mz-nz*.25)*65536));seg.fraction=4096;}
    for(auto& seg:segments)seg.z0=seg.z1=int32_t(std::llround((a[1]+b[1])*.5*65536));
    gt2::sim::TestSegmentsAgainstChunk(ch,segments,true);walls++;
    if(segments[0].fraction>=4096)wallMiss++;
    for(auto& seg:segments){seg.z0+=10*65536;seg.z1+=10*65536;seg.fraction=4096;}
    gt2::sim::TestSegmentsAgainstChunk(ch,segments,true);
    if(segments[0].fraction<4096)wallMiss++;
  }
  std::printf("wall crossing probes %zu, missed %zu\n",walls,wallMiss);
  return miss||bad||wallMiss?1:0;
 }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
