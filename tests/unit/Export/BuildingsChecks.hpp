#pragma once

#include <CityGrammar/Buildings.hpp>

#include <cstddef>
#include <cstring>
#include <format>
#include <string>
#include <vector>

// Checks of the results of MakeBuildings that more than one test file needs.

namespace CityGrammar::Testing {

// Whether the bytes of two lists are the same.
template <class Element>
inline bool SameBytes(const std::vector<Element>& one, const std::vector<Element>& other) {
    return one.size() == other.size() &&
           (one.empty() ||
            std::memcmp(one.data(), other.data(), one.size() * sizeof(Element)) == 0);
}

// What differs between the parts of two results, or nothing.
inline std::string DifferenceOf(const BuildingsOfSettlement& one,
                                const BuildingsOfSettlement& other) {
    if (one.mDetail != other.mDetail || one.mColours != other.mColours) {
        return "the detail or the colours differ";
    }
    if (one.mDistricts.size() != other.mDistricts.size()) {
        return "the number of Districts differs";
    }
    for (std::size_t d = 0; d < one.mDistricts.size(); ++d) {
        const DistrictBuildings& a = one.mDistricts[d];
        const DistrictBuildings& b = other.mDistricts[d];
        if (a.mHash != b.mHash || a.mParts.size() != b.mParts.size()) {
            return std::format("District {} has another hash or number of parts", d);
        }
        for (std::size_t p = 0; p < a.mParts.size(); ++p) {
            const PartOfBuildings& x = a.mParts[p];
            const PartOfBuildings& y = b.mParts[p];
            if (x.mZero != y.mZero || !SameBytes(x.mPoints, y.mPoints) ||
                x.mTriangles != y.mTriangles || x.mColours != y.mColours ||
                x.mBuildings != y.mBuildings) {
                return std::format("part {} of District {} differs", p, d);
            }
        }
    }
    return "";
}

} // namespace CityGrammar::Testing
