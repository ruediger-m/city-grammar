#include "Layout/Passages.hpp"

#include "Geometry/Bounds.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Layout/Layout.hpp"
#include "Layout/StreetLand.hpp"
#include "Rules/Facts.hpp"

#include <CityGrammar/SettlementSettings.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The centre line of the railway of `layout`, widened to `widthGu`: empty without a railway, and
// std::nullopt when Clipper2 fails. Throws std::bad_alloc when there isn't enough memory.
std::optional<Rings> RailwayOfWidth(const Layout& layout, std::int64_t widthGu) {
    if (!layout.mRailway.has_value()) {
        return Rings{};
    }
    return WidenPaths(std::span<const Path>(&layout.mRailway->mCentreLine, 1), widthGu / 2,
                      OffsetJoin::Mitre, PathCap::Butt);
}

} // namespace

LinesLook LookOfLines(const Layout& layout) noexcept {
    const std::optional<Rank> rank =
        layout.mPhases.empty() ? std::nullopt : RankOfWord(layout.mPhases.back().mRank);
    const bool city = layout.mLinesInBorough || rank >= Rank::MiddleSizedTown;
    return {.mQuay = city,
            .mEmbankment = city,
            .mRailwayWidthGu = MetresToGu(city ? kEmbankmentWidthM : kRailwayOnGroundWidthM)};
}

std::optional<Rings> VisibleRailway(const Layout& layout) {
    return RailwayOfWidth(layout, LookOfLines(layout).mRailwayWidthGu);
}

std::optional<std::vector<Passage>> FindPassages(const Layout& layout) noexcept {
    std::vector<Passage> passages;
    if (!layout.mRiver.has_value() && !layout.mRailway.has_value()) {
        return passages;
    }
    // As wide as the embankment at every Rank, not as VisibleRailway: a later Phase may raise the
    // Rank, and must find the Passages that are there already, not wider ones.
    const std::optional<Rings> railway = RailwayOfWidth(layout, MetresToGu(kEmbankmentWidthM));
    if (!railway.has_value()) {
        return std::nullopt;
    }
    const Rings noWater;
    const Rings& water = layout.mRiver.has_value() ? layout.mRiver->mWater : noWater;
    const std::optional<Bounds> waterBounds =
        water.empty() ? std::nullopt : std::optional<Bounds>(BoundsOf(water.front()));
    const std::optional<Bounds> railwayBounds =
        railway->empty() ? std::nullopt : std::optional<Bounds>(BoundsOf(railway->front()));
    for (std::size_t s = 0; s < layout.mStreets.size(); ++s) {
        const Street& street = layout.mStreets[s];
        const Bounds streetBounds = Grown(BoundsOf(street.mCentreLine), 2 * street.mHalfWidthGu);
        std::optional<Rings> land;
        for (const LineKind line : {LineKind::River, LineKind::Railway}) {
            const std::optional<Bounds>& bounds =
                line == LineKind::River ? waterBounds : railwayBounds;
            // The outer ring holds the holes, so a street beyond it can't reach the line.
            if (!bounds.has_value() || !Touch(streetBounds, *bounds)) {
                continue;
            }
            if (!land.has_value()) {
                land = StreetLand(std::span<const Street>(&street, 1));
                if (!land.has_value()) {
                    return std::nullopt;
                }
            }
            const std::optional<std::vector<Rings>> pieces = BooleanAreas(
                BooleanOperation::Intersection, *land, line == LineKind::River ? water : *railway);
            if (!pieces.has_value()) {
                return std::nullopt;
            }
            for (const Rings& piece : *pieces) {
                passages.push_back(
                    {.mStreet = static_cast<std::uint32_t>(s), .mLine = line, .mArea = piece});
            }
        }
    }
    return passages;
}

} // namespace CityGrammar::Detail
