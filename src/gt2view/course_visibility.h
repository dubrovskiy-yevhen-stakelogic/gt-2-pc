#pragma once
#include "gt2formats/gltf_reader.h"
#include <algorithm>
#include <cmath>
namespace gt2view {
inline std::vector<uint8_t> CourseVisibleModels(const gt2::CourseVisibility& grid,const float* eye) {
    if(!eye || !grid.models || grid.cells.empty())return {};
    std::vector<uint8_t> visible(grid.models,0);
    // Union source viewpoints across the whole cell and a two-metre head/mirror
    // margin. This retains both eyes and avoids nearest-viewpoint popping.
    const float xmin=(eye[0]-2.f-grid.origin[0])*grid.nx*grid.scale[0];
    const float xmax=(eye[0]+2.f-grid.origin[0])*grid.nx*grid.scale[0];
    const float zmin=(eye[2]-2.f-grid.origin[1])*grid.nz*grid.scale[1];
    const float zmax=(eye[2]+2.f-grid.origin[1])*grid.nz*grid.scale[1];
    if(!std::isfinite(xmin)||!std::isfinite(xmax)||!std::isfinite(zmin)||!std::isfinite(zmax)||
       xmin<0||zmin<0||xmax>=grid.nx||zmax>=grid.nz)return {};
    for(size_t z=size_t(zmin);z<=size_t(zmax);++z)for(size_t x=size_t(xmin);x<=size_t(xmax);++x) {
        const auto& cell=grid.cells[z*grid.nx+x];
        if(cell.empty())return {};
        for(auto id:cell)visible[id]=1;
    }
    return visible;
}
}
