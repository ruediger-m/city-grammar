#include "Growth/ParkAndAxis.hpp"

#include "Basics/Hash.hpp"
#include "Geometry/Clipper.hpp"
#include "Geometry/Grid.hpp"
#include "Geometry/Polygon.hpp"
#include "Growth/CutInTwo.hpp"
#include "Growth/Directions.hpp"
#include "Growth/LongSide.hpp"
#include "Growth/PieceStreets.hpp"
#include "Layout/Layout.hpp"
#include "Layout/LayoutCheck.hpp"
#include "Layout/StreetLand.hpp"
#include "Plan/DrawLayout.hpp"
#include "Rules/Facts.hpp"
#include "unit/Growth/StreetPieces.hpp"

#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The park and the green axis of a Contemporary District: which edge the park lies along, what
// lies beside it, and the streets of the rest of its piece, with the values of `apartments` and
// `inner_city` from the shipped Rule File.

using CityGrammar::Detail::AmenityKind;
using CityGrammar::Detail::BeyondEdge;
using CityGrammar::Detail::BooleanOperation;
using CityGrammar::Detail::CutValues;
using CityGrammar::Detail::Direction;
using CityGrammar::Detail::DistrictPiece;
using CityGrammar::Detail::EdgeDirection;
using CityGrammar::Detail::Extent;
using CityGrammar::Detail::ExtentAlong;
using CityGrammar::Detail::GridPoint;
using CityGrammar::Detail::GuToMetres;
using CityGrammar::Detail::Layout;
using CityGrammar::Detail::LeftOf;
using CityGrammar::Detail::MetresToGu;
using CityGrammar::Detail::Park;
using CityGrammar::Detail::ParkAndAxis;
using CityGrammar::Detail::ParkSide;
using CityGrammar::Detail::ParkSideOf;
using CityGrammar::Detail::Path;
using CityGrammar::Detail::PieceKey;
using CityGrammar::Detail::PieceStreets;
using CityGrammar::Detail::PointM;
using CityGrammar::Detail::Ring;
using CityGrammar::Detail::Rings;
using CityGrammar::Detail::Street;
using CityGrammar::Detail::StreetPiece;
using CityGrammar::Detail::ToGrid;
using CityGrammar::Detail::ToMetres;
using CityGrammar::Detail::TwiceAreaToSquareMetres;
using CityGrammar::Detail::TwiceSignedArea;
using StreetPieces::Kind;
using StreetPieces::kKinds;
using StreetPieces::Rectangle;

namespace {

// `width` of the line `park` of the Contemporary Rule File.
constexpr double kParkWidthM = 40.0;

// How far apart two lines that are meant to be one may lie, in grid units, because each point of
// both was rounded to the grid: half the diagonal of a grid unit for each, and one more.
constexpr std::int64_t kRoundingGu = 2;

// How far the streets of the edges beside the park reach into it at most beyond their land, in
// metres, where the street along the park turns square to them or runs out of the piece, and
// where an older street arrives, beyond its width.
constexpr double kEndsM = 10.0;

// How far the sides of the park may lie off where they are meant to be, in grid units. More than
// kRoundingGu, because points are rounded to the grid several times, one after another: those of
// the centre line of a street, the corners of its land, those where it joins the land of other
// streets, and those of the park. At most 2.95 were measured over 15,500 parks.
constexpr std::int64_t kWidthRoundingGu = 3;

// How many random pieces the test over many pieces lays out for each District Kind.
constexpr std::uint64_t kRandomPieces = 200;

const Kind& Apartments() {
    return kKinds[3];
}

DistrictPiece Of(const StreetPiece& piece, std::vector<BeyondEdge> sides, std::size_t number = 0) {
    return {.mPiece = piece,
            .mBeyondEachEdge = std::move(sides),
            .mKey = {.mSeed = 7, .mPhase = 1, .mPiece = number}};
}

std::optional<ParkSide> SideOf(const StreetPiece& piece, std::vector<BeyondEdge> sides) {
    const std::array<DistrictPiece, 1> pieces = {Of(piece, std::move(sides))};
    return ParkSideOf(pieces, kParkWidthM);
}

double SquareM(const Rings& area) {
    return TwiceAreaToSquareMetres(TwiceSignedArea(std::span<const Ring>(area)));
}

// `area` shrunk by kRoundingGu: empty when it is nowhere wider than rounding to the grid explains.
Rings Shrunk(const Rings& area) {
    if (area.empty()) {
        return {};
    }
    const std::optional<Rings> shrunk = CityGrammar::Detail::OffsetRings(
        area, -kRoundingGu, CityGrammar::Detail::OffsetJoin::Mitre);
    EXPECT_TRUE(shrunk.has_value());
    return shrunk.value_or(Rings{});
}

Rings Combined(BooleanOperation operation, const Rings& a, const Rings& b) {
    const std::optional<Rings> combined = CityGrammar::Detail::Boolean(operation, a, b);
    EXPECT_TRUE(combined.has_value());
    return combined.value_or(Rings{});
}

std::vector<PointM> InMetres(const Rings& area) {
    std::vector<PointM> points;
    for (const Ring& ring : area) {
        for (const GridPoint& point : ring) {
            points.push_back(ToMetres(point));
        }
    }
    return points;
}

// How far `area` reaches at right angles to `along`, where the distance along it is `atM`: the
// least and the largest distance of its edges there along the left of `along`.
Extent AcrossAt(const Rings& area, const Direction& along, double atM) {
    const Direction left = LeftOf(along);
    Extent extent{.mLeastM = 1e12, .mLargestM = -1e12};
    for (const Ring& ring : area) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const PointM a = ToMetres(ring[i]);
            const PointM b = ToMetres(ring[(i + 1) % ring.size()]);
            const double atA = CityGrammar::Detail::Along(a, along) - atM;
            const double atB = CityGrammar::Detail::Along(b, along) - atM;
            if ((atA < 0.0) == (atB < 0.0)) {
                continue;
            }
            const PointM crossing = CityGrammar::Detail::Between(a, b, atA / (atA - atB));
            const double acrossM = CityGrammar::Detail::Along(crossing, left);
            extent.mLeastM = std::min(extent.mLeastM, acrossM);
            extent.mLargestM = std::max(extent.mLargestM, acrossM);
        }
    }
    return extent;
}

// A Layout of `piece` with the streets of `park`, whose Block of the park is a park.
Layout LayoutOf(const Kind& kind, const StreetPiece& piece, const Park& park) {
    Layout layout = StreetPieces::LayoutOf(kind, piece, park.mStreets);
    for (auto& block : layout.mBlocks) {
        const Rings common = Combined(BooleanOperation::Intersection, block.mArea, park.mArea);
        if (!Shrunk(common).empty()) {
            block.mAmenity = AmenityKind::Park;
        }
    }
    return layout;
}

} // namespace

// ---- The side of the park

TEST(ParkAndAxis, PrefersAnEdgeTowardsAnOlderDistrictToALongerOneOnTheOuterEdge) {
    const StreetPiece piece = Rectangle(400.0, 200.0, 6.0);
    EXPECT_EQ(SideOf(piece, {BeyondEdge::OuterEdge, BeyondEdge::OlderDistrict, BeyondEdge::Other,
                             BeyondEdge::MainStreet}),
              (ParkSide{.mPiece = 0, .mEdge = 1}));
}

TEST(ParkAndAxis, TakesTheLongestEdgeOnTheOuterEdgeWithoutOneTowardsAnOlderDistrict) {
    const StreetPiece piece = Rectangle(400.0, 200.0, 6.0);
    EXPECT_EQ(SideOf(piece, {BeyondEdge::MainStreet, BeyondEdge::OuterEdge, BeyondEdge::OuterEdge,
                             BeyondEdge::Other}),
              (ParkSide{.mPiece = 0, .mEdge = 2}));
}

TEST(ParkAndAxis, TakesOfTwoEdgesAsLongThatOfThePieceThatComesFirstThenTheEdge) {
    const StreetPiece piece = Rectangle(300.0, 300.0, 6.0);
    const std::vector<BeyondEdge> sides = {BeyondEdge::Other, BeyondEdge::OlderDistrict,
                                           BeyondEdge::OlderDistrict, BeyondEdge::Other};
    const std::array<DistrictPiece, 2> pieces = {Of(piece, sides, 0), Of(piece, sides, 1)};
    EXPECT_EQ(ParkSideOf(pieces, kParkWidthM), (ParkSide{.mPiece = 0, .mEdge = 1}));
    // A longer edge in the second piece wins.
    const std::array<DistrictPiece, 2> longer = {Of(piece, sides, 0),
                                                 Of(Rectangle(300.0, 301.0, 6.0), sides, 1)};
    EXPECT_EQ(ParkSideOf(longer, kParkWidthM), (ParkSide{.mPiece = 1, .mEdge = 1}));
}

TEST(ParkAndAxis, TakesNoEdgeOf90MetresOrLess) {
    // The edges along the south and the north are 90 m long, then 91 m.
    const std::vector<BeyondEdge> sides = {BeyondEdge::OlderDistrict, BeyondEdge::MainStreet,
                                           BeyondEdge::OlderDistrict, BeyondEdge::MainStreet};
    EXPECT_EQ(SideOf(Rectangle(90.0, 300.0, 6.0), sides), std::nullopt);
    EXPECT_EQ(SideOf(Rectangle(91.0, 300.0, 6.0), sides), (ParkSide{.mPiece = 0, .mEdge = 0}));
}

TEST(ParkAndAxis, GivesTheTurnOfAnEdgeThatLeavesTooThinARestToTheNextLongest) {
    const std::vector<BeyondEdge> sides = {BeyondEdge::OlderDistrict, BeyondEdge::OlderDistrict,
                                           BeyondEdge::Other, BeyondEdge::MainStreet};
    // Between streets 10 m wide, land 85 m deep leaves 35 m beyond the park and its street,
    // less than kLeastBlockDepthM: the edge of 95 m to the east takes the park.
    EXPECT_EQ(SideOf(Rectangle(300.0, 95.0, 5.0), sides), (ParkSide{.mPiece = 0, .mEdge = 1}));
    // 39 m are enough.
    EXPECT_EQ(SideOf(Rectangle(300.0, 99.0, 5.0), sides), (ParkSide{.mPiece = 0, .mEdge = 0}));
    // Without streets, a triangle 200 m wide and 100 m high leaves a triangle 50 m high and
    // 100 m wide beyond the park's street, deep enough but less than kLeastBlockSquareM; 110 m
    // high, it leaves one of 60 by 109 m.
    for (const double highM : {100.0, 110.0}) {
        const std::array<PointM, 3> triangle = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                                 {.mEastM = 200.0, .mNorthM = 0.0},
                                                 {.mEastM = 100.0, .mNorthM = highM}}};
        StreetPiece piece = StreetPieces::PieceOf(triangle, 1.0);
        for (auto& halfWidthGu : piece.mHalfWidthGuOfEachEdge) {
            halfWidthGu.reset();
        }
        const std::optional<ParkSide> side =
            SideOf(piece, {BeyondEdge::OlderDistrict, BeyondEdge::Other, BeyondEdge::Other});
        EXPECT_EQ(side.has_value(), highM > 100.0) << highM;
    }
}

TEST(ParkAndAxis, LaysOutNoParkWhereNoEdgeCounts) {
    const std::array<DistrictPiece, 2> pieces = {
        Of(Rectangle(400.0, 200.0, 6.0),
           {BeyondEdge::MainStreet, BeyondEdge::Other, BeyondEdge::MainStreet, BeyondEdge::Other}),
        Of(Rectangle(80.0, 300.0, 6.0), {BeyondEdge::OlderDistrict, BeyondEdge::MainStreet,
                                         BeyondEdge::OuterEdge, BeyondEdge::Other})};
    EXPECT_EQ(ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(Apartments())),
              std::nullopt);
}

// ---- What lies there

TEST(ParkAndAxis, LaysThePark40MetresWideThenItsStreetThenTheRestAlongTheEdge) {
    // Land of 588 by 288 m between streets 12 m wide; the park along the south.
    const std::array<DistrictPiece, 1> pieces = {
        Of(Rectangle(600.0, 300.0, 6.0), {BeyondEdge::OlderDistrict, BeyondEdge::Other,
                                          BeyondEdge::OuterEdge, BeyondEdge::MainStreet})};
    const std::optional<Park> park =
        ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(Apartments()));
    ASSERT_TRUE(park.has_value());
    EXPECT_EQ(park->mSide, (ParkSide{.mPiece = 0, .mEdge = 0}));
    // From 6 to 46 m north, between the streets 6 m inside the east and the west edge.
    const Rings expected = {
        {ToGrid({.mEastM = 6.0, .mNorthM = 6.0}), ToGrid({.mEastM = 594.0, .mNorthM = 6.0}),
         ToGrid({.mEastM = 594.0, .mNorthM = 46.0}), ToGrid({.mEastM = 6.0, .mNorthM = 46.0})}};
    EXPECT_EQ(park->mArea, expected);
    // The street along it, 10 m wide, from the west edge to the east, holds every point where a
    // street of the rest ends on it, and gives its ends on the edges.
    const Street& street = park->mStreets.mStreets.front();
    EXPECT_EQ(street.mHalfWidthGu, MetresToGu(5.0));
    EXPECT_FALSE(street.mIsMainStreet);
    EXPECT_EQ(street.mCentreLine.front(), ToGrid({.mEastM = 0.0, .mNorthM = 51.0}));
    EXPECT_EQ(street.mCentreLine.back(), ToGrid({.mEastM = 600.0, .mNorthM = 51.0}));
    const auto& edgePoints = park->mStreets.mEdgePoints;
    EXPECT_NE(std::ranges::find(
                  edgePoints,
                  CityGrammar::Detail::EdgePoint{.mEdge = 1, .mPoint = street.mCentreLine.back()}),
              edgePoints.end());
    EXPECT_NE(std::ranges::find(
                  edgePoints,
                  CityGrammar::Detail::EdgePoint{.mEdge = 3, .mPoint = street.mCentreLine.front()}),
              edgePoints.end());
    // The rest runs from its centre line to the north edge.
    EXPECT_EQ(park->mRest.mRing.size(), 4U);
    EXPECT_EQ(park->mRest.mHalfWidthGuOfEachEdge[park->mParkStreetEdge], MetresToGu(5.0));
    EXPECT_TRUE(StreetPieces::MeetOnlyAtSharedPoints(pieces[0].mPiece, park->mStreets));
    EXPECT_GT(park->mStreets.mStreets.size(), 3U);
}

TEST(ParkAndAxis, EndsAnOlderStreetThatArrivesAtTheParkThere) {
    StreetPiece piece = Rectangle(600.0, 300.0, 6.0);
    // One older street arrives at the park's edge, one at the west edge beside the park, and one
    // at the west edge beyond the park's street.
    for (const PointM& at :
         {PointM{.mEastM = 300.0, .mNorthM = 0.0}, PointM{.mEastM = 0.0, .mNorthM = 30.0},
          PointM{.mEastM = 0.0, .mNorthM = 150.0}}) {
        piece.mOlderStreets.push_back({.mPoint = ToGrid(at),
                                       .mArriving = at.mNorthM == 0.0
                                                        ? Direction{.mEast = 0.0, .mNorth = 1.0}
                                                        : Direction{.mEast = 1.0, .mNorth = 0.0},
                                       .mWidthM = 12.0});
    }
    const std::array<DistrictPiece, 1> pieces = {
        Of(piece,
           {BeyondEdge::OlderDistrict, BeyondEdge::Other, BeyondEdge::Other, BeyondEdge::Other})};
    const std::optional<Park> park =
        ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(Apartments()));
    ASSERT_TRUE(park.has_value());
    ASSERT_EQ(park->mRest.mOlderStreets.size(), 1U);
    EXPECT_EQ(park->mRest.mOlderStreets.front().mPoint, piece.mOlderStreets[2].mPoint);
    // No new street ends where the first two arrive, or runs through the park.
    for (const Street& street : park->mStreets.mStreets) {
        for (const GridPoint& point : street.mCentreLine) {
            EXPECT_FALSE(point == piece.mOlderStreets[0].mPoint);
            EXPECT_FALSE(point == piece.mOlderStreets[1].mPoint);
        }
    }
    const Layout layout = LayoutOf(Apartments(), piece, *park);
    const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLand(layout.mStreets);
    ASSERT_TRUE(streetLand.has_value());
    EXPECT_TRUE(Shrunk(Combined(BooleanOperation::Intersection, park->mArea, *streetLand)).empty());
}

// ---- The green axis

TEST(ParkAndAxis, MakesTheGreenAxisJustAbove60000SquareMetresAndNoneJustBelow) {
    for (const std::size_t kind : {3U, 4U}) {
        SCOPED_TRACE(kKinds[kind].mName);
        for (const double northM : {149.99, 150.01}) {
            // Without streets on its edges, the land of the rest is 600 m long and runs from the
            // land of the park's street, 50 m north, to the north edge: 59,994 or 60,006 m².
            StreetPiece piece = Rectangle(600.0, northM, 6.0);
            for (auto& halfWidthGu : piece.mHalfWidthGuOfEachEdge) {
                halfWidthGu.reset();
            }
            const std::array<DistrictPiece, 1> pieces = {
                Of(piece, {BeyondEdge::OlderDistrict, BeyondEdge::Other, BeyondEdge::Other,
                           BeyondEdge::Other})};
            const std::optional<Park> park =
                ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(kKinds[kind]));
            ASSERT_TRUE(park.has_value());
            EXPECT_EQ(park->mStreets.mGreenAxis.has_value(), northM > 150.0) << northM;
        }
    }
}

TEST(ParkAndAxis, FillsTheRestWithExactlyTheStreetsThatCutInTwoGivesIt) {
    const StreetPiece piece = Rectangle(600.0, 400.0, 6.0);
    const std::array<DistrictPiece, 1> pieces = {Of(
        piece, {BeyondEdge::Other, BeyondEdge::OuterEdge, BeyondEdge::Other, BeyondEdge::Other})};
    for (const std::size_t kind : {3U, 4U}) {
        SCOPED_TRACE(kKinds[kind].mName);
        const CutValues values = StreetPieces::CutValuesOf(kKinds[kind]);
        const std::optional<Park> park = ParkAndAxis(pieces, kParkWidthM, values);
        ASSERT_TRUE(park.has_value());
        ASSERT_TRUE(park->mStreets.mGreenAxis.has_value());
        const PieceStreets rest =
            CityGrammar::Detail::CutInTwo(park->mRest, EdgeDirection(piece, park->mSide.mEdge),
                                          values, true, pieces[0].mKey, park->mParkStreetEdge);
        ASSERT_EQ(park->mStreets.mStreets.size(), rest.mStreets.size() + 1);
        for (std::size_t i = 0; i < rest.mStreets.size(); ++i) {
            EXPECT_EQ(park->mStreets.mStreets[i + 1], rest.mStreets[i]) << i;
        }
        ASSERT_TRUE(rest.mGreenAxis.has_value());
        EXPECT_EQ(park->mStreets.mGreenAxis, *rest.mGreenAxis + 1);
        ASSERT_EQ(park->mStreets.mBlocksM.size(), rest.mBlocksM.size());
        for (std::size_t i = 0; i < rest.mBlocksM.size(); ++i) {
            const std::vector<PointM>& block = park->mStreets.mBlocksM[i];
            ASSERT_EQ(block.size(), rest.mBlocksM[i].size()) << i;
            for (std::size_t j = 0; j < block.size(); ++j) {
                EXPECT_EQ(block[j].mEastM, rest.mBlocksM[i][j].mEastM) << i << " " << j;
                EXPECT_EQ(block[j].mNorthM, rest.mBlocksM[i][j].mNorthM) << i << " " << j;
            }
        }
    }
}

// ---- Random pieces

namespace {

// Random piece `index` of 1 to 25 ha with 3 to 7 edges, and at random what lies beyond each.
DistrictPiece RandomDistrictPiece(std::uint64_t index) {
    const StreetPiece piece = StreetPieces::RandomPiece(
        index, {.mLeastSquareM = 10'000.0, .mLargestSquareM = 250'000.0, .mMostCorners = 7});
    std::vector<BeyondEdge> sides;
    for (std::size_t edge = 0; edge < piece.mRing.size(); ++edge) {
        // Coordinates of its own: three, where the rolls of RandomPiece have four.
        const double roll = CityGrammar::Detail::ToUnitDouble(
            CityGrammar::Detail::Hash(index, CityGrammar::Detail::StreamId::Shares, edge));
        sides.push_back(roll < 0.35   ? BeyondEdge::OlderDistrict
                        : roll < 0.65 ? BeyondEdge::OuterEdge
                        : roll < 0.85 ? BeyondEdge::MainStreet
                                      : BeyondEdge::Other);
    }
    return {.mPiece = piece,
            .mBeyondEachEdge = std::move(sides),
            .mKey = {.mSeed = index, .mPhase = 1, .mPiece = 0}};
}

// What the test over random pieces found for one District Kind.
struct RandomCounts {
    std::size_t mParks = 0;
    std::size_t mAxes = 0;
    std::size_t mWidths = 0;
    double mWorstWidthM = 0.0;
};

// Checks the park of random piece `index` of `kind`, if it has one.
void CheckRandomPark(const Kind& kind, std::uint64_t index, RandomCounts& counts) {
    const std::array<DistrictPiece, 1> pieces = {RandomDistrictPiece(index)};
    const StreetPiece& piece = pieces[0].mPiece;
    const std::optional<Park> park =
        ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(kind));
    if (!park.has_value()) {
        return;
    }
    ++counts.mParks;
    ASSERT_FALSE(park->mArea.empty());
    EXPECT_TRUE(StreetPieces::MeetOnlyAtSharedPoints(piece, park->mStreets));
    const Layout layout = LayoutOf(kind, piece, *park);
    for (const auto& mistake : CityGrammar::Detail::CheckLayout(layout)) {
        ADD_FAILURE() << CityGrammar::Detail::Describe(mistake);
    }

    // The park, the land of the streets and of the Blocks don't overlap, and together fill the
    // piece.
    const std::optional<Rings> streetLand = CityGrammar::Detail::StreetLand(layout.mStreets);
    ASSERT_TRUE(streetLand.has_value());
    EXPECT_TRUE(Shrunk(Combined(BooleanOperation::Intersection, park->mArea, *streetLand)).empty());
    Rings covered = Combined(BooleanOperation::Union, park->mArea, *streetLand);
    std::size_t parkBlocks = 0;
    for (const auto& block : layout.mBlocks) {
        if (block.mAmenity == AmenityKind::Park) {
            // The Block between the streets round the park is the park.
            ++parkBlocks;
            EXPECT_TRUE(
                Shrunk(Combined(BooleanOperation::Difference, block.mArea, park->mArea)).empty());
            EXPECT_TRUE(
                Shrunk(Combined(BooleanOperation::Difference, park->mArea, block.mArea)).empty());
            continue;
        }
        EXPECT_TRUE(
            Shrunk(Combined(BooleanOperation::Intersection, block.mArea, park->mArea)).empty());
        covered = Combined(BooleanOperation::Union, covered, block.mArea);
    }
    EXPECT_EQ(parkBlocks, 1U);
    const Rings outline = {piece.mRing};
    EXPECT_TRUE(Shrunk(Combined(BooleanOperation::Difference, outline, covered)).empty())
        << SquareM(Combined(BooleanOperation::Difference, outline, covered)) << " m² left";

    // The park runs from the land of the street of its edge to 40 m from it, wherever that lies
    // clear of what the streets do at the ends of the park's street and where older streets
    // arrive.
    const std::size_t edge = park->mSide.mEdge;
    const Direction along = EdgeDirection(piece, edge);
    const Direction inwards = LeftOf(along);
    const double edgeM = CityGrammar::Detail::Along(ToMetres(piece.mRing[edge]), inwards);
    const auto& halfWidthGu = piece.mHalfWidthGuOfEachEdge[edge];
    const double landM = edgeM + (halfWidthGu.has_value() ? GuToMetres(*halfWidthGu) : 0.0);
    const double roundingM = GuToMetres(kRoundingGu);
    const CityGrammar::Detail::SketchRegion pieceLand =
        CityGrammar::Detail::PieceSketch(piece).PieceLand();
    const Extent length = ExtentAlong(pieceLand.mPoints, along);
    const auto at = [&](double alongM, double acrossM) {
        return PointM{.mEastM = (along.mEast * alongM) + (inwards.mEast * acrossM),
                      .mNorthM = (along.mNorth * alongM) + (inwards.mNorth * acrossM)};
    };
    const auto clear = [&](const PointM& point) {
        for (std::size_t i = 0; i < pieceLand.mPoints.size(); ++i) {
            if (pieceLand.mOwners[i].mIndex == edge) {
                continue;
            }
            const CityGrammar::Detail::SketchLine line{
                .mThrough = pieceLand.mPoints[i],
                .mAlong = CityGrammar::Detail::DirectionFrom(
                    pieceLand.mPoints[i], pieceLand.mPoints[(i + 1) % pieceLand.mPoints.size()])};
            if (CityGrammar::Detail::SideOf(line, point) < kEndsM) {
                return false;
            }
        }
        return true;
    };
    const double widthRoundingM = GuToMetres(kWidthRoundingGu);
    std::size_t measured = 0;
    const auto steps = static_cast<std::size_t>((length.mLargestM - length.mLeastM) / 5.0);
    for (std::size_t step = 0; step <= steps; ++step) {
        const double alongM = length.mLeastM + (5.0 * static_cast<double>(step));
        const PointM from = at(alongM, landM);
        const PointM to = at(alongM, landM + kParkWidthM);
        const bool nearOlder = std::ranges::any_of(piece.mOlderStreets, [&](const auto& older) {
            const PointM point = ToMetres(older.mPoint);
            return CityGrammar::Detail::DistanceBetweenM(
                       point, CityGrammar::Detail::NearestOnSegment(point, from, to)) <
                   older.mWidthM + kEndsM;
        });
        if (!clear(from) || !clear(to) || nearOlder) {
            continue;
        }
        ++measured;
        const Extent width = AcrossAt(park->mArea, along, alongM);
        EXPECT_NEAR(width.mLeastM, landM, widthRoundingM) << alongM;
        EXPECT_NEAR(width.mLargestM, landM + kParkWidthM, widthRoundingM) << alongM;
        counts.mWorstWidthM = std::max({counts.mWorstWidthM, std::abs(width.mLeastM - landM),
                                        std::abs(width.mLargestM - landM - kParkWidthM)});
    }
    counts.mWidths += measured;
    EXPECT_GT(measured, 0U);

    // The street along the park touches it along its whole length: along the edge, the land of
    // the streets from 40 to 50 m from the land of the edge's street, where the street along the
    // park lies with the corners between it and the streets it meets, touches the park as far as
    // the park reaches at 40 m.
    const Street& parkStreet = park->mStreets.mStreets.front();
    const double bandFromM = landM + kParkWidthM - widthRoundingM;
    const Rings band = {{ToGrid(at(length.mLeastM - 100.0, bandFromM)),
                         ToGrid(at(length.mLargestM + 100.0, bandFromM)),
                         ToGrid(at(length.mLargestM + 100.0, landM + kParkWidthM + 10.0)),
                         ToGrid(at(length.mLeastM - 100.0, landM + kParkWidthM + 10.0))}};
    const Rings parkStreetLand = Combined(BooleanOperation::Intersection, band, *streetLand);
    const std::optional<Rings> grown = CityGrammar::Detail::OffsetRings(
        park->mArea, kRoundingGu, CityGrammar::Detail::OffsetJoin::Mitre);
    ASSERT_TRUE(grown.has_value());
    const Rings touching = Combined(BooleanOperation::Intersection, *grown, parkStreetLand);
    ASSERT_FALSE(touching.empty());
    std::vector<PointM> farSide;
    for (const PointM& point : InMetres(park->mArea)) {
        if (CityGrammar::Detail::Along(point, inwards) > landM + kParkWidthM - widthRoundingM) {
            farSide.push_back(point);
        }
    }
    ASSERT_GE(farSide.size(), 2U);
    const Extent far = ExtentAlong(farSide, along);
    const Extent touches = ExtentAlong(InMetres(touching), along);
    EXPECT_LT(touches.mLeastM, far.mLeastM + roundingM);
    EXPECT_GT(touches.mLargestM, far.mLargestM - roundingM);
    // And with no gap between: every metre along the far side, they touch.
    const auto metres = static_cast<std::size_t>(far.mLargestM - far.mLeastM - (2.0 * roundingM));
    for (std::size_t metre = 0; metre < metres; ++metre) {
        const double alongM = far.mLeastM + roundingM + static_cast<double>(metre);
        const Extent across = AcrossAt(touching, along, alongM);
        EXPECT_LE(across.mLeastM, across.mLargestM) << alongM;
    }
    EXPECT_GT(metres, 0U);

    // The green axis ends on the street along the park, and both hold that point.
    if (park->mStreets.mGreenAxis.has_value()) {
        ++counts.mAxes;
        const Path& axis = park->mStreets.mStreets[*park->mStreets.mGreenAxis].mCentreLine;
        const Path& line = parkStreet.mCentreLine;
        const bool holds = std::ranges::any_of(
            std::array{axis.front(), axis.back()},
            [&line](const GridPoint& end) { return std::ranges::find(line, end) != line.end(); });
        EXPECT_TRUE(holds);
    }
}

} // namespace

TEST(ParkAndAxis, LaysOutParksInRandomPiecesThatFillThemWithTheirStreetsAndBlocks) {
    for (const std::size_t kind : {3U, 4U}) {
        SCOPED_TRACE(kKinds[kind].mName);
        RandomCounts counts;
        for (std::uint64_t index = 0; index < kRandomPieces; ++index) {
            SCOPED_TRACE(std::format("piece {}", index));
            ASSERT_NO_FATAL_FAILURE(CheckRandomPark(kKinds[kind], index, counts));
        }
        std::printf("%s: %zu of %llu random pieces have a park, %zu of them an axis; the park's "
                    "width was measured at %zu places, off by %.2f grid units at most.\n",
                    std::string(kKinds[kind].mName).c_str(), counts.mParks,
                    static_cast<unsigned long long>(kRandomPieces), counts.mAxes, counts.mWidths,
                    counts.mWorstWidthM * 1024.0);
        EXPECT_GT(counts.mParks, kRandomPieces * 3 / 4);
        EXPECT_GT(counts.mAxes, kRandomPieces / 4);
    }
}

// ---- The same on every system

TEST(ParkAndAxis, GivesTheSameParkAndStreetsOnEverySystem) {
    const std::array<PointM, 5> ring = {{{.mEastM = 0.0, .mNorthM = 0.0},
                                         {.mEastM = 520.0, .mNorthM = -40.0},
                                         {.mEastM = 600.0, .mNorthM = 280.0},
                                         {.mEastM = 180.0, .mNorthM = 420.0},
                                         {.mEastM = -30.0, .mNorthM = 260.0}}};
    StreetPiece piece = StreetPieces::PieceOf(ring, 12.0);
    piece.mHalfWidthGuOfEachEdge[3].reset();
    piece.mOlderStreets.push_back({.mPoint = ToGrid({.mEastM = 560.0, .mNorthM = 120.0}),
                                   .mArriving = CityGrammar::Detail::Normalised(-1.0, 0.2),
                                   .mWidthM = 14.0});
    const std::array<DistrictPiece, 1> pieces = {
        Of(piece, {BeyondEdge::MainStreet, BeyondEdge::Other, BeyondEdge::OuterEdge,
                   BeyondEdge::OlderDistrict, BeyondEdge::Other})};
    using CityGrammar::Detail::Hash;
    using CityGrammar::Detail::StreamId;
    std::array<std::uint64_t, 2> hashes{};
    for (const std::size_t kind : {3U, 4U}) {
        const std::optional<Park> park =
            ParkAndAxis(pieces, kParkWidthM, StreetPieces::CutValuesOf(kKinds[kind]));
        ASSERT_TRUE(park.has_value());
        EXPECT_EQ(park->mSide.mEdge, 3U);
        EXPECT_TRUE(park->mStreets.mGreenAxis.has_value());
        std::uint64_t hash = Hash(0, StreamId::Shares, park->mSide.mEdge);
        for (const Street& street : park->mStreets.mStreets) {
            hash = Hash(hash, StreamId::Shares, street.mHalfWidthGu, street.mCentreLine.size());
            for (const GridPoint& point : street.mCentreLine) {
                hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
            }
        }
        for (const auto& point : park->mStreets.mEdgePoints) {
            hash =
                Hash(hash, StreamId::Shares, point.mEdge, point.mPoint.mEast, point.mPoint.mNorth);
        }
        for (const Ring& parkRing : park->mArea) {
            for (const GridPoint& point : parkRing) {
                hash = Hash(hash, StreamId::Shares, point.mEast, point.mNorth);
            }
        }
        hashes[kind - 3] = hash;
        std::printf("%s: 0x%016llX\n", std::string(kKinds[kind].mName).c_str(),
                    static_cast<unsigned long long>(hash));
    }
    // Pinned: Debug and Release, on Linux and Windows, give these.
    const std::array<std::uint64_t, 2> pinned = {0x33E70BBADCE1CAE1ULL, 0x7A541AC7C8C84775ULL};
    EXPECT_EQ(hashes, pinned);
}

// ---- Plans

namespace {

void WritePlan(const Layout& layout, const std::string& name) {
    const CityGrammar::PlanImage image =
        CityGrammar::RasterisePlan(CityGrammar::Detail::DrawLayout(layout), 1000);
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    ASSERT_TRUE(png.has_value());
    std::ofstream out(std::string(CITY_GRAMMAR_TEST_OUTPUT "/") + name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png->data()),
              static_cast<std::streamsize>(png->size()));
    EXPECT_TRUE(out.good());
}

} // namespace

TEST(ParkAndAxis, DrawsPlansOfThreeRandomPiecesOfEachDistrictKindBeforeAndWithThePark) {
    std::size_t axes = 0;
    for (const std::size_t kind : {3U, 4U}) {
        const Kind& of = kKinds[kind];
        std::size_t drawn = 0;
        // Other pieces for each District Kind.
        for (std::uint64_t index = kind == 3 ? 0 : kRandomPieces / 2;
             index < kRandomPieces && drawn < 3; ++index) {
            const std::array<DistrictPiece, 1> pieces = {RandomDistrictPiece(index)};
            const StreetPiece& piece = pieces[0].mPiece;
            const CutValues values = StreetPieces::CutValuesOf(of);
            const std::optional<Park> park = ParkAndAxis(pieces, kParkWidthM, values);
            // Pieces of 5 ha and more, every other one with an axis.
            if (!park.has_value() || SquareM({piece.mRing}) < 50'000.0 ||
                park->mStreets.mGreenAxis.has_value() != (drawn % 2 == 0)) {
                continue;
            }
            axes += park->mStreets.mGreenAxis.has_value() ? 1U : 0U;
            const PieceStreets without = CityGrammar::Detail::CutInTwo(
                piece, EdgeDirection(piece, CityGrammar::Detail::LongestEdge(piece.mRing)), values,
                false, pieces[0].mKey);
            WritePlan(StreetPieces::LayoutOf(of, piece, without),
                      std::format("park-{}-{}-before.png", of.mName, index));
            WritePlan(LayoutOf(of, piece, *park), std::format("park-{}-{}.png", of.mName, index));
            ++drawn;
        }
        EXPECT_EQ(drawn, 3U) << of.mName;
    }
    EXPECT_GE(axes, 3U);
}
