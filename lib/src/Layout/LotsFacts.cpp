#include "Layout/LotsFacts.hpp"

#include "Basics/Assert.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Evaluation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace CityGrammar::Detail {

double BlockDepthM(const Ring& outline) noexcept {
    if (outline.size() < 2) {
        return 0.0;
    }
    const std::size_t longest = LongestEdge(outline);
    const GridPoint& from = outline[longest];
    const GridPoint& to = outline[(longest + 1) % outline.size()];
    const double east = GuToMetres(to.mEast - from.mEast);
    const double north = GuToMetres(to.mNorth - from.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    double lowest = 0.0;
    double highest = 0.0;
    for (const GridPoint& point : outline) {
        const double pointEast = GuToMetres(point.mEast - from.mEast);
        const double pointNorth = GuToMetres(point.mNorth - from.mNorth);
        const double across = ((east * pointNorth) - (north * pointEast)) / length;
        lowest = std::min(lowest, across);
        highest = std::max(highest, across);
    }
    return highest - lowest;
}

FactValues LotsFacts(const Layout& layout, std::uint32_t block, const PhaseFacts& phase,
                     const LotsFactsPoints& points) {
    CITY_GRAMMAR_ASSERT(block < layout.mBlocks.size(), "LotsFacts takes a Block's index");
    const Block& theBlock = layout.mBlocks[block];
    FactValues facts;
    facts.Set("rank", phase.mRank);
    facts.Set("region", phase.mRegion);
    facts.Set("centre.distance", DistanceM(points.mInLot, points.mCentre));
    facts.Set("phase.main_buildings", phase.mMainBuildings);
    facts.Set("settlement.main_buildings", phase.mSettlementMainBuildings);
    const std::optional<std::size_t> street = NearestStreet(layout.mStreets, points.mAtStreet);
    facts.Set("street.main", street.has_value() && layout.mStreets[*street].mIsMainStreet);
    facts.Set("street.width",
              street.has_value() ? GuToMetres(2 * layout.mStreets[*street].mHalfWidthGu) : 0.0);
    facts.Set("block.area", TwiceAreaToSquareMetres(TwiceSignedArea(theBlock.mArea)));
    facts.Set("block.depth", theBlock.mArea.empty() ? 0.0 : BlockDepthM(theBlock.mArea.front()));
    return facts;
}

} // namespace CityGrammar::Detail
