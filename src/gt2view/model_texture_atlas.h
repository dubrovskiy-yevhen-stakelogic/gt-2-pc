#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#include <tuple>

namespace gt2view {
// GT4 textures keep native resolution. A one-pixel repeating border lets the
// hardware bilinear sampler filter independently of neighbouring materials.
class ModelTextureAtlas {
public:
    // Sixteen distinct cars and an authored cockpit retain native texture resolution.
    static constexpr uint32_t kWidth=4096, kHeight=4096;
    std::vector<uint32_t> pixels;
    bool dirty=false;
    bool Insert(uint32_t key,uint32_t width,uint32_t height,const std::vector<uint32_t>& rgba,uint32_t& origin,bool nativeColour=false) {
        if (!width || !height || width>kWidth-2 || height>kHeight-2 || rgba.size()!=size_t(width)*height) return false;
        const uint64_t id=(uint64_t(key)<<32)|(height<<16)|width;
        const auto previous=entries_.find(id);
        if (previous!=entries_.end() && !invalid_.count(id)) { origin=previous->second;return true; }
        uint32_t x=0,y=0;
        if (previous!=entries_.end()) { x=(previous->second&65535u)-1;y=(previous->second>>16)-1; }
        else if(!Allocate(width+2,height+2,x,y))return false;
        if (pixels.empty()) pixels.resize(size_t(kWidth)*kHeight);
        // Native indexed textures contain low-contrast ordered colour dithering.
        // Filter that colour once at upload; alpha/reflectivity and hard edges
        // remain byte-exact. No extra per-frame shader samples are needed.
        std::vector<uint32_t> filtered;
        if(nativeColour) {
            filtered=rgba;
            for(uint32_t py=0;py<height;++py)for(uint32_t px=0;px<width;++px) {
                const auto centre=rgba[size_t(py)*width+px];uint32_t sums[3]{},weight=0;
                for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
                    const auto sx=uint32_t(std::clamp(int(px)+dx,0,int(width)-1));
                    const auto sy=uint32_t(std::clamp(int(py)+dy,0,int(height)-1));
                    const auto sample=rgba[size_t(sy)*width+sx];bool similar=true;
                    for(int c=0;c<3;++c)if(std::abs(int((sample>>(c*8))&255u)-int((centre>>(c*8))&255u))>16)similar=false;
                    if(!similar)continue;
                    const uint32_t w=dx==0 && dy==0?4u:1u;weight+=w;
                    for(int c=0;c<3;++c)sums[c]+=w*((sample>>(c*8))&255u);
                }
                uint32_t colour=centre & 0xff000000u;
                for(int c=0;c<3;++c)colour|=((sums[c]+weight/2)/weight)<<(c*8);
                filtered[size_t(py)*width+px]=colour;
            }
        }
        const auto& sampled=nativeColour?filtered:rgba;
        for (uint32_t v=0;v<height+2;++v) for (uint32_t u=0;u<width+2;++u)
            pixels[size_t(y+v)*kWidth+x+u]=sampled[size_t((v+height-1)%height)*width+(u+width-1)%width];
        origin=(x+1)|((y+1)<<16);entries_.emplace(id,origin);
        invalid_.erase(id);dirty=true;return true;
    }
    void Invalidate(uint32_t key) {
        for (const auto& entry:entries_) if (uint32_t(entry.first>>32)==key) invalid_.insert(entry.first);
    }
    bool Source(uint32_t origin,uint32_t& key) const {
        for (const auto& entry:entries_) if (entry.second==origin) { key=uint32_t(entry.first>>32);return true; }
        return false;
    }
private:
    struct Rect {uint32_t x,y,w,h;};
    std::vector<Rect> free_{{0,0,kWidth,kHeight}};
    // Shelf rows stranded large holes beside tall cockpit textures. Track all
    // maximal free rectangles; allocations never move an existing UV address.
    bool Allocate(uint32_t w,uint32_t h,uint32_t& x,uint32_t& y) {
        bool found=false;
        std::tuple<uint32_t,uint32_t,uint32_t,uint32_t> best;
        for(const auto& r:free_)if(r.w>=w && r.h>=h) {
            const auto score=std::make_tuple(std::min(r.w-w,r.h-h),std::max(r.w-w,r.h-h),r.y,r.x);
            if(!found || score<best){found=true;best=score;x=r.x;y=r.y;}
        }
        if(!found)return false;
        std::vector<Rect> next;
        for(const auto& r:free_) {
            if(x>=r.x+r.w || x+w<=r.x || y>=r.y+r.h || y+h<=r.y){next.push_back(r);continue;}
            if(x>r.x)next.push_back({r.x,r.y,x-r.x,r.h});
            if(x+w<r.x+r.w)next.push_back({x+w,r.y,r.x+r.w-x-w,r.h});
            if(y>r.y)next.push_back({r.x,r.y,r.w,y-r.y});
            if(y+h<r.y+r.h)next.push_back({r.x,y+h,r.w,r.y+r.h-y-h});
        }
        free_.clear();
        for(size_t i=0;i<next.size();++i) {
            const auto& a=next[i];bool contained=false;
            for(size_t j=0;j<next.size();++j)if(i!=j) {
                const auto& b=next[j];
                if(b.x<=a.x && b.y<=a.y && b.x+b.w>=a.x+a.w && b.y+b.h>=a.y+a.h &&
                   (b.x!=a.x || b.y!=a.y || b.w!=a.w || b.h!=a.h || j<i)){contained=true;break;}
            }
            if(!contained)free_.push_back(a);
        }
        return true;
    }
    std::map<uint64_t,uint32_t> entries_;
    std::set<uint64_t> invalid_;
};
}
