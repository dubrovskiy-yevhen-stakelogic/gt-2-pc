// Development check of original RNW4 surfaces exported from the owned disc.
#include "game/course/runway.h"
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
int main(int argc,char** argv){try{
    if(argc!=2)throw std::runtime_error("surface directory required");
    size_t courses=0,queries=0;
    for(const auto& file:std::filesystem::directory_iterator(argv[1])){
        if(file.path().extension()!=".rnw4")continue;
        std::ifstream in(file.path(),std::ios::binary);
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in),{}};
        gt4::game::course::Runway road;
        if(!road.Attach(bytes.data(),bytes.size()) || road.U32(8)>bytes.size())throw std::runtime_error("invalid surface");
        const auto count=road.U16(0x3a); const auto grid=road.P(0x5c);
        if(!count || uint64_t(grid)+16*count>bytes.size())throw std::runtime_error("invalid start grid");
        for(unsigned i=0;i<count;++i){
            uint32_t point[3]={road.U32(grid+16*i),road.U32(0x30),road.U32(grid+16*i+8)};
            gt4::game::course::HitRecord hit{};
            if(!gt4::game::course::RaycastDown(road,&hit,point))throw std::runtime_error("grid surface miss: "+file.path().string()+" slot "+std::to_string(i));
            for(unsigned axis=0;axis<3;++axis)
                if(!std::isfinite(std::bit_cast<float>(hit.w[axis])))throw std::runtime_error("nonfinite surface hit");
            ++queries;
        }
        ++courses;
    }
    if(!courses)throw std::runtime_error("no surfaces found");
    std::cout<<"GT4 native runway queries: "<<courses<<" courses, "<<queries<<" original grid drops passed. Not race adapter acceptance.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
