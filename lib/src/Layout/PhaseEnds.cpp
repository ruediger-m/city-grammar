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
    return {.mPhases = layout.mPhases.size(),
            .mDistricts = layout.mDistricts.size(),
            .mStreets = layout.mStreets.size(),
            .mBlocks = layout.mBlocks.size(),
            .mLots = layout.mLots.size(),
            .mFootprints = layout.mFootprints.size(),
            .mOpenLand = layout.mOpenLand.size(),
            .mWalls = layout.mWalls.size(),
            .mTrees = layout.mTrees.size(),
            .mFootpaths = layout.mFootpaths.size(),
            .mWater = layout.mWater.size(),
            .mCornerLand = layout.mCornerLand.size(),
            .mPassages = layout.mPassages.size(),
            .mRiver = layout.mRiver.has_value(),
            .mRailway = layout.mRailway.has_value(),
            .mLinesInBorough = layout.mLinesInBorough,
            .mStation = layout.mStation.has_value()};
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
