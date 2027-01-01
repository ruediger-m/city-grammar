#pragma once

#include "Layout/Layout.hpp"

#include <cstddef>

// What a Layout was after one of its Phases, without a copy of it. A later Phase only adds at the
// ends of the lists of a Layout and changes nothing that is there (ADR 0005), so how long each list
// was, and whether the river and the railway were there yet, says it all.

namespace CityGrammar::Detail {

/// How long each list of a Layout was after a Phase, whether its river and its railway were there
/// yet, and whether they lay in a Borough.
struct PhaseEnd {
    std::size_t mPhases = 0;
    std::size_t mDistricts = 0;
    std::size_t mStreets = 0;
    std::size_t mBlocks = 0;
    std::size_t mLots = 0;
    std::size_t mFootprints = 0;
    std::size_t mOpenLand = 0;
    std::size_t mWalls = 0;
    std::size_t mTrees = 0;
    std::size_t mFootpaths = 0;
    std::size_t mWater = 0;
    std::size_t mCornerLand = 0;
    std::size_t mPassages = 0;
    bool mRiver = false;
    bool mRailway = false;
    bool mLinesInBorough = false;

    friend bool operator==(const PhaseEnd&, const PhaseEnd&) = default;
};

/// How long each list of `layout` is now, whether it has a river and a railway, and whether they
/// lie in a Borough.
[[nodiscard]] PhaseEnd EndOf(const Layout& layout) noexcept;

/// What `layout` was when its lists were as long as `end` says: the first elements of each list,
/// the Centre as it is, the river and the railway only when `end` has them, and whether they lie in
/// a Borough as `end` says. Precondition: each length of `end` is at most that of
/// the list of `layout`, as the end of one of its Phases is.
[[nodiscard]] Layout LayoutUpTo(const Layout& layout, const PhaseEnd& end);

} // namespace CityGrammar::Detail
