#pragma once

#include "Basics/Hash.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Predicates.hpp"
#include "Geometry/Rings.hpp"
#include "Layout/Layout.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Random convex Lots for the tests of Placement, and Blocks that stay whole as one Lot, each in a
// Layout of its own with one street along one side of it. Every random value comes from Hash with
// a seed, so the same seed and index give the same Lot on every system.
//
// In the Lot's own frame, its front runs east from (0, 0) to (width, 0) along the north edge of
// the street's land, and the rest of it lies north of the front: a quadrilateral whose back
// corners lean sideways and lie at different depths, or now and then a triangle, with some of its
// corners cut off. The whole Layout is then turned by a random direction, but now and then not at
// all, and moved by a random offset, its points rounded to the grid.
namespace RandomLots {

using CityGrammar::Detail::Block;
using CityGrammar::Detail::District;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::Hash;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::Lot;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::StreamId;
using CityGrammar::Detail::Street;

/// The seed of the random Lots that the test of Placement and the speed program both place.
inline constexpr std::uint64_t kSeed = 20'261'228;

/// The Rule Files in tests/rules whose random Lots are placed: one for each Era, and the example.
inline constexpr std::array<std::string_view, 4> kRuleFiles = {
    "pre_industrial.toml", "gruenderzeit.toml", "contemporary.toml", "example.toml"};

/// A point in metres, before it is turned, moved and rounded to the grid.
struct PointM {
    double mEastM = 0.0;
    double mNorthM = 0.0;
};

/// The random values of one attempt at a Lot, drawn one after the other.
class Draws {
public:
    Draws(std::uint64_t seed, std::uint64_t index, std::uint64_t attempt)
        : mSeed(seed), mIndex(index), mAttempt(attempt) {}

    /// The next value, in [0, 1).
    double Next() {
        return CityGrammar::Detail::ToUnitDouble(
            Hash(mSeed, StreamId::Choice, mIndex, mAttempt, mCount++));
    }

    /// The next value, in [low, high).
    double Between(double low, double high) { return low + ((high - low) * Next()); }

    /// The next value, true with a chance of `chance`.
    bool Chance(double chance) { return Next() < chance; }

private:
    std::uint64_t mSeed = 0;
    std::uint64_t mIndex = 0;
    std::uint64_t mAttempt = 0;
    std::uint64_t mCount = 0;
};

/// The names of the District Kinds of `file` that have Placement rules, with a rule `Lot`, in
/// their order.
inline std::vector<std::string> PlacedKinds(const CityGrammar::Detail::RuleFile& file) {
    std::vector<std::string> kinds;
    for (const CityGrammar::Detail::DistrictKind& kind : file.mDistrictKinds) {
        if (std::ranges::any_of(kind.mPlacementRules,
                                [](const auto& rule) { return rule.mName == "Lot"; })) {
            kinds.push_back(kind.mName);
        }
    }
    return kinds;
}

/// Whether `ring`, counter-clockwise, turns left at every corner, so that it is strictly convex
/// and has no straight corner.
inline bool IsStrictlyConvex(const Ring& ring) {
    if (ring.size() < 3) {
        return false;
    }
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (CityGrammar::Detail::Orientation(ring[i], ring[(i + 1) % ring.size()],
                                             ring[(i + 2) % ring.size()]) <= 0) {
            return false;
        }
    }
    return true;
}

/// The outline of a Lot in its own frame, counter-clockwise from the west end of its front: of a
/// Block that stays whole when `whole`, which is larger, else of a Lot that a Block has more of.
inline std::vector<PointM> Outline(Draws& draws, bool whole) {
    const double widthM = whole ? draws.Between(30.0, 140.0) : draws.Between(6.0, 40.0);
    const double depthM = whole ? draws.Between(25.0, 100.0) : draws.Between(15.0, 70.0);
    std::vector<PointM> outline = {{.mEastM = 0.0, .mNorthM = 0.0},
                                   {.mEastM = widthM, .mNorthM = 0.0}};
    if (draws.Chance(0.1)) {
        outline.push_back({.mEastM = draws.Between(0.0, widthM), .mNorthM = depthM});
    } else {
        // The back corners lean sideways by up to a third of the width each way, and their depths
        // differ by up to a quarter. Leaning inwards from both sides, they never pass each other.
        const double leanM = widthM / 3.0;
        outline.push_back({.mEastM = widthM + draws.Between(-leanM, leanM),
                           .mNorthM = depthM * draws.Between(0.75, 1.25)});
        outline.push_back({.mEastM = draws.Between(-leanM, leanM),
                           .mNorthM = depthM * draws.Between(0.75, 1.25)});
    }
    // Cuts off some corners, each between a tenth and a third along both of its edges, which keeps
    // the outline convex.
    std::vector<PointM> cut;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const PointM& before = outline[(i + outline.size() - 1) % outline.size()];
        const PointM& corner = outline[i];
        const PointM& after = outline[(i + 1) % outline.size()];
        if (!draws.Chance(0.3)) {
            cut.push_back(corner);
            continue;
        }
        const double share = draws.Between(0.1, 0.33);
        cut.push_back({.mEastM = corner.mEastM + ((before.mEastM - corner.mEastM) * share),
                       .mNorthM = corner.mNorthM + ((before.mNorthM - corner.mNorthM) * share)});
        cut.push_back({.mEastM = corner.mEastM + ((after.mEastM - corner.mEastM) * share),
                       .mNorthM = corner.mNorthM + ((after.mNorthM - corner.mNorthM) * share)});
    }
    return cut;
}

/// One random Lot: a Layout of one street, one District of Era `era` and District Kind
/// `districtKind`, one Block and one Lot in it, the `index`th of `seed`. About a third of them are
/// Blocks that stay whole, whose Lot's area equals their Block's. The Lot is strictly convex, and
/// the street runs along its front, where it is at least 2 m long: 6 m or more before a third of
/// it at most is cut off at each end.
inline Layout MakeRandomLot(std::uint64_t seed, std::uint64_t index, const std::string& era,
                            const std::string& districtKind) {
    for (std::uint64_t attempt = 0;; ++attempt) {
        // Each attempt draws anew, in case rounding to the grid straightened a corner, and never
        // the values of another Lot.
        Draws draws(seed, index, attempt);
        const bool whole = draws.Chance(1.0 / 3.0);
        const std::vector<PointM> outline = Outline(draws, whole);
        const double halfStreetM = draws.Between(4.0, 10.0);

        // The direction east turns to, as a unit vector, and the offset.
        double alongEast = 1.0;
        double alongNorth = 0.0;
        if (draws.Chance(0.75)) {
            const double east = draws.Between(-1.0, 1.0);
            const double north = draws.Between(-1.0, 1.0);
            const double length = std::sqrt((east * east) + (north * north));
            if (length > 0.1) {
                alongEast = east / length;
                alongNorth = north / length;
            }
        }
        const PointM offset = {.mEastM = draws.Between(-1000.0, 1000.0),
                               .mNorthM = draws.Between(-1000.0, 1000.0)};
        const auto at = [&](double eastM, double northM) {
            return GridPoint{.mEast = CityGrammar::Detail::MetresToGu(
                                 offset.mEastM + (eastM * alongEast) - (northM * alongNorth)),
                             .mNorth = CityGrammar::Detail::MetresToGu(
                                 offset.mNorthM + (eastM * alongNorth) + (northM * alongEast))};
        };
        const auto area = [](Ring ring) {
            Rings rings = {std::move(ring)};
            CityGrammar::Detail::MakeCanonicalArea(rings);
            return rings;
        };
        const auto rectangle = [&](double westM, double southM, double eastM, double northM) {
            return area(
                {at(westM, southM), at(eastM, southM), at(eastM, northM), at(westM, northM)});
        };

        Ring lotRing;
        double westM = 0.0;
        double eastM = 0.0;
        double northM = 0.0;
        for (const PointM& point : outline) {
            lotRing.push_back(at(point.mEastM, point.mNorthM));
            westM = std::min(westM, point.mEastM);
            eastM = std::max(eastM, point.mEastM);
            northM = std::max(northM, point.mNorthM);
        }
        Rings lotArea = area(std::move(lotRing));
        if (lotArea.size() != 1 || lotArea[0].size() != outline.size() ||
            !IsStrictlyConvex(lotArea[0])) {
            continue;
        }

        constexpr double kBeyondM = 20.0;
        Layout layout;
        layout.mPhases.push_back(CityGrammar::Detail::Phase{.mEra = era});
        layout.mStreets.push_back(Street{
            .mCentreLine = {at(westM - kBeyondM, -halfStreetM), at(eastM + kBeyondM, -halfStreetM)},
            .mHalfWidthGu = CityGrammar::Detail::MetresToGu(halfStreetM),
            .mIsMainStreet = draws.Chance(0.2)});
        layout.mDistricts.push_back(
            District{.mOutline = rectangle(westM - kBeyondM, -halfStreetM, eastM + kBeyondM,
                                           northM + kBeyondM),
                     .mEra = era,
                     .mDistrictKind = districtKind});
        // A Lot that isn't a whole Block lies in a Block that reaches beyond it on three sides.
        constexpr double kBlockBeyondM = 6.0;
        layout.mBlocks.push_back(
            Block{.mDistrict = 0,
                  .mArea = whole ? lotArea
                                 : rectangle(westM - kBlockBeyondM, 0.0, eastM + kBlockBeyondM,
                                             northM + kBlockBeyondM)});
        layout.mLots.push_back(Lot{.mBlock = 0, .mArea = std::move(lotArea)});
        return layout;
    }
}

/// The settings that Lot `index` of `seed` is placed with: its own seed, a random Rank and Region,
/// and a Centre up to 2 km away.
inline CityGrammar::Detail::PlacementSettings RandomSettings(std::uint64_t seed,
                                                             std::uint64_t index) {
    constexpr std::array<std::string_view, 4> kRanks = {"village", "small_town",
                                                        "middle_sized_town", "big_city"};
    constexpr std::array<std::string_view, 2> kRegions = {"north", "centre_and_south"};
    // Draws of their own, apart from those of the Lot's shape.
    Draws draws(~seed, index, 0);
    const auto pick = [&](std::size_t count) {
        return std::min(count - 1,
                        static_cast<std::size_t>(draws.Next() * static_cast<double>(count)));
    };
    std::string rank(kRanks.at(pick(kRanks.size())));
    std::string region(kRegions.at(pick(kRegions.size())));
    const GridPoint centre = {
        .mEast = CityGrammar::Detail::MetresToGu(draws.Between(-2000.0, 2000.0)),
        .mNorth = CityGrammar::Detail::MetresToGu(draws.Between(-2000.0, 2000.0))};
    return CityGrammar::Detail::PlacementSettings{.mSeed = Hash(seed, StreamId::Shares, index),
                                                  .mPhase = 0,
                                                  .mRank = std::move(rank),
                                                  .mRegion = std::move(region),
                                                  .mCentre = centre,
                                                  .mPhaseMainBuildings =
                                                      draws.Between(10.0, 2000.0),
                                                  .mParkBlocks = {}};
}

} // namespace RandomLots
