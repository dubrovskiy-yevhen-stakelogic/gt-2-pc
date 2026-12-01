#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>
namespace gt2::shell {
// Candidates are already filtered by event and region. Model identity, not
// opponent row or paint, defines a repeat. After exhaustion balance occurrences.
inline std::vector<size_t> LeastUsedOpponentSlots(std::span<const uint32_t> candidates,
                                                 std::span<const uint32_t> field) {
    std::vector<size_t> result;
    size_t least = std::numeric_limits<size_t>::max();
    for (size_t i=0; i<candidates.size(); ++i) {
        const size_t count = size_t(std::count(field.begin(), field.end(), candidates[i]));
        if (count < least) { least=count; result.clear(); }
        if (count == least) result.push_back(i);
    }
    return result;
}
}
