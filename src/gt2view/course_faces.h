#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace gt2view {
// Older imports kept both sides of signs and fences in a double-sided primitive.
template<class Vertices>
std::vector<bool> PairedCourseFaces(const Vertices& vertices, const std::vector<uint32_t>& indices) {
    using Face = std::array<std::array<float, 3>, 3>;
    std::map<Face, std::array<size_t, 2>> sides;
    std::vector<bool> paired(indices.size()/3);
    for (size_t t=0; t<paired.size(); ++t) {
        Face f{};
        for (size_t i=0; i<3; ++i) f[i]=vertices.at(indices[3*t+i]).position;
        const bool reverse=(f[0]>f[1]) ^ (f[1]>f[2]) ^ (f[0]>f[2]);
        std::sort(f.begin(),f.end());
        if (f[0]==f[1] || f[1]==f[2]) continue;
        auto& pair=sides[f];
        pair[reverse]=t+1;
        if (pair[!reverse]) {
            paired[t]=true;
            paired[pair[!reverse]-1]=true;
        }
    }
    return paired;
}
}
