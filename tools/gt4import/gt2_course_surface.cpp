#include "gt2_course_surface.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

namespace gt4::host {
namespace {
using Point=std::array<float,3>;
struct Triangle { std::array<uint16_t,3> vertices; uint8_t surface; };
struct Buffer {
    std::vector<uint8_t> bytes=std::vector<uint8_t>(0xa0);
    uint32_t Allocate(size_t size) {
        const auto at=(bytes.size()+15)&~size_t(15);
        if(at+size>0xa00000)throw std::runtime_error("GT2 collision surface exceeds native arena");
        bytes.resize(at+size);return uint32_t(at);
    }
    void U16(size_t at,uint16_t value){std::memcpy(bytes.data()+at,&value,2);}
    void U32(size_t at,uint32_t value){std::memcpy(bytes.data()+at,&value,4);}
    void Float(size_t at,float value){U32(at,std::bit_cast<uint32_t>(value));}
    void Vector(size_t at,const Point& point){for(size_t k=0;k<3;++k)Float(at+4*k,point[k]);}
};
uint16_t Count(size_t count) {
    if(count>32767)throw std::runtime_error("GT2 collision surface exceeds signed native index range");
    return uint16_t(count);
}
}

std::vector<uint8_t> BuildGt2Runway(const gt2::sim::CourseSurface& course,float length) {
    if(!course.track || course.track->chunks.empty() || course.grids.size()!=course.track->chunks.size()
       || !std::isfinite(length) || length<=0)throw std::runtime_error("Invalid GT2 collision course");
    const auto& chunks=course.track->chunks;
    std::vector<Point> vertices;
    std::map<Point,uint16_t> vertexIndex;
    std::vector<Triangle> triangles;
    auto vertex=[&](const Point& point){
        const auto found=vertexIndex.find(point);if(found!=vertexIndex.end())return found->second;
        const auto index=Count(vertices.size());vertices.push_back(point);vertexIndex.emplace(point,index);return index;
    };
    auto triangle=[&](Point a,Point b,Point c,uint8_t surface){
        const float up=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        if(up==0)return;
        if(up<0)std::swap(b,c);
        triangles.push_back({{vertex(a),vertex(b),vertex(c)},surface});Count(triangles.size());
    };
    for(size_t ci=0;ci<chunks.size();++ci){
        const auto& chunk=chunks[ci];std::set<uint16_t> used;
        for(const auto& cell:course.grids[ci].cells)used.insert(cell.begin(),cell.end());
        const auto world=[&](const gt2::TrackVertex& v){
            return Point{float(int32_t(uint32_t(chunk.centre[0])&0xffc00000u))/65536.f+v.x/64.f,
                         float(int32_t(uint32_t(chunk.centre[1])&0xffc00000u))/65536.f+v.z/64.f,
                         float(int32_t(uint32_t(chunk.centre[2])&0xffc00000u))/65536.f+v.y/64.f};
        };
        for(auto pi:used){
            const auto& p=chunk.road.polygons.at(pi);auto surface=uint8_t((p.flags>>9)&15);
            if(surface>6)throw std::runtime_error("Unsupported GT2 surface class");
            // GT2 ApplyContacts uses material 5 for class 6; its separate
            // no-surface/reset bookkeeping remains in the host race shell.
            if(surface==6)surface=5;
            std::array<gt2::TrackVertex,4> v{};
            for(size_t k=0;k<(p.IsQuad()?4u:3u);++k)v[k]=chunk.road.vertices.at(p.vertex[k]);
            if(!p.IsQuad()){triangle(world(v[2]),world(v[0]),world(v[1]),surface);continue;}
            // GT2 uses a four-triangle fan with an integer centroid for non-planar quads.
            const gt2::TrackVertex centre{int16_t((int(v[0].x)+v[1].x+v[2].x+v[3].x)>>2),
                int16_t((int(v[0].y)+v[1].y+v[2].y+v[3].y)>>2),
                int16_t((int(v[0].z)+v[1].z+v[2].z+v[3].z)>>2)};
            for(size_t k=0;k<4;++k)triangle(world(centre),world(v[k]),world(v[(k+1)%4]),surface);
        }
    }
    if(triangles.empty())throw std::runtime_error("GT2 course has no drivable polygons");
    Buffer out;std::memcpy(out.bytes.data(),"RNW4",4);out.Float(0x14,length);
    std::memcpy(out.bytes.data()+0x0c,"GT2R",4);
    std::array<float,6> box{vertices[0][0],vertices[0][1],vertices[0][2],vertices[0][0],vertices[0][1],vertices[0][2]};
    for(const auto& v:vertices)for(size_t k=0;k<3;++k){box[k]=std::min(box[k],v[k]);box[k+3]=std::max(box[k+3],v[k]);}
    for(size_t k=0;k<3;++k){box[k]-=1;box[k+3]+=1;out.Float(0x20+4*k,box[k]);out.Float(0x2c+4*k,box[k+3]);}
    const auto vp=out.Allocate(vertices.size()*16);out.U32(0x74,vp);out.U16(0x46,Count(vertices.size()));
    for(size_t i=0;i<vertices.size();++i){out.Vector(vp+16*i,vertices[i]);out.U16(vp+16*i+12,0xffff);}
    const auto tp=out.Allocate(triangles.size()*12);out.U32(0x78,tp);out.U16(0x48,Count(triangles.size()));
    for(size_t i=0;i<triangles.size();++i){for(size_t k=0;k<3;++k)out.U16(tp+12*i+2*k,triangles[i].vertices[k]);out.bytes[tp+12*i+6]=triangles[i].surface;}
    const auto cp=out.Allocate(chunks.size()*40);out.U32(0x60,cp);out.U16(0x3c,Count(chunks.size()));
    for(size_t i=0;i<chunks.size();++i){
        const auto& c=chunks[i];Point mid{c.origin[0]/65536.f,c.origin[1]/65536.f,c.origin[2]/65536.f};
        float dx=float(c.direction[0]),dz=float(c.direction[2]);
        if(dx==0 && dz==0){
            size_t next=c.next;
            for(size_t step=0;step<chunks.size() && next<chunks.size();++step){
                dx=float(int64_t(chunks[next].origin[0])-c.origin[0]);
                dz=float(int64_t(chunks[next].origin[2])-c.origin[2]);
                if(dx!=0 || dz!=0)break;
                next=chunks[next].next;
            }
        }
        const float norm=std::hypot(dx,dz);
        if(norm==0)throw std::runtime_error("GT2 course has no usable forward direction");
        Point left=mid,right=mid;
        left[0]-=50*dz/norm;left[2]+=50*dx/norm;
        right[0]+=50*dz/norm;right[2]-=50*dx/norm;
        out.Vector(cp+40*i,left);out.Vector(cp+40*i+12,mid);out.Vector(cp+40*i+24,right);out.Float(cp+40*i+36,c.distance/65536.f);
    }
    constexpr unsigned depth=12,cells=1u<<depth;
    const auto cellsAt=out.Allocate(cells*16);out.U32(0x7c,cellsAt);out.U16(0x4a,cells);out.U16(0x4c,depth);
    const auto kd=out.Allocate(cells-1);out.U32(0x80,kd);
    std::function<void(unsigned,unsigned,unsigned,std::array<float,6>,const std::vector<uint16_t>&)> split;
    split=[&](unsigned node,unsigned level,unsigned leaf,std::array<float,6> bounds,const std::vector<uint16_t>& items){
        if(level==0){
            const auto at=cellsAt+leaf*16;const auto list=out.Allocate(items.size()*2);
            out.U16(at,Count(items.size()));out.U32(at+8,list);
            out.U16(at+4,0);out.U16(at+2,Count(chunks.size()));
            for(size_t i=0;i<items.size();++i)out.U16(list+2*i,items[i]);return;
        }
        const unsigned axis=bounds[3]-bounds[0]>=bounds[5]-bounds[2]?0:2;
        constexpr float t=31.5f/64.f;const float cut=bounds[axis]*(1-t)+bounds[axis+3]*t;
        out.bytes[kd+node]=uint8_t((axis<<6)|31);std::vector<uint16_t> low,high;
        for(auto index:items){const auto& tri=triangles[index];float lo=vertices[tri.vertices[0]][axis],hi=lo;
            for(auto vi:tri.vertices){lo=std::min(lo,vertices[vi][axis]);hi=std::max(hi,vertices[vi][axis]);}
            if(lo<=cut+.001f)low.push_back(index);if(hi>=cut-.001f)high.push_back(index);
        }
        auto other=bounds;bounds[axis+3]=cut;other[axis]=cut;
        split(node+1,level-1,leaf*2,bounds,low);split(node+(1u<<(level-1)),level-1,leaf*2+1,other,high);
    };
    std::vector<uint16_t> all(triangles.size());std::iota(all.begin(),all.end(),uint16_t(0));split(0,depth,0,box,all);
    const auto sp=out.Allocate(chunks.size()*2);out.U32(0x64,sp);out.U16(0x3e,Count(chunks.size()));
    for(size_t i=0;i<chunks.size();++i)out.U16(sp+2*i,uint16_t(i));
    out.U32(8,uint32_t(out.bytes.size()));return std::move(out.bytes);
}
}
