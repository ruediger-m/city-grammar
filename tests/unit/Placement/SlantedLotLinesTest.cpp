#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Rings.hpp"
#include "Growth/Directions.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/PieceStreets.hpp"
#include "Growth/PlainRows.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Lots/Lots.hpp"
#include "Placement/DistrictPlacement.hpp"
#include "Placement/LotFrame.hpp"
#include "Placement/Placement.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Buildings of neighbouring Lots at the line the Lots share, where that line runs at a slant to the
// grid: the side wings of a Pair and two garages, on Lots made by hand from the grid points of
// Lots where they overlapped too much, also turned through many directions, and all buildings on
// random pieces, with every step from the streets to Placement.

using CityGrammar::Result;
using CityGrammar::ThreadPool;
using CityGrammar::Detail::BuildingPart;
using CityGrammar::Detail::CheckLayout;
using CityGrammar::Detail::Describe;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::Footprint;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::kRoundingGu;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LayoutMistake;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::PhaseFacts;
using CityGrammar::Detail::PlaceDistrict;
using CityGrammar::Detail::PlacementSettings;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::ReadRuleFile;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::RuleFile;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;

namespace {

// Side wings at the line a Pair shares, as `rows` of the Gründerzeit places them, and garages
// there, as `village_edge` of the Contemporary Era does when `garage_left` puts both on that side,
// each with fixed sizes and places.
constexpr std::string_view kFile = R"(format = 1
era = "Test"

[rows.placement]
storeys = "3"
Lot  = "back { 3: Green | 12.5: Front | 6: Wing | rest: Green }"
Wing = "across from paired_side { 3.8: SideWing | rest: Green }"

[garages.placement]
storeys = "1"
Lot     = "back { 9: Green | 6: Garages | rest: Green }"
Garages = "across from paired_side { 3: Garage | rest: Green }"
)";

const RuleFile& File() {
    static const RuleFile file = [] {
        Result<RuleFile> read = ReadRuleFile(kFile);
        EXPECT_TRUE(read.has_value()) << read.error().mMessage;
        return read.has_value() ? std::move(read).value() : RuleFile{};
    }();
    return file;
}

// Two neighbouring Lots that are a Pair, their fronts on one straight line, in grid units from the
// front corner they share, and the part of the buildings at the line they share.
struct PairOfLots {
    std::string_view mDistrictKind;
    BuildingPart mPart = BuildingPart::SideWing;
    std::array<Ring, 2> mLots;
    // The far end of the line they share, which starts at the origin. The first Lot lies to its
    // left.
    GridPoint mSharedEnd = {};
    // The start of the first Lot's front and the end of the second's. The Lots lie to the left.
    GridPoint mFrontFrom = {};
    GridPoint mFrontTo = {};
    // Where the front corner they share lies in the Layout. Whether CheckLayout finds an overlap
    // close to its limit depends on where it lies, because Clipper2 rounds its own way.
    GridPoint mAt = {};
};

// Two Lots of `rows`, 8.5 m wide and 34 m deep, as the steps from streets to Lots made them on a
// random piece, with the corners that rounding added a grid unit or two from others. The line
// they share leans against the frame of each by about 2 grid units. Before the fix, the side wing
// of the second reached 2.7 grid units beyond that line and that of the first 0.9, and CheckLayout
// found them overlapping.
const PairOfLots kWings = {.mDistrictKind = "rows",
                           .mPart = BuildingPart::SideWing,
                           .mLots = {{{{-5771, -6244},
                                       {0, -1},
                                       {0, 0},
                                       {-24773, 22902},
                                       {-28113, 19575},
                                       {-28112, 19573},
                                       {-30800, 16896},
                                       {-5771, -6243}},
                                      {{0, -1},
                                       {5737, 6204},
                                       {5737, 6205},
                                       {-18782, 28872},
                                       {-22139, 25524},
                                       {-22144, 25524},
                                       {-24775, 22902},
                                       {-24774, 22901},
                                       {-24773, 22902},
                                       {0, 0}}}},
                           .mSharedEnd = {-24773, 22902},
                           .mFrontFrom = {-5771, -6244},
                           .mFrontTo = {5737, 6205},
                           .mAt = {103667, 154500}};

// Two Lots of `village_edge`, 18.4 m wide and 28.7 m deep, as the steps from streets to Lots made
// them on a random piece. Before the fix, with the garages 9 m from the front, that of the first
// reached 2.6 grid units beyond the line they share and that of the second 2.3, and CheckLayout
// found them overlapping.
const PairOfLots kGarages = {
    .mDistrictKind = "garages",
    .mPart = BuildingPart::Garage,
    .mLots = {{{{0, 0}, {19419, 21095}, {5915, 33526}, {5916, 33524}, {-13504, 12428}},
               {{13605, -12524}, {33025, 8572}, {19418, 21097}, {19419, 21095}, {0, 0}}}},
    .mSharedEnd = {19419, 21095},
    .mFrontFrom = {-13504, 12428},
    .mFrontTo = {13605, -12524},
    .mAt = {-307121, -108150}};

// The Lots of `pair` without the corners that lie a grid unit or two from others, which turning
// could make cross.
PairOfLots WithoutKinks(const PairOfLots& pair) {
    PairOfLots without = pair;
    for (Ring& lot : without.mLots) {
        Ring kept;
        for (const GridPoint& corner : lot) {
            // The ends of the shared line stay, and of two corners close together, the first.
            const bool end = corner == GridPoint{} || corner == pair.mSharedEnd;
            const auto near = [&corner](const GridPoint& other) {
                return CityGrammar::Detail::SquaredLength(corner, other) <= 9;
            };
            if (end) {
                std::erase_if(kept, near);
                kept.push_back(corner);
            } else if (std::ranges::none_of(kept, near) && !near(GridPoint{}) &&
                       !near(pair.mSharedEnd)) {
                kept.push_back(corner);
            }
        }
        lot = std::move(kept);
    }
    return without;
}

// `pair` turned around the front corner the Lots share so that east points along `along`, its
// points rounded to the grid.
PairOfLots Turned(const PairOfLots& pair, const Direction& along) {
    const auto turn = [&along](const GridPoint& point) {
        const PointM at = ToMetres(point);
        return ToGrid({.mEastM = (at.mEastM * along.mEast) - (at.mNorthM * along.mNorth),
                       .mNorthM = (at.mEastM * along.mNorth) + (at.mNorthM * along.mEast)});
    };
    PairOfLots turned = pair;
    for (Ring& lot : turned.mLots) {
        std::ranges::transform(lot, lot.begin(), turn);
    }
    turned.mSharedEnd = turn(pair.mSharedEnd);
    turned.mFrontFrom = turn(pair.mFrontFrom);
    turned.mFrontTo = turn(pair.mFrontTo);
    return turned;
}

// `point` of `pair` where it lies in the Layout.
GridPoint InLayout(const PairOfLots& pair, const GridPoint& point) {
    return {.mEast = point.mEast + pair.mAt.mEast, .mNorth = point.mNorth + pair.mAt.mNorth};
}

// A Layout of the Lots of `pair`, with a street 12 m wide along their fronts that reaches 20 m
// beyond them, a Block that holds them, and a District around it all.
Layout LayoutOf(const PairOfLots& pair) {
    const PointM from = ToMetres(InLayout(pair, pair.mFrontFrom));
    const PointM to = ToMetres(InLayout(pair, pair.mFrontTo));
    const Direction along = CityGrammar::Detail::DirectionFrom(from, to);
    const Direction inwards = CityGrammar::Detail::LeftOf(along);
    // The point `alongM` beyond the end `end` of the front, `inM` inwards from it.
    const auto at = [&](const PointM& end, double alongM, double inM) {
        return ToGrid(CityGrammar::Detail::Moved(CityGrammar::Detail::Moved(end, along, alongM),
                                                 inwards, inM));
    };
    // A rectangle along the front, from `outM` outside it to `inM` inside it, and `beyondM` beyond
    // both ends.
    const auto rectangle = [&](double outM, double inM, double beyondM) {
        Rings area = {{at(from, -beyondM, -outM), at(to, beyondM, -outM), at(to, beyondM, inM),
                       at(from, -beyondM, inM)}};
        CityGrammar::Detail::MakeCanonicalArea(area);
        return area;
    };
    constexpr double kHalfStreetM = 6.0;
    Layout layout;
    layout.mPhases.push_back({.mEra = "Test"});
    layout.mStreets.push_back(
        {.mCentreLine = {at(from, -20.0, -kHalfStreetM), at(to, 20.0, -kHalfStreetM)},
         .mHalfWidthGu = MetresToGu(kHalfStreetM)});
    layout.mDistricts.push_back({.mOutline = rectangle(40.0, 80.0, 40.0),
                                 .mEra = "Test",
                                 .mDistrictKind = std::string(pair.mDistrictKind)});
    layout.mBlocks.push_back({.mDistrict = 0, .mArea = rectangle(0.0, 50.0, 10.0)});
    for (std::uint32_t lot = 0; lot < 2; ++lot) {
        Ring ring = pair.mLots.at(lot);
        std::ranges::transform(ring, ring.begin(),
                               [&pair](const GridPoint& point) { return InLayout(pair, point); });
        Rings area = {std::move(ring)};
        CityGrammar::Detail::MakeCanonicalArea(area);
        layout.mLots.push_back({.mBlock = 0, .mArea = std::move(area), .mPartner = 1 - lot});
    }
    return layout;
}

// How far `outline` reaches to the right of the straight line from `from` to `to`, in grid units:
// the most that one of its corners does, below 0 when all lie to its left.
double ReachRightGu(const Ring& outline, const GridPoint& from, const GridPoint& to) {
    const auto east = static_cast<double>(to.mEast - from.mEast);
    const auto north = static_cast<double>(to.mNorth - from.mNorth);
    const double length = std::sqrt((east * east) + (north * north));
    double reachGu = -std::numeric_limits<double>::infinity();
    for (const GridPoint& corner : outline) {
        const auto cornerEast = static_cast<double>(corner.mEast - from.mEast);
        const auto cornerNorth = static_cast<double>(corner.mNorth - from.mNorth);
        reachGu = std::max(reachGu, ((cornerEast * north) - (cornerNorth * east)) / length);
    }
    return reachGu;
}

// Places the Lots of `pair` and checks what they get: no mistake that CheckLayout finds, and on
// each Lot one building of the pair's part. `reachGu` gets how far the building of each Lot
// reaches beyond the line they share, in grid units. Each of the two shares the wall at the line
// with the other: an edge 5 m long or more lies on the other grown by rounding, as PlaceDistrict
// finds shared walls, and Footprint::mSharedWalls says so.
void PlacePair(const PairOfLots& pair, std::array<double, 2>& reachGu) {
    Layout layout = LayoutOf(pair);
    const PlacementSettings settings{.mSeed = 1, .mPhase = 0, .mPhaseFacts = {}, .mCentre = {}};
    const Result<void> placed = PlaceDistrict(layout, 0, std::span(&File(), 1), settings, nullptr);
    ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
    for (const LayoutMistake& mistake : CheckLayout(layout)) {
        ADD_FAILURE() << Describe(mistake);
    }
    std::array<const Footprint*, 2> buildings = {};
    for (const Footprint& footprint : layout.mFootprints) {
        if (footprint.mPart == pair.mPart) {
            ASSERT_EQ(buildings.at(footprint.mLot), nullptr) << footprint.mLot;
            buildings.at(footprint.mLot) = &footprint;
        }
    }
    ASSERT_NE(buildings[0], nullptr);
    ASSERT_NE(buildings[1], nullptr);
    const GridPoint sharedFrom = InLayout(pair, {});
    const GridPoint sharedTo = InLayout(pair, pair.mSharedEnd);
    reachGu = {ReachRightGu(buildings[0]->mOutline, sharedFrom, sharedTo),
               ReachRightGu(buildings[1]->mOutline, sharedTo, sharedFrom)};
    for (std::size_t own = 0; own < 2; ++own) {
        const Footprint& building = *buildings.at(own);
        const Rings other = CityGrammar::Detail::GrownByRounding(buildings.at(1 - own)->mOutline);
        const Ring& outline = building.mOutline;
        bool shares = false;
        for (std::size_t edge = 0; edge < outline.size(); ++edge) {
            const GridPoint& from = outline[edge];
            const GridPoint& to = outline[(edge + 1) % outline.size()];
            if (CityGrammar::Detail::DistanceM(from, to) >= 5.0 &&
                CityGrammar::Detail::MiddleOnLand(other, from, to)) {
                EXPECT_TRUE(building.mSharedWalls.at(edge)) << own << " " << edge;
                shares = true;
            }
        }
        EXPECT_TRUE(shares) << own;
    }
}

// The direction `index` of `count` round the circle, about evenly spread.
Direction DirectionOf(std::size_t index, std::size_t count) {
    return CityGrammar::Detail::PickDirection((static_cast<double>(index) + 0.5) /
                                                  static_cast<double>(count),
                                              CityGrammar::Detail::kDirectionsRoundCircle);
}

constexpr std::size_t kDirections = 1'024;

// So far each building reaches beyond the line, in grid units: pulled back until half a grid unit
// is left, and the rounding of its corners to the grid adds up to 0.71.
constexpr double kMostReachGu = 1.25;

} // namespace

TEST(SlantedLotLines, LeaveTheSideWingsOfAPairWallToWallWithoutOverlap) {
    std::array<double, 2> reachGu = {};
    ASSERT_NO_FATAL_FAILURE(PlacePair(kWings, reachGu));
    EXPECT_LE(reachGu[0], kMostReachGu);
    EXPECT_LE(reachGu[1], kMostReachGu);
}

TEST(SlantedLotLines, LeaveTwoGaragesBackToBackWithoutOverlap) {
    std::array<double, 2> reachGu = {};
    ASSERT_NO_FATAL_FAILURE(PlacePair(kGarages, reachGu));
    EXPECT_LE(reachGu[0], kMostReachGu);
    EXPECT_LE(reachGu[1], kMostReachGu);
}

TEST(SlantedLotLines, LeaveTheSideWingsOfAPairWallToWallInEachOf1024Directions) {
    double mostGu = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < kDirections; ++index) {
        SCOPED_TRACE(std::format("direction {}", index));
        std::array<double, 2> reachGu = {};
        ASSERT_NO_FATAL_FAILURE(
            PlacePair(Turned(WithoutKinks(kWings), DirectionOf(index, kDirections)), reachGu));
        mostGu = std::max({mostGu, reachGu[0], reachGu[1]});
    }
    std::printf("Side wings reach at most %.2f grid units beyond the line.\n", mostGu);
    EXPECT_LE(mostGu, kMostReachGu);
}

TEST(SlantedLotLines, LeaveTwoGaragesBackToBackWithoutOverlapInEachOf1024Directions) {
    double mostGu = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < kDirections; ++index) {
        SCOPED_TRACE(std::format("direction {}", index));
        std::array<double, 2> reachGu = {};
        ASSERT_NO_FATAL_FAILURE(
            PlacePair(Turned(WithoutKinks(kGarages), DirectionOf(index, kDirections)), reachGu));
        mostGu = std::max({mostGu, reachGu[0], reachGu[1]});
    }
    std::printf("Garages reach at most %.2f grid units beyond the line.\n", mostGu);
    EXPECT_LE(mostGu, kMostReachGu);
}

// ---- Random pieces

namespace {

// How many random pieces of 2 to 60 ha each District Kind fills.
constexpr std::uint64_t kRandomPieces = 200;

constexpr std::array<StreetPieces::Kind, 4> kPieceKinds = {
    {StreetPieces::kKinds[0],
     StreetPieces::kKinds[1],
     StreetPieces::kKinds[2],
     {.mEra = StreetPieces::kContemporary, .mName = "village_edge", .mIsGrid = false}}};

// Walls 5 m long or more that stand along a building of the partner Lot, of the same part.
struct PartnerWalls {
    std::size_t mAll = 0;
    // Those that Footprint::mSharedWalls doesn't take for shared.
    std::size_t mNotShared = 0;
};

// Adds the walls of `building` along `partner` to `walls`: those whose middle is at most
// 3 * kRoundingGu from it. A gap that wide or narrower comes from rounding or from pulling back.
void CountWallsAlong(const Footprint& partner, const Footprint& building, PartnerWalls& walls) {
    const std::optional<Rings> near = CityGrammar::Detail::OffsetRings(
        std::span(&partner.mOutline, 1), 3 * kRoundingGu, CityGrammar::Detail::OffsetJoin::Mitre);
    ASSERT_TRUE(near.has_value());
    const Ring& outline = building.mOutline;
    for (std::size_t edge = 0; edge < outline.size(); ++edge) {
        const GridPoint& from = outline[edge];
        const GridPoint& to = outline[(edge + 1) % outline.size()];
        if (CityGrammar::Detail::DistanceM(from, to) >= 5.0 &&
            CityGrammar::Detail::MiddleOnLand(*near, from, to)) {
            ++walls.mAll;
            walls.mNotShared += building.mSharedWalls.at(edge) ? 0U : 1U;
        }
    }
}

// Adds the walls between the two Lots of each Pair of `layout` to `walls`.
void CountPartnerWalls(const Layout& layout, PartnerWalls& walls) {
    // PlaceDistrict adds the Footprints in Lot order.
    const auto on = [&layout](std::uint32_t lot) {
        return std::ranges::equal_range(layout.mFootprints, lot, {}, &Footprint::mLot);
    };
    for (std::uint32_t lot = 0; lot < layout.mLots.size(); ++lot) {
        const std::optional<std::uint32_t> partner = layout.mLots[lot].mPartner;
        if (!partner.has_value() || *partner < lot) {
            continue;
        }
        for (const Footprint& own : on(lot)) {
            for (const Footprint& other : on(*partner)) {
                if (own.mPart == other.mPart) {
                    ASSERT_NO_FATAL_FAILURE(CountWallsAlong(other, own, walls));
                    ASSERT_NO_FATAL_FAILURE(CountWallsAlong(own, other, walls));
                }
            }
        }
    }
}

class RandomPiecesOfKind : public testing::TestWithParam<std::size_t> {};

} // namespace

// With the Placement from before the fix, CheckLayout finds 8 pairs of buildings that overlap here
// in `rows` and one in `village_edge`. Pulling buildings back must not open gaps between the two of
// a Pair either: a few walls in 10,000 aren't shared, where the line leans against the frames of
// both Lots by more than rounding allows for. Pulled back all the way to the line, up to 1 in 100
// are not.
TEST_P(RandomPiecesOfKind, HaveNoBuildingsThatOverlapAndShareTheWallsOfPairs) {
    const StreetPieces::Kind& kind = kPieceKinds.at(GetParam());
    const RuleFile& file = StreetPieces::FileOf(kind.mEra);
    constexpr StreetPieces::RandomPieceOptions kOptions{.mLeastSquareM = 20'000.0,
                                                        .mLargestSquareM = 600'000.0};
    const PhaseFacts facts{.mRank = "big_city",
                           .mRegion = "north",
                           .mMainBuildings = 2000.0,
                           .mSettlementMainBuildings = 2000.0};
    ThreadPool pool;
    std::size_t mainBuildings = 0;
    std::size_t pieces = 0;
    PartnerWalls walls;
    for (std::uint64_t index = 0; index < kRandomPieces; ++index) {
        SCOPED_TRACE(std::format("piece {}", index));
        const CityGrammar::Detail::StreetPiece piece = StreetPieces::RandomPiece(index, kOptions);
        const Direction along = CityGrammar::Detail::EdgeDirection(
            piece, CityGrammar::Detail::LongestEdge(piece.mRing));
        const CityGrammar::Detail::PieceStreets streets =
            kind.mName == "village_edge"
                ? CityGrammar::Detail::PlainRows(
                      piece, along,
                      {.mBlockLengthM = StreetPieces::StreetsNumber(kind, "block_length"),
                       .mStreetM = StreetPieces::StreetsNumber(kind, "street")},
                      {.mSeed = index, .mPhase = 1, .mPiece = 0})
                : StreetPieces::LayOut(kind, piece, along, index);
        Layout layout = StreetPieces::LayoutOf(kind, piece, streets);
        const Result<void> lots =
            CityGrammar::Detail::AddLots(layout, 0, file, index, facts, &pool);
        ASSERT_TRUE(lots.has_value()) << lots.error().mMessage;
        const PlacementSettings settings{
            .mSeed = index, .mPhase = 0, .mPhaseFacts = facts, .mCentre = layout.mCentre};
        const Result<void> placed = PlaceDistrict(layout, 0, std::span(&file, 1), settings, &pool);
        ASSERT_TRUE(placed.has_value()) << placed.error().mMessage;
        for (const LayoutMistake& mistake : CheckLayout(layout)) {
            EXPECT_NE(mistake.mKind, LayoutMistake::Kind::BuildingsOverlap) << Describe(mistake);
        }
        ASSERT_NO_FATAL_FAILURE(CountPartnerWalls(layout, walls));
        mainBuildings += static_cast<std::size_t>(
            std::ranges::count(layout.mFootprints, BuildingPart::MainBuilding, &Footprint::mPart));
        ++pieces;
    }
    std::printf("%s: %zu Main Buildings on %zu pieces, %zu of %zu walls of Pairs not shared.\n",
                std::string(kind.mName).c_str(), mainBuildings, pieces, walls.mNotShared,
                walls.mAll);
    EXPECT_EQ(pieces, kRandomPieces);
    EXPECT_GT(mainBuildings, kRandomPieces * 100);
    EXPECT_GT(walls.mAll, 1'000U);
    EXPECT_LE(walls.mNotShared * 1'000, walls.mAll);
}

INSTANTIATE_TEST_SUITE_P(SlantedLotLines, RandomPiecesOfKind,
                         testing::Range<std::size_t>(0, kPieceKinds.size()),
                         [](const testing::TestParamInfo<std::size_t>& kind) {
                             std::string name(kPieceKinds.at(kind.param).mName);
                             std::erase(name, '_');
                             return name;
                         });
