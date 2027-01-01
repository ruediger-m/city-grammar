#include "Layout/PhaseEnds.hpp"

#include "Basics/Assert.hpp"
#include "Layout/Layout.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The first `count` elements of `list`.
template <class Element>
std::vector<Element> FirstOf(const std::vector<Element>& list, std::size_t count) {
    CITY_GRAMMAR_ASSERT(count <= list.size(), "a list was at most as long as it is now");
    return {list.begin(), list.begin() + static_cast<std::ptrdiff_t>(count)};
}

} // namespace

PhaseEnd EndOf(const Layout& layout) noexcept {
    // Names every field of Layout, so that this doesn't compile when Layout gets a new one. That
    // one then needs its place in PhaseEnd and LayoutUpTo too. The Centre never changes, so
    // PhaseEnd leaves it out.
    const auto& [phases, centre, districts, streets, blocks, lots, footprints, openLand, walls,
                 trees, footpaths, water, cornerLand, river, railway, linesInBorough, passages,
                 station] = layout;
    return {.mPhases = phases.size(),
            .mDistricts = districts.size(),
            .mStreets = streets.size(),
            .mBlocks = blocks.size(),
            .mLots = lots.size(),
            .mFootprints = footprints.size(),
            .mOpenLand = openLand.size(),
            .mWalls = walls.size(),
            .mTrees = trees.size(),
            .mFootpaths = footpaths.size(),
            .mWater = water.size(),
            .mCornerLand = cornerLand.size(),
            .mPassages = passages.size(),
            .mRiver = river.has_value(),
            .mRailway = railway.has_value(),
            .mLinesInBorough = linesInBorough,
            .mStation = station.has_value()};
}

Layout LayoutUpTo(const Layout& layout, const PhaseEnd& end) {
    return {.mPhases = FirstOf(layout.mPhases, end.mPhases),
            .mCentre = layout.mCentre,
            .mDistricts = FirstOf(layout.mDistricts, end.mDistricts),
            .mStreets = FirstOf(layout.mStreets, end.mStreets),
            .mBlocks = FirstOf(layout.mBlocks, end.mBlocks),
            .mLots = FirstOf(layout.mLots, end.mLots),
            .mFootprints = FirstOf(layout.mFootprints, end.mFootprints),
            .mOpenLand = FirstOf(layout.mOpenLand, end.mOpenLand),
            .mWalls = FirstOf(layout.mWalls, end.mWalls),
            .mTrees = FirstOf(layout.mTrees, end.mTrees),
            .mFootpaths = FirstOf(layout.mFootpaths, end.mFootpaths),
            .mWater = FirstOf(layout.mWater, end.mWater),
            .mCornerLand = FirstOf(layout.mCornerLand, end.mCornerLand),
            .mRiver = end.mRiver ? layout.mRiver : std::nullopt,
            .mRailway = end.mRailway ? layout.mRailway : std::nullopt,
            .mLinesInBorough = end.mLinesInBorough,
            .mPassages = FirstOf(layout.mPassages, end.mPassages),
            .mStation = end.mStation ? layout.mStation : std::nullopt};
}

} // namespace CityGrammar::Detail
